/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* The S3 as a receiver for a drone. Once bound it needs no PC: from power-on it
 * follows its radio and sends stick frames out of one pin (elrs_out.h). While it
 * is bound the beacon stays silent: it must not transmit on a drone.
 *
 *   ELRSBIND [<UID bytes 2..5, hex> <invert 0|1>]  bind to the radio being
 *                                followed (ELRSHOP), or to the one given
 *   ELRSFORGET                   unbind, back to the beacon
 *   ELRSOUT <0..2>               0 nothing, 1 CRSF, 2 SBUS
 *   ELRSSHOW <0|1>               report for ten seconds (repeat to continue):
 *     ELRSFLY <ms> <link state> <live> <quality %> <frames> <failsafes> <dropped samples> <receiver restarts> <oscillator corrections> <channels, 16>
 *   ELRSPIN                      read our own output back from the pin
 *   ELRSCAP <channel> <count>    raw samples, 2 MS/s
 *   ELRSFAULT <0..2>             while receiving: 0 hang, 1 stop the receiver, 2 lose samples
 *
 * Commands that need the radio stop this. It starts again ten seconds after the
 * last command. */
#include "driver/uart.h"
#include "hal/wdt_hal.h"
#include "nvs.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "soc/rtc.h"
#include "elrs_out.h"
#define ELRS_OUT_UART UART_NUM_1
#define ELRS_OUT_PIN 17
#define ELRS_BACK_UART UART_NUM_2
#define ELRS_WATCHDOG_MS 1500u
#define ELRS_AGAIN_US 10000000
static struct {uint8_t version,uid[4],invert,output,bound;} elrs_saved={.version=1,.output=1};
static const uint8_t *elrs_saved_uid(void){return elrs_saved.uid;}
static elrs_rc_t elrs_rc;
static volatile bool elrs_waves_gone;  /* a raw recording took the memory of the chirps, see elrs_reply.h */
/* The model number the radio gave this receiver, kept in flash. 0xff, as in a new receiver: Model Match off */
static uint8_t elrs_model=0xff;
static int elrs_model_new=-1;static int64_t elrs_model_at;
static bool elrs_mine(const elrs_link_t *l){return l->mask==(~elrs_model&0x3fu);}
static int64_t elrs_fly_at,elrs_show_until,elrs_show_at,elrs_quality_at;
static unsigned elrs_fly_failures;
static wdt_hal_context_t elrs_dog=RWDT_HAL_CONTEXT_DEFAULT();
/* A hardware watchdog on its own clock: if the main loop hangs, the chip
 * restarts and finds its radio again. */
