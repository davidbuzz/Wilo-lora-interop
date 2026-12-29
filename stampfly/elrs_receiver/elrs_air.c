/* SPDX-License-Identifier: GPL-3.0-or-later
 * See elrs_air.h. Everything timed runs on core 1, between slices of samples:
 * retuning, packets and the link clock. Core 0 starts it, looks after it and
 * takes the newest sticks. */
#include "elrs_air.h"
#include <inttypes.h>
#include <stdio.h>
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "heap_memory_layout.h"
#include "nvs_flash.h"
#include "soc/soc.h"
#define ELRS_HOT IRAM_ATTR
#include "elrs_codec.h"
#include "elrs_link.h"
#include "elrs_out.h"
#include "lora_rx.h"
#include "modem_ring.h"
#if __has_include("binding.h")
#include "binding.h"
#else
#error "stampfly/elrs_receiver/binding.h is missing: see binding.example.h"
#endif
SOC_RESERVE_MEMORY_REGION(0x3fcc0000,0x3fce0000,elrs_samples);
#define MEMW() __asm__ volatile("memw" ::: "memory")
#define LO_FIRST 2398u              /* LO of channel 0; we listen 2.5 MHz above it */
#define TUNING_HZ (-100000)         /* ELRS channels end in .4 MHz, ours in .5 */
#define GUARD_US 40
#define WRONG_MAX 3u
#define SETTLE 80000u               /* samples, 20 ms */
#define BYTES 8u
extern void set_chanfreq(unsigned,unsigned);
extern void set_rf_freq_offset(unsigned,unsigned,int);
extern void stop_tx_tone(unsigned);
extern void force_rx_gain(unsigned,unsigned,unsigned);
extern void rom_pbus_workmode(void);
extern void rom_pbus_xpd_tx_off(void);
extern void rom_pbus_xpd_rx_on(unsigned);
extern void rom_set_rxclk_en(unsigned);
extern unsigned rom_chip_i2c_readReg(unsigned,unsigned,unsigned);
extern void rfpll_set_freq(unsigned mhz,unsigned reference,int offset,uint8_t *divider);
extern void write_rfpll_sdm(const uint8_t *divider);
extern void ram_write_pll_cap(unsigned);
/* The ring can also feed another decoder, which is not part of this build. */
void modem_decoder_start(uint8_t node,modem_message_fn f,void *p){(void)node;(void)f;(void)p;}
void modem_decoder_discontinuity(void){}
void modem_front_discontinuity(void){}
void modem_native_sink(modem_block_fn f){(void)f;}
void modem_decoder_block(const modem_iq_t *in,unsigned n){(void)in;(void)n;}
void modem_decoder_native(const uint32_t *w,unsigned f,unsigned n,int sign,bool c){(void)w;(void)f;(void)n;(void)sign;(void)c;}
/* librftest wants a command parser; there are no commands here. */
int cmd_parse(char *cmd,char *name,int *argc,char **argv){(void)cmd;(void)name;(void)argc;(void)argv;return -1;}

static const uint8_t binding[4]=ELRS_BINDING;
static SemaphoreHandle_t guard;
static bool ready,paused;
static struct {uint8_t divider[4];uint16_t cap;} pll[ELRS_CHANNELS];
/* Core 1's own state. */
static elrs_link_t link_;
static elrs_rc_t rc;
static int64_t change;
static unsigned channel_now;
static uint32_t samples,settled;
static int32_t lag;                 /* esp_timer minus sample count, in samples */
static struct {volatile uint32_t gaps,hops,hop_most,hop_late,nudges,packets,packet_most;} count;
/* A frame waiting for its turn, see service(). */
static struct {uint8_t symbols[ELRS_SYMBOLS_MAX];uint32_t end;bool waiting;} heard;
/* Newest sticks, core 1 to core 0. */
static uint16_t sticks[4][16];
static volatile uint32_t sticks_at;

IRAM_ATTR static void pll_load(unsigned k){write_rfpll_sdm(pll[k].divider);ram_write_pll_cap(pll[k].cap&511u);}
/* The vendor's retune calibrates the oscillator each time, which takes 0.6 to
 * 2 ms. Do it once for each channel and afterwards load what it found. */