static void elrs_watch(bool on){
    static bool ready;
    if(!on && !ready)return;
    if(!ready){wdt_hal_init(&elrs_dog,WDT_RWDT,0,false);ready=true;}
    wdt_hal_write_protect_disable(&elrs_dog);
    if(on){
        wdt_hal_config_stage(&elrs_dog,WDT_STAGE0,(uint32_t)((uint64_t)ELRS_WATCHDOG_MS*rtc_clk_slow_freq_get_hz()/1000u),WDT_STAGE_ACTION_RESET_RTC);
        wdt_hal_enable(&elrs_dog);wdt_hal_feed(&elrs_dog);
    }else wdt_hal_disable(&elrs_dog);
    wdt_hal_write_protect_enable(&elrs_dog);
}
static void elrs_feed(void){
    wdt_hal_write_protect_disable(&elrs_dog);wdt_hal_feed(&elrs_dog);wdt_hal_write_protect_enable(&elrs_dog);
}
static uart_config_t elrs_uart_config(void){
    const bool sbus=elrs_saved.output==2;
    return (uart_config_t){.baud_rate=sbus?100000:420000,.data_bits=UART_DATA_8_BITS,
        .parity=sbus?UART_PARITY_EVEN:UART_PARITY_DISABLE,.stop_bits=sbus?UART_STOP_BITS_2:UART_STOP_BITS_1,
        .flow_ctrl=UART_HW_FLOWCTRL_DISABLE,.source_clk=UART_SCLK_DEFAULT};
}
static bool elrs_output_open(void){
    if(uart_is_driver_installed(ELRS_OUT_UART))(void)uart_driver_delete(ELRS_OUT_UART);
    gpio_reset_pin(ELRS_OUT_PIN);
    if(!elrs_saved.output)return true;
    const uart_config_t c=elrs_uart_config();
    return uart_param_config(ELRS_OUT_UART,&c)==ESP_OK &&
        uart_set_line_inverse(ELRS_OUT_UART,elrs_saved.output==2?UART_SIGNAL_TXD_INV:UART_SIGNAL_INV_DISABLE)==ESP_OK &&
        uart_set_pin(ELRS_OUT_UART,ELRS_OUT_PIN,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE)==ESP_OK &&
        uart_driver_install(ELRS_OUT_UART,256,512,0,NULL,0)==ESP_OK;
}
/* Never waits: a frame that does not fit is dropped, the next one is newer. */
static void elrs_output(const uint8_t *p,unsigned n){
    size_t room=0;
    if(uart_get_tx_buffer_free_size(ELRS_OUT_UART,&room)==ESP_OK && room>=n+32)(void)uart_write_bytes(ELRS_OUT_UART,p,n);
}
static void elrs_output_channels(void){
    uint8_t f[CRSF_CHANNELS_SIZE];
    if(elrs_saved.output==1){crsf_channels(elrs_rc.channel,f);elrs_output(f,CRSF_CHANNELS_SIZE);}
    else if(elrs_saved.output==2){sbus_channels(elrs_rc.channel,f);elrs_output(f,SBUS_SIZE);}
}
static void elrs_output_link(unsigned quality){
    uint8_t f[CRSF_LINK_SIZE];
    if(elrs_saved.output==1){crsf_link(quality,0,f);elrs_output(f,CRSF_LINK_SIZE);}
}
/* Flash can only be written while the receiver is stopped. */
static void elrs_restore(void){
    nvs_handle_t h;size_t n=sizeof(elrs_saved);
    if(nvs_open("elrs",NVS_READONLY,&h)!=ESP_OK)return;
    typeof(elrs_saved) found;
    if(nvs_get_blob(h,"receiver",&found,&n)==ESP_OK && n==sizeof(found) && found.version==1 && found.output<=2 && found.invert<=1)elrs_saved=found;
    (void)nvs_get_u8(h,"model",&elrs_model);
    nvs_close(h);
}
static bool elrs_save(void){
#if CONFIG_ESP_SDR_BOOT_FOLLOW
    return false;                       /* what it learned is not a binding */
#endif
    nvs_handle_t h;
    if(nvs_open("elrs",NVS_READWRITE,&h)!=ESP_OK)return false;
    bool ok=nvs_set_blob(h,"receiver",&elrs_saved,sizeof(elrs_saved))==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h);return ok;
}
static bool elrs_save_model(void){
    nvs_handle_t h;
    if(nvs_open("elrs",NVS_READWRITE,&h)!=ESP_OK)return false;
    const bool ok=nvs_set_u8(h,"model",elrs_model)==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h);return ok;
}
static bool elrs_bound(void){return elrs_saved.bound;}
static void elrs_fly_pause(void){elrs_fly_at=esp_timer_get_time()+ELRS_AGAIN_US;}
static void elrs_reply_heard(const uint8_t *p);
static void elrs_reply_snr(unsigned quality);
static void elrs_fly_packet(const uint8_t *p,int64_t at){
    elrs_reply_heard(p);
    const elrs_link_t *l=&elrs_link;
    elrs_rc_slot(&elrs_rc,l->count);
    /* With Model Match, a radio's sticks are only for the receiver with its model number, as in ExpressLRS */
    if((p[0]&3u)==0 && l->state==ELRS_TRACK && (elrs_mine(l) || !l->bound) &&
       elrs_rc_packet(&elrs_rc,p,l->count,l->wide,l->ratio,at))elrs_output_channels();
}
static void elrs_fly_start(void){
    if(!modem_idle())return;
    frequency_mhz=ELRS_LO_FIRST+ELRS_SYNC_CHANNEL;rx_ready=false;prepare_rx();lora_drops=0;
    (void)lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=elrs_saved.invert;
    elrs_method=2;elrs_guard=40;
    elrs_rc_start(&elrs_rc);
    elrs.bytes=8;elrs.automatic=false;elrs.hop=elrs.fly=true;
    if(elrs_output_open() && elrs_listen()){elrs_fly_failures=0;elrs_watch(true);return;}
    elrs.bytes=0;elrs.hop=elrs.fly=false;
    elrs_fly_at=esp_timer_get_time()+300000;
    if(++elrs_fly_failures>=10)esp_restart();
}
static void elrs_fly_report(int64_t now){
    char h[260];const elrs_rc_t *r=&elrs_rc;
    const elrs_link_t *l=&elrs_link;
    uint32_t count=l->count+(uint32_t)((elrs_now()-l->end)/(int32_t)l->period);
    unsigned used=snprintf(h,sizeof(h),"ELRSFLY %" PRIu32 " %u %u %u %" PRIu32 " %" PRIu32 " %u %u %u",(uint32_t)(now/1000),l->state,r->live,
        elrs_rc_quality(r,count,elrs_silent(l->ratio)),r->frames,r->failsafes,elrs_gaps,elrs_restarts,elrs_nudges);
    for(unsigned k=0;k<16;k++)used+=snprintf(h+used,sizeof(h)-used," %u",r->channel[k]);
    snprintf(h+used,sizeof(h)-used,"\n");
    /* A PC that has stopped reading must not hold up the sticks. */
    burst_serial_patience(5000);
    if(!send_bytes(h,strlen(h)))elrs_show_until=0;
    burst_serial_patience(0);
}
static void elrs_fly_poll(void){
    int64_t now=esp_timer_get_time();
    if(!elrs.fly){
        if(elrs_saved.bound && modem_ready && !elrs.bytes && !terminal_active && !modem_ring_running() && now>=elrs_fly_at)elrs_fly_start();
        return;
    }
    elrs_feed();
#if CONFIG_ESP_SDR_BOOT_FOLLOW
    /* Nothing heard for 750 packets, 5 s at 150 Hz: the other I/Q setting, and after both the next packet rate */
    static int64_t other_at;static uint8_t tried;
    if(!other_at || elrs_link.state!=ELRS_SEARCH){other_at=now+elrs_rate->period*750;tried=0;}
    if(elrs_link.state==ELRS_TRACK && elrs_link.track_got>=200){memcpy(elrs_saved.uid,elrs_link.uid,4);elrs_saved.invert=lora_phy.invert;}
    if(elrs_model_new>=0 && now>=elrs_model_at){            /* the radio has had its confirmation by now */
        elrs.fly=false;while(elrs_replying)vTaskDelay(1);
        if(modem_idle()){
            elrs_model=elrs_model_new;elrs_model_new=-1;char h[48];
            snprintf(h,sizeof(h),"ELRSMODEL %u saved=%u\n",elrs_model,elrs_save_model());reply(h);
        }
        elrs_fly_start();return;
    }
    if(now>=other_at){                  /* with Model Match it needs two SYNC packets: keep the first */
        uint8_t maybe[4];memcpy(maybe,elrs_link.maybe,4);
        other_at=now+1;elrs_saved.invert^=1u;
        if(++tried==2){tried=0;elrs_rate=elrs_rate+1==elrs_rates+ELRS_RATES?elrs_rates:elrs_rate+1;}
        elrs_fly_start();other_at=now+elrs_rate->period*750;memcpy(elrs_link.maybe,maybe,4);return;
    }
#endif
    /* Packets are timed on the link's clock, so failsafe is too. */
    int64_t link=elrs_now();
    if(elrs_rc_check(&elrs_rc,link))elrs_output_link(0);
    if(elrs_rc.live && now>=elrs_quality_at){
        const elrs_link_t *l=&elrs_link;
        elrs_quality_at=now+100000;
        elrs_output_link(elrs_rc_quality(&elrs_rc,l->count+(uint32_t)((link-l->end)/(int32_t)l->period),elrs_silent(l->ratio)));
    }
    if(now<elrs_show_until && now>=elrs_show_at){elrs_show_at=now+200000;elrs_fly_report(now);}
}
/* Send made-up sticks and read them back from the pin with another UART. */
static void elrs_pin_test(void){
    if(!modem_idle())return;
    char h[120];unsigned good=0,bytes=0;const unsigned saved=elrs_saved.output;
    for(unsigned output=1;output<=2;output++){
        elrs_saved.output=output;good=bytes=0;
        const uart_config_t c=elrs_uart_config();
        bool ok=elrs_output_open() && uart_param_config(ELRS_BACK_UART,&c)==ESP_OK &&
            uart_set_line_inverse(ELRS_BACK_UART,output==2?UART_SIGNAL_RXD_INV:UART_SIGNAL_INV_DISABLE)==ESP_OK &&
            uart_driver_install(ELRS_BACK_UART,1024,0,0,NULL,0)==ESP_OK;
        /* The driver would take the pin over; only listen to it. */
        gpio_input_enable(ELRS_OUT_PIN);
        esp_rom_gpio_connect_in_signal(ELRS_OUT_PIN,U2RXD_IN_IDX,false); /* the UART inverts */
        vTaskDelay(5);const int idle=gpio_get_level(ELRS_OUT_PIN);(void)uart_flush_input(ELRS_BACK_UART);
        for(unsigned n=0;ok && n<100;n++){
            uint8_t want[26],got[26];unsigned size=output==1?CRSF_CHANNELS_SIZE:SBUS_SIZE;
            for(unsigned k=0;k<16;k++)elrs_rc.channel[k]=172u+(n*37u+k*211u)%1640u;
            if(output==1)crsf_channels(elrs_rc.channel,want);else sbus_channels(elrs_rc.channel,want);
            elrs_output_channels();
            int in=uart_read_bytes(ELRS_BACK_UART,got,size,20);
            if(in>0)bytes+=in;
            good+=in==(int)size && !memcmp(want,got,size);
        }
        (void)uart_driver_delete(ELRS_BACK_UART);
        snprintf(h,sizeof(h),"ELRSPIN %s gpio=%d frames=100 idle_level=%d correct=%u bytes=%u ok=%u\n",output==1?"CRSF":"SBUS",ELRS_OUT_PIN,idle,good,bytes,ok);reply(h);
    }
    elrs_saved.output=saved;elrs_rc_start(&elrs_rc);(void)elrs_output_open();
}
static bool elrs_fly_command(const char *line){
    unsigned uid,n;char extra;
    if(!strcmp(line,"ELRSBIND") || sscanf(line,"ELRSBIND %8x %u %c",&uid,&n,&extra)==2){
        typeof(elrs_saved) next=elrs_saved;next.bound=1;
        if(line[8]){
            if(n>1){reply("ERR elrs_bind\n");return true;}
            for(unsigned k=0;k<4;k++)next.uid[k]=uid>>(24-8*k);
            next.invert=n;
        }else{
            if(!elrs.hop || elrs.bytes!=8 || elrs_link.state!=ELRS_TRACK || elrs_link.track_got<100){reply("ERR elrs_not_following\n");return true;}
            memcpy(next.uid,elrs_link.uid,4);next.invert=lora_phy.invert;
        }
        if(!modem_idle())return true;
        elrs_saved=next;char h[80];
        snprintf(h,sizeof(h),"ELRSBOUND %02x%02x%02x%02x invert=%u saved=%u\n",next.uid[0],next.uid[1],next.uid[2],next.uid[3],next.invert,elrs_save());reply(h);
        elrs_fly_at=0;
    }else if(!strcmp(line,"ELRSFORGET")){
        if(!modem_idle())return true;
        elrs_saved.bound=0;reply(elrs_save()?"OK\n":"ERR elrs_save\n");
    }else if(sscanf(line,"ELRSOUT %u %c",&n,&extra)==1 && n<=2){
        if(!modem_idle())return true;
        elrs_saved.output=n;reply(elrs_save()?"OK\n":"ERR elrs_save\n");elrs_fly_at=0;
    }else if(sscanf(line,"ELRSSHOW %u %c",&n,&extra)==1 && n<=1){
        elrs_show_until=n?esp_timer_get_time()+10000000:0;reply("OK\n");
    }else if(sscanf(line,"ELRSFAULT %u %c",&n,&extra)==1 && n<=2){
        if(!elrs.fly){reply("ERR elrs_not_running\n");return true;}
        reply("OK\n");
        if(!n)for(;;){}
        if(n==1)(void)modem_ring_stop();
        else{vTaskSuspendAll();esp_rom_delay_us(12000);(void)xTaskResumeAll();} /* the decoder falls behind */
    }else if(sscanf(line,"ELRSGAIN %u %c",&n,&extra)==1 && n<=83){ /* without a stop; 83: the hardware's own control */
        gain_mode=n==83?GAIN_HARDWARE:GAIN_MANUAL;gain_code=n==83?40:n;elrs_gain_fixed=true;gain_apply();reply("OK\n");
    }else if(sscanf(line,"ELRSCAP %u %u %c",&uid,&n,&extra)==2 && uid<ELRS_CHANNELS && n>=2048 && n<=32768){
        /* raw samples of channel 0..79 at 2 MS/s, see bb_capture.h */
        if(!modem_idle())return true;
        frequency_mhz=ELRS_LO_FIRST+uid;rx_ready=false;prepare_rx();modem_mix=1;modem_conjugate=true;
#if CONFIG_ESP_SDR_BOOT_FOLLOW
        bb_memory=(int8_t *)0x3fcb0000u;elrs_waves_gone=true;    /* the chirps for the answers are made again */
#endif
        modem_capture_bb(n);bb_memory=NULL;
    }else if(!strcmp(line,"ELRSPIN"))elrs_pin_test();
    else return false;
    return true;
}