static void calibrate(void){
    for(unsigned k=0;k<ELRS_CHANNELS;k++){
        rfpll_set_freq(LO_FIRST+k,0,0,pll[k].divider);
        set_rf_freq_offset(0,LO_FIRST+k,0);
        pll[k].cap=(rom_chip_i2c_readReg(98,1,1)&255u)|(rom_chip_i2c_readReg(98,1,2)>>4&1u)<<8;
    }
    pll_load(ELRS_SYNC_CHANNEL);channel_now=ELRS_SYNC_CHANNEL;
}
/* The settings age as the chip warms up: 2 is too high, the others too low. */
IRAM_ATTR static void correct(void){
    unsigned state=rom_chip_i2c_readReg(98,1,12)>>2&3u;
    if(!state)return;
    int step=state==2?-1:1;count.nudges++;
    if(link_.state==ELRS_TRACK){pll[channel_now].cap=(pll[channel_now].cap+step)&511u;return;}
    for(unsigned k=0;k<ELRS_CHANNELS;k++)pll[k].cap=(pll[k].cap+step)&511u;
    pll_load(channel_now);
}
IRAM_ATTR static void hop(int64_t now){
    int64_t due=change;
    correct();
#ifndef ELRS_AIR_FAKE
    (void)elrs_link_check(&link_,now);
#endif
    (void)elrs_rc_check(&rc,now);
    unsigned k=elrs_link_channel(&link_,now,GUARD_US,&change);
    if(k==channel_now)return;
    pll_load(k);channel_now=k;count.hops++;
    uint32_t took=(uint32_t)(esp_timer_get_time()-now),late=(uint32_t)(now-due);
    if(took>count.hop_most)count.hop_most=took;
    if(late>count.hop_late)count.hop_late=late;
}
IRAM_ATTR static void unsettle(void){lag=INT32_MAX;settled=samples+SETTLE;}
IRAM_ATTR static void lost(void){heard.waiting=false;lora_rx_discontinuity();unsettle();count.gaps++;}
IRAM_ATTR static void packet(const uint8_t *symbols,uint32_t end){
    if((int32_t)(end-settled)<0 || lag==INT32_MAX)return;
    uint8_t p[BYTES];
    if(elrs_decode(symbols,BYTES,p)>WRONG_MAX)return;
    int64_t now=esp_timer_get_time(),at=now-(int32_t)((uint32_t)now*4u-(uint32_t)lag-end)/4;
    if(!elrs_link_packet(&link_,p,at))return;
    change=now;                     /* the clock may have moved: look again */
    count.packets++;
    if(link_.state!=ELRS_TRACK)return;
    elrs_rc_slot(&rc,link_.count);
    if(!link_.matched)return;       /* Model Match is on, and this receiver has no model number: as in ExpressLRS */
    if((p[0]&3u) || !elrs_rc_packet(&rc,p,link_.count,link_.wide,link_.ratio,at))return;
    uint32_t n=sticks_at+1;
    memcpy(sticks[n&3u],rc.channel,sizeof(rc.channel));MEMW();sticks_at=n;MEMW();
}
IRAM_ATTR static void feed(const uint32_t *words,unsigned first,unsigned n){
    static unsigned odd,turn;
    odd+=n;samples+=odd/4;odd&=3;
    lora_rx_raw(words,first,n);
    if(!(++turn&1u)){
        int32_t d=(int32_t)((uint32_t)esp_timer_get_time()*4u-samples);
        /* Compare modulo 2^32: the difference itself drifts through all values. */
        if(lag==INT32_MAX || (int32_t)((uint32_t)d-(uint32_t)lag)<0)lag=d==INT32_MAX?d-1:d;
    }
}
IRAM_ATTR static void frame(const uint8_t *symbols,const lora7_header_t *h,const lora_rx_info_t *info){
    (void)info;
    if(h->length!=elrs_symbols(BYTES))return;
    memcpy(heard.symbols,symbols,h->length);heard.end=samples;heard.waiting=true;
}
/* One job at a time, so that none holds up the samples for long. */
IRAM_ATTR static bool service(void){
    int64_t now=esp_timer_get_time();
    if(now>=change){hop(now);return true;}
    if(!heard.waiting)return false;
    heard.waiting=false;
    uint32_t begin=esp_cpu_get_cycle_count();
    packet(heard.symbols,heard.end);
    uint32_t cost=esp_cpu_get_cycle_count()-begin;if(cost>count.packet_most)count.packet_most=cost;
    return true;
}
static bool radio(void){
    esp_err_t e=nvs_flash_init();
    if(e==ESP_ERR_NVS_NO_FREE_PAGES || e==ESP_ERR_NVS_NEW_VERSION_FOUND){(void)nvs_flash_erase();e=nvs_flash_init();}
    if(e!=ESP_OK)printf("ELRS nvs %s\n",esp_err_to_name(e));
    e=esp_event_loop_create_default();
    if(e!=ESP_OK && e!=ESP_ERR_INVALID_STATE)return false;
    wifi_init_config_t c=WIFI_INIT_CONFIG_DEFAULT();
    /* No Wi-Fi packet is wanted: it is only the way to switch the radio on. */
    c.static_rx_buf_num=2;c.dynamic_rx_buf_num=2;c.static_tx_buf_num=0;c.dynamic_tx_buf_num=1;c.tx_buf_type=1;
    c.cache_tx_buf_num=0;c.ampdu_rx_enable=0;c.ampdu_tx_enable=0;c.amsdu_tx_enable=0;c.rx_ba_win=0;
    c.nvs_enable=0;c.wifi_task_core_id=0;
    if((e=esp_wifi_init(&c))!=ESP_OK || (e=esp_wifi_set_storage(WIFI_STORAGE_RAM))!=ESP_OK ||
       (e=esp_wifi_set_mode(WIFI_MODE_NULL))!=ESP_OK || (e=esp_wifi_start())!=ESP_OK ||
       (e=esp_wifi_set_ps(WIFI_PS_NONE))!=ESP_OK || (e=esp_wifi_set_promiscuous(true))!=ESP_OK ||
       (e=esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE))!=ESP_OK){
        printf("ELRS radio %s\n",esp_err_to_name(e));return false;
    }
    return true;
}
static void tune(void){
    set_chanfreq(2412,0);set_rf_freq_offset(0,LO_FIRST+ELRS_SYNC_CHANNEL,0);
    stop_tx_tone(1);rom_pbus_workmode();rom_pbus_xpd_tx_off();rom_pbus_xpd_rx_on(1);rom_set_rxclk_en(1);
    force_rx_gain(0,40,0);          /* the hardware sets the gain */
    calibrate();
}
/* Each start keeps the link, so a pause costs only the packets in it. */
static bool listen(void){
    lora_rx_discontinuity();samples=0;unsettle();change=esp_timer_get_time();
    return modem_ring_start(1,1,true);
}
static uint32_t restarts,last_status;
static void look_after(void *unused){
    (void)unused;
    (void)xSemaphoreTake(guard,portMAX_DELAY);
    if(!radio()){(void)xSemaphoreGive(guard);vTaskDelete(NULL);return;}
    tune();
    lora_trig_init();(void)lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=ELRS_BINDING_INVERT;
    lora_rx_start(frame);lora_rx_fixed(elrs_symbols(BYTES),ELRS_BINDING_INVERT?-TUNING_HZ:TUNING_HZ);
    elrs_link_start(&link_,BYTES);elrs_link_bind(&link_,binding);elrs_rc_start(&rc);
#ifdef ELRS_AIR_FAKE                 /* bench: hop as if following a radio */
    link_.count=256;link_.end=link_.good=esp_timer_get_time();elrs_link_state(&link_,ELRS_TRACK);
#endif
    ready=modem_ring_init() && modem_ring_banks(2) && modem_ring_raw_sink(feed) && modem_ring_raw_service(service) && modem_ring_decoder_reset(lost);
    if(ready && !paused)(void)listen();
    (void)xSemaphoreGive(guard);
    printf("ELRS receiver %s\n",ready?"started":"did not start");
    for(;;){
        vTaskDelay(pdMS_TO_TICKS(20));
        /* The ring stops itself when it loses track of the samples. */
        (void)xSemaphoreTake(guard,portMAX_DELAY);
        if(ready && !paused && !modem_ring_running()){last_status=modem_ring_stats().status;restarts++;(void)listen();}
        (void)xSemaphoreGive(guard);
    }
}
bool elrs_air_begin(void){
    if(guard)return true;
    guard=xSemaphoreCreateMutex();
    return guard && xTaskCreatePinnedToCore(look_after,"APM_ELRS",4096,NULL,6,NULL,0)==pdPASS;
}
bool elrs_air_channels(uint16_t channel[16]){
    static uint32_t seen;
    MEMW();uint32_t n=sticks_at;
    if(n==seen)return false;
    do{n=sticks_at;MEMW();memcpy(channel,sticks[n&3u],sizeof(sticks[0]));MEMW();}while(sticks_at-n>2u);
    seen=n;return true;
}
void elrs_air_pause(void){
    if(!guard)return;
    (void)xSemaphoreTake(guard,portMAX_DELAY);
    paused=true;if(ready)(void)modem_ring_stop();
    (void)xSemaphoreGive(guard);
}
void elrs_air_resume(void){
    if(!guard)return;
    (void)xSemaphoreTake(guard,portMAX_DELAY);
    paused=false;if(ready && !modem_ring_running())(void)listen();
    (void)xSemaphoreGive(guard);
}
elrs_air_status_t elrs_air_status(void){
    modem_ring_stats_t r=modem_ring_stats();
    elrs_air_status_t out={.state=link_.state,.running=ready && modem_ring_running(),.live=rc.live,.packets=count.packets,
        .frames=rc.frames,.failsafes=rc.failsafes,.gaps=count.gaps,.restarts=restarts,.status=last_status,
        .hops=count.hops,.hop_most_us=count.hop_most,.hop_late_us=count.hop_late,.nudges=count.nudges,.slice_most=r.slice_max,.packet_most=count.packet_most};
    if(r.pairs)out.busy=(unsigned)(r.work*1000u/(15ull*r.pairs));
    if(link_.state==ELRS_TRACK)out.quality=elrs_rc_quality(&rc,link_.count+(uint32_t)((esp_timer_get_time()-link_.end)/(int32_t)link_.period),elrs_silent(link_.ratio));
    return out;
}
