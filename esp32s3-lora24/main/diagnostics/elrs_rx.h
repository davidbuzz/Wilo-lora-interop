/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "elrs_codec.h"
#include "elrs_link.h"
/* Listen on one channel for ExpressLRS SF7 packets.
 *   ELRSON <lo MHz> <invert 0|1|2> <bytes 8|13>
 * The channel is 2.5 MHz above the LO. invert 2 tries standard and inverted I/Q
 * in turn until a packet arrives. Any command that needs the radio, such as
 * MODEMOFF, ends it. Each frame gives one line:
 *   ELRSRX <ms> <invert> <cfo Hz> <quality> <wrong bits> <bytes hex> <symbols hex>
 * Frames are not checked here: a true packet has few wrong bits.
 *
 *   ELRSHOP <invert 0|1|2> <bytes 8|13>
 * The same, but find the transmitter and follow its hops (elrs_link.h). Lines:
 *   ELRSHOPRX <ms> <state> <counter> <MHz of the channel we were on> <cfo Hz> <quality> <wrong bits> <timing error us> <bytes hex>
 *   ELRSLINK <ms> <state> <binding-ID bytes 2..5> <packets sent> <received> <scores of the hop order search, 2> <longest retune us> <latest retune us>
 * The second comes once a second. Only packets with a correct checksum are shown.
 *
 *   ELRSTUNE <test 0..3> <count>     0 to 2: time that many retunes by that method
 *                                    while receiving; 3: follow a made-up transmitter
 *   ELRSLOCK                         does the oscillator settle on all 80 channels?
 *   ELRSCORES <1|2>                  with ELRSHOP: the receiver on one core, or on both
 *   ELRSBANKS <2|3>                  sample memory: 128 or 192 KB
 *   ELRSLOAD                         how busy the receiver's core is
 *   ELRSSET <method 0..2> <guard us> how to retune, and how long after a packet */
#define ELRS_TUNING_HZ (-100000) /* ELRS channels end in .4 MHz, ours in .5 */
#define ELRS_TRY_US 5000000
#define ELRS_WRONG_MAX 3u
static unsigned elrs_method=2,elrs_guard=40; /* retune this many us after a packet ends */
static struct {unsigned bytes;bool automatic,hop,fly;int64_t change_at;} elrs; /* fly: elrs_fly.h */
static void elrs_fly_packet(const uint8_t *,int64_t);
static void elrs_reply_snr(unsigned);
static void elrs_watch(bool);
static unsigned elrs_gaps,elrs_restarts,elrs_nudges;
static volatile bool elrs_replying; /* elrs_reply.h has the radio */
static elrs_link_t elrs_link;
static const uint8_t *elrs_saved_uid(void);
static const elrs_rate_t *elrs_rate=&elrs_rates[0];   /* the packet rate to receive */
static portMUX_TYPE elrs_lock=portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t elrs_timer;
/* The receiver's sample count is its clock: 4 samples are 1 us, on the same
 * crystal as esp_timer. Samples arrive in batches, so the smallest difference
 * seen is the true one plus a fixed short delay. After lost samples only that
 * difference has to be found again: the link itself runs on esp_timer. */
#define ELRS_SETTLE 80000u /* samples, 20 ms */
static volatile uint32_t elrs_settled;static volatile bool elrs_gap_seen;
static volatile uint32_t elrs_samples;
static volatile int32_t elrs_lag;
static int64_t elrs_epoch;
static unsigned elrs_mhz,elrs_hops,elrs_tune_max,elrs_late_max;
static uint32_t elrs_report_count,elrs_report_got;static int64_t elrs_report_at;
IRAM_ATTR static void elrs_block(const modem_iq_t *in,unsigned n){
    static unsigned turn;
    uint32_t s=elrs_samples+n;elrs_samples=s;
    lora_rx_block(in,n);
    if(!(++turn&7u)){
        /* 32-bit sample counts wrap after 18 minutes; compare modulo that. */
        int32_t lag=(int32_t)((uint32_t)(esp_timer_get_time()-elrs_epoch)*4u-s);
        if(lag<elrs_lag)elrs_lag=lag;
    }
}
static unsigned elrs_cores=1;
#if CONFIG_ESP_SDR_BOOT_FOLLOW
static int64_t elrs_first_began,elrs_last_began;
#endif
/* The same with the whole receiver on its own core. */
static volatile uint64_t elrs_power;static volatile uint32_t elrs_power_of,elrs_full;
IRAM_ATTR static void elrs_raw(const uint32_t *words,unsigned first,unsigned count){
    static unsigned turn,odd;
#if CONFIG_ESP_SDR_BOOT_FOLLOW
    /* After a pause to send, the sample count goes on as if it had not stopped. */
    int64_t began=modem_ring_began;
    if(began!=elrs_last_began){
        if(elrs_first_began){elrs_samples=(uint32_t)(began-elrs_first_began)*4u;odd=0;lora_rx_discontinuity();}
        else elrs_first_began=began;
        elrs_last_began=began;
    }
#endif
    /* Level at the ADC: power, and how many samples are at full scale (10 bits each for I and Q) */
    if(count>=512)for(unsigned k=0;k<16;k++){
        const uint32_t w=words[(first+k*29u)&16383u];const int i=(int32_t)(w<<22)>>22,q=(int32_t)(w<<12)>>22;
        elrs_power+=i*i+q*q;elrs_power_of++;elrs_full+=i>500 || i<-500 || q>500 || q<-500;
    }
    odd+=count;elrs_samples+=odd/4;odd&=3;uint32_t s=elrs_samples;
    lora_rx_raw(words,first,count);
    if(!(++turn&1u)){
        int32_t lag=(int32_t)((uint32_t)(esp_timer_get_time()-elrs_epoch)*4u-s);
        if(lag<elrs_lag)elrs_lag=lag;
    }
}
static void elrs_unsettle(void){elrs_lag=INT32_MAX;elrs_settled=elrs_samples+ELRS_SETTLE;}
static void elrs_gap(void){lora_rx_discontinuity();elrs_unsettle();elrs_gap_seen=true;}
static void elrs_queue(const uint8_t *p,const lora7_header_t *h,const lora_rx_info_t *info){
    elrs_ended[lora_head&7]=elrs_samples;lora_queue(p,h,info);
}
/* Microseconds since the start: now, and for a recent sample count. */
static int64_t elrs_now(void){return esp_timer_get_time()-elrs_epoch;}
static int64_t elrs_when(uint32_t samples){
    int64_t now=elrs_now();
    return now-(int32_t)((uint32_t)now*4u-(uint32_t)elrs_lag-samples)/4;
}
/* The vendor's retune calibrates the oscillator each time: 0.6 ms, sometimes 2.
 * That starves the decoder. Its result is one capacitor setting per frequency,
 * so do it once for all channels and afterwards only load what it found. This is
 * what set_rfpll_freq in libphy does, without the calibration. */
extern void rfpll_set_freq(unsigned mhz,unsigned reference,int offset,uint8_t *divider);
extern void write_rfpll_sdm(const uint8_t *divider);
extern void ram_write_pll_cap(unsigned);
#define ELRS_LO_FIRST 2398u
static struct {uint8_t divider[4];uint16_t cap;} elrs_pll[ELRS_CHANNELS];
static void elrs_calibrate(void){
    for(unsigned k=0;k<ELRS_CHANNELS;k++){
        rfpll_set_freq(ELRS_LO_FIRST+k,0,0,elrs_pll[k].divider);
        set_rf_freq_offset(0,ELRS_LO_FIRST+k,0);
        elrs_pll[k].cap=(rom_chip_i2c_readReg(98,1,1)&255u)|(rom_chip_i2c_readReg(98,1,2)>>4&1u)<<8;
    }
}
static void elrs_load(unsigned k,int error){write_rfpll_sdm(elrs_pll[k].divider);ram_write_pll_cap((elrs_pll[k].cap+error)&511u);}
/* 0: the oscillator's control voltage is in range. libphy checks the same bits. */
static unsigned elrs_unlocked(void){return rom_chip_i2c_readReg(98,1,12)>>2&3u;}
/* 0: all of set_chanfreq. 1: frequency only. 2: load the saved calibration. */
static void elrs_tune(unsigned mhz,unsigned method){
    if(method==2)elrs_load(mhz-ELRS_LO_FIRST,0);
    else if(method)set_rf_freq_offset(0,mhz,0);
    else s3_tune(mhz);
}
/* The saved settings age as the chip warms up. libphy steps the capacitor down
 * for reading 2 and up for the others; do the same, one step at a time. When
 * waiting on one channel, move all the others along with it. */
static void elrs_correct(void){
    unsigned state=elrs_unlocked();
    if(!state)return;
    unsigned here=elrs_mhz-ELRS_LO_FIRST;int step=state==2?-1:1;elrs_nudges++;
    if(elrs_link.state==ELRS_TRACK)elrs_pll[here].cap=(elrs_pll[here].cap+step)&511u;
    else{for(unsigned k=0;k<ELRS_CHANNELS;k++)elrs_pll[k].cap=(elrs_pll[k].cap+step)&511u;elrs_load(here,0);}
}
/* Gain. The chip's own control is made for Wi-Fi bursts and costs 10 dB of SNR on LoRa (test 10), so set it here, just
 * after a retune, when nothing is being sent. One step of the gain is about 1 dB. While searching it
 * must not change, as nobody knows when a packet comes: a change in the middle spoils it. */
#define ELRS_GAIN_MOST 70u
#define ELRS_GAIN_SEARCH 45u
static bool elrs_gain_fixed;           /* by ELRSGAIN */
static float elrs_level=1;             /* power at the ADC over the last hop */
static float elrs_level_sum;static unsigned elrs_level_of; /* the same, summed in dB since the last report */
static unsigned elrs_clipped;          /* and samples at full scale, per mille */
/* Signal strength in dBm, APPROXIMATE: right to about 6 dB. `gain` is the level in dB measured at gains 0, 5, ... 50 from a
 * TX16S that did not move; from there on 0.85 dB a step. The zero point is not calibrated: it is what 10 mW gives in
 * free space at 10, 30 and 50 cm (test 10). */
static float elrs_dbm_mean;
static float elrs_dbm(void){
    static const float gain[]={8.f,16.5f,15.8f,18.8f,22.3f,24.9f,29.3f,33.1f,37.5f,42.1f,49.8f};
    const unsigned g=gain_code,k=g/5;
    const float at=g>=50?gain[10]+.85f*(g-50):gain[k]+(gain[k+1]-gain[k])*(g%5)/5.f;
    return 10.f*log10f(elrs_level)-at-25.f;
}
static void elrs_gain(void){
    const uint32_t of=elrs_power_of,full=elrs_full;const uint64_t power=elrs_power;
    if(of<200)return;
    elrs_power=0;elrs_power_of=elrs_full=0;elrs_level=(float)power/of+1;elrs_clipped=full*1000u/of;
    elrs_level_sum+=10.f*log10f(elrs_level);elrs_level_of++;
    /* smoothed as ExpressLRS does, which takes 1/32 of every packet: a hop is 4 packets */
    if(gain_mode==GAIN_MANUAL)elrs_dbm_mean=elrs_link.state==ELRS_TRACK && elrs_dbm_mean<0?elrs_dbm_mean+(elrs_dbm()-elrs_dbm_mean)/8:elrs_link.state==ELRS_TRACK?elrs_dbm():0;
    if(elrs_gain_fixed)return;
    int next=gain_mode==GAIN_MANUAL?(int)gain_code:(int)ELRS_GAIN_SEARCH;
    if(elrs_link.state!=ELRS_TRACK)next=ELRS_GAIN_SEARCH;
    else if(elrs_clipped>20)next-=8;
    else if(elrs_level>50000)next-=3;
    else if(elrs_level<6000)next+=3;
    if(next<0)next=0;
    if(next>(int)ELRS_GAIN_MOST)next=ELRS_GAIN_MOST;
    if(gain_mode==GAIN_MANUAL && next==(int)gain_code)return;
    gain_mode=GAIN_MANUAL;gain_code=next;gain_apply();
}
static void elrs_hop(void *unused){
    (void)unused;
    if(!elrs.hop)return;
    if(elrs_method==2)elrs_correct();
    int64_t change,begin=elrs_now();
    portENTER_CRITICAL(&elrs_lock);
    unsigned mhz=ELRS_LO_FIRST+elrs_link_channel(&elrs_link,begin,elrs_guard,&change);
    portEXIT_CRITICAL(&elrs_lock);
    if(mhz!=elrs_mhz){
        elrs_tune(mhz,elrs_method);elrs_mhz=mhz;elrs_hops++;
        unsigned took=(unsigned)(elrs_now()-begin);if(took>elrs_tune_max)elrs_tune_max=took;
    }
    if(elrs.fly)elrs_gain();
    int64_t wait=change-elrs_now();
    if(wait<0 && (unsigned)-wait>elrs_late_max)elrs_late_max=(unsigned)-wait;
    (void)esp_timer_start_once(elrs_timer,wait<50?50:wait>50000?50000:wait);
}
static unsigned elrs_running(void){return elrs.bytes;}
/* While hopping along and hearing packets: red, green, blue, pause. */
#define ELRS_LED_STEP_US 250000
static unsigned elrs_led_shown;
static void elrs_led(unsigned step){ /* 1 red, 2 green, 3 blue, 0 off */
    if(step==elrs_led_shown)return;
    elrs_led_shown=step;led_colour(step==1,step==2,step==3);
}
static void elrs_stopped(void){
    elrs_watch(false);elrs.fly=false;
    elrs_led(0);
    if(elrs.hop){
        elrs.hop=false;(void)esp_timer_stop(elrs_timer);
        vTaskDelay(2); /* a hop in progress ends, and sees hop=false */
        (void)esp_timer_stop(elrs_timer);
    }
    elrs.bytes=0;
}
static bool elrs_listen(void){
    const bool hop=elrs.hop;
    lora_rx_start(hop?elrs_queue:lora_queue);lora_rx_fixed(elrs.bytes==8?elrs_rate->symbols:elrs_symbols(elrs.bytes),lora_phy.invert?-ELRS_TUNING_HZ:ELRS_TUNING_HZ);
    if(elrs.bytes==8)lora_rx_spread(elrs_rate->sf,elrs_rate->extra);
    lora_application=false;
    if(hop){
        elrs_calibrate();set_rf_freq_offset(0,frequency_mhz,0);
        elrs_epoch=esp_timer_get_time();elrs_samples=0;elrs_gap_seen=false;elrs_unsettle();elrs_gaps=elrs_restarts=elrs_nudges=0;
#if CONFIG_ESP_SDR_BOOT_FOLLOW
        elrs_first_began=0;
#endif
        elrs_mhz=frequency_mhz;elrs_tune_max=elrs_late_max=0;elrs_report_at=0;elrs_link_start(&elrs_link,elrs.bytes);
        if(elrs.bytes==8)elrs_link.period=elrs_rate->period;
#if CONFIG_ESP_SDR_BOOT_FOLLOW /* not bound: starts at once if it hears the last radio again, learns any other */
        memcpy(elrs_link.uid,elrs_saved_uid(),4);elrs_order(elrs_link.uid,elrs_link.order);
        elrs_link.known=(elrs_link.uid[0]|elrs_link.uid[1]|elrs_link.uid[2]|elrs_link.uid[3])!=0;
#else
        if(elrs.fly)elrs_link_bind(&elrs_link,elrs_saved_uid());
#endif
    }
    modem_ring_decoder_sink(hop?elrs_block:lora_rx_block);modem_ring_decoder_reset(hop?elrs_gap:lora_rx_discontinuity);
    modem_ring_raw_sink(hop && elrs_cores==1?elrs_raw:NULL);
    elrs.change_at=esp_timer_get_time()+ELRS_TRY_US;
    if(!modem_ring_start(modem_node,1,true)){elrs.bytes=0;return false;}
    modem_health_active=true;modem_health.sessions++;
    if(hop && !elrs_timer){
        const esp_timer_create_args_t args={.callback=elrs_hop,.name="elrs_hop"};
        if(esp_timer_create(&args,&elrs_timer)!=ESP_OK){(void)modem_ring_stop();elrs.bytes=0;elrs.hop=false;return false;}
    }
    if(hop)(void)esp_timer_start_once(elrs_timer,20000);
    return true;
}
static void elrs_hop_frame(const uint8_t *p,unsigned wrong,uint32_t samples,const lora_rx_info_t *info){
    if(wrong>ELRS_WRONG_MAX || (int32_t)(samples-elrs_settled)<0 || elrs_lag==INT32_MAX)return;
    int64_t at=elrs_when(samples);
    /* Only this task changes the link, so working on a copy is safe. */
    static elrs_link_t next;next=elrs_link;
    int32_t error=(int32_t)((at-next.end)%(int32_t)next.period);
    if(error>(int32_t)next.period/2)error-=next.period;
    bool good=elrs_link_packet(&next,p,at);
    if(!good){memcpy(elrs_link.maybe,next.maybe,4);return;}   /* Model Match: the first of two SYNC packets */
    unsigned mhz=elrs_mhz;bool begin=next.state!=elrs_link.state;
    portENTER_CRITICAL(&elrs_lock);elrs_link=next;portEXIT_CRITICAL(&elrs_lock);
    elrs.automatic=false;
    if(elrs.fly){elrs_reply_snr(info->quality);elrs_fly_packet(p,at);return;}
    if(begin){elrs_report_at=0;}
    char h[200];unsigned used=snprintf(h,sizeof(h),"ELRSHOPRX %" PRIu32 " %u %u %u.4 %" PRId32 " %u %u %" PRId32 " ",
        (uint32_t)(esp_timer_get_time()/1000),next.state,(unsigned)(next.count&255u),mhz+2u,info->cfo,info->quality,wrong,error);
    for(unsigned j=0;j<elrs.bytes;j++)used+=snprintf(h+used,sizeof(h)-used,"%02x",p[j]);
    snprintf(h+used,sizeof(h)-used,"\n");reply(h);
}
static void elrs_hop_poll(void){
    if(elrs_gap_seen){elrs_gap_seen=false;elrs_gaps++;if(!elrs.fly)reply("ELRSGAP\n");}
    if(!modem_ring_running() && !elrs_replying){ /* it stops itself when it loses track of the samples */
        lora_rx_discontinuity();elrs_unsettle();elrs_restarts++;
        (void)modem_ring_start(modem_node,1,true);
    }
    if(elrs_link.learning){
        static elrs_link_t next;next=elrs_link;
        if(elrs_learn_step(&next))elrs_report_at=0;
        portENTER_CRITICAL(&elrs_lock);elrs_link=next;portEXIT_CRITICAL(&elrs_lock);
    }
    int64_t now=elrs_now();
    portENTER_CRITICAL(&elrs_lock);bool lost=elrs_link_check(&elrs_link,now);portEXIT_CRITICAL(&elrs_lock);
    if(lost && !elrs.fly)reply("ELRSLOST\n");
    unsigned step=(unsigned)(now/ELRS_LED_STEP_US%5); /* the last two steps are the pause */
#if CONFIG_ESP_SDR_BOOT_FOLLOW /* the colours of etx_colour(), so that both boards' LEDs agree */
    int64_t since=now-elrs_link.end;
    step=elrs_place(&elrs_link,elrs_link.count+(uint32_t)(since>0?(since+(int)elrs_link.period-1)/(int)elrs_link.period:0))/16u%3u;
#endif
    bool heard=elrs_link.state==ELRS_TRACK && now-elrs_link.good<300000;
    if(elrs_link.state==ELRS_LEARN)elrs_led(now/60000&1?3:0); /* working out the hop order: quick blue flicker */
    else elrs_led(heard && step<3?step+1:!heard && elrs.fly && !step); /* no radio: red blink */
    if(elrs.fly)return;
    if(elrs_report_at && now<elrs_report_at)return;
    /* Packets sent so far, by the link's clock. */
    const elrs_link_t *l=&elrs_link;
    uint32_t count=l->count+(uint32_t)((now-l->end)/(int32_t)l->period),got=l->track_got;
    bool track=l->state==ELRS_TRACK;
    if(!elrs_report_at){elrs_report_count=count;elrs_report_got=got;}
    char h[160];snprintf(h,sizeof(h),"ELRSLINK %" PRIu32 " %u %02x%02x%02x%02x %u %u %u %u %u %u\n",(uint32_t)(esp_timer_get_time()/1000),l->state,
        l->uid[0],l->uid[1],l->uid[2],l->uid[3],track?(unsigned)(count-elrs_report_count):0u,track?(unsigned)(got-elrs_report_got):l->heard_total,
        (unsigned)l->best,(unsigned)l->second,elrs_tune_max,elrs_late_max);reply(h);
    elrs_report_count=count;elrs_report_got=got;elrs_report_at=now+1000000;elrs_tune_max=elrs_late_max=0;
}
/* The ring runs, so this also shows whether retuning disturbs reception. */
static void elrs_follow_test(unsigned count){
    if(!modem_idle())return;
    frequency_mhz=ELRS_LO_FIRST+ELRS_SYNC_CHANNEL;rx_ready=false;prepare_rx();
    elrs.bytes=8;elrs.automatic=false;elrs.hop=true;elrs_hops=0;
    if(!elrs_listen()){elrs.hop=false;reply("ERR elrs_tune\n");return;}
    vTaskDelay(15); /* the sample clock settles */
    int64_t now=elrs_now();
    portENTER_CRITICAL(&elrs_lock);
    elrs_link.uid[0]=1;elrs_link.uid[3]=2;elrs_order(elrs_link.uid,elrs_link.order);
    elrs_link.count=256;elrs_link.end=elrs_link.good=now;elrs_link_state(&elrs_link,ELRS_TRACK);
    portEXIT_CRITICAL(&elrs_lock);
    vTaskDelay(count*27);
    unsigned most=elrs_tune_max,late=elrs_late_max,hops=elrs_hops;
    bool stopped=modem_idle();
    modem_ring_stats_t r=modem_ring_stats();char h[200];
    snprintf(h,sizeof(h),"ELRSTUNE follow method=%u hops=%u most_us=%u late_us=%u adc_overruns=%" PRIu32 " bb_overruns=%" PRIu32 " status=%" PRIu32 " depth=%" PRIu32 " stopped=%u\n",
        elrs_method,hops,most,late,r.overruns,r.bb_overruns,r.status,r.bb_depth_max,stopped);reply(h);
}
/* Retunes in a scattered order, with the right capacitor value and with wrong
 * ones, which shows that the check can fail and which way. */
static void elrs_lock_test(void){
    if(!modem_idle())return;
    elrs_calibrate();char h[160];unsigned low=511,high=0;
    for(unsigned k=0;k<ELRS_CHANNELS;k++){if(elrs_pll[k].cap<low)low=elrs_pll[k].cap;if(elrs_pll[k].cap>high)high=elrs_pll[k].cap;}
    for(int error=-40;error<=40;error+=error>-10 && error<10?2:10){
        unsigned bad[2]={0},most=0,seen[4]={0};
        for(unsigned n=0;n<400;n++){
            int64_t begin=esp_timer_get_time();elrs_load(n*37u%ELRS_CHANNELS,error);
            unsigned took=(unsigned)(esp_timer_get_time()-begin);if(took>most)most=took;
            esp_rom_delay_us(20);bad[0]+=elrs_unlocked()!=0;
            esp_rom_delay_us(80);unsigned state=elrs_unlocked();bad[1]+=state!=0;seen[state]++;
        }
        snprintf(h,sizeof(h),"ELRSLOCK cap_error=%d retunes=400 out_of_range_20us=%u out_of_range_100us=%u most_us=%u caps=%u..%u readings=%u,%u,%u,%u\n",error,bad[0],bad[1],most,low,high,seen[0],seen[1],seen[2],seen[3]);reply(h);
    }
    rx_ready=false;prepare_rx();reply("OK\n");
}
static void elrs_load_report(void){
    modem_ring_stats_t r=modem_ring_stats();lora_rx_stats_t s=lora_rx_stats();char h[240];
    /* 15 cycles of 240 MHz pass per ADC sample. */
    unsigned share=s.input?(unsigned)(r.work*1000/(15ull*4*s.input)):0;
    unsigned cycles=0,worst=0;const bool idle=!modem_ring_running();
    if(idle){for(unsigned k=0;k<1100;k++)IQ_BUFFER[k]=esp_random();worst=lora_rx_raw_check(IQ_BUFFER,&cycles);}
    snprintf(h,sizeof(h),"ELRSLOAD cores=%u busy=%u.%u%% ffts=%" PRIu32 " fft_cycles=%" PRIu32 " longest_slice=%" PRIu32 " overruns=%" PRIu32 " idle_check=%u chip_cycles=%u.%03u worst_difference=%u\n",
        elrs_cores,share/10,share%10,s.ffts,s.ffts?s.fft_cycles/s.ffts:0,r.slice_max,r.overruns,idle,cycles/1000,cycles%1000,worst);reply(h);
}
static void elrs_tune_test(unsigned method,unsigned count){
    if(method==3){elrs_follow_test(count);return;}
    if(!modem_idle())return;
    elrs_calibrate();
    lora_rx_start(NULL);modem_ring_decoder_sink(lora_rx_block);modem_ring_decoder_reset(lora_rx_discontinuity);
    if(!modem_ring_start(modem_node,1,true)){reply("ERR elrs_tune\n");return;}
    unsigned most=0,least=~0u;uint64_t total=0;
    for(unsigned k=0;k<count;k++){
        int64_t begin=esp_timer_get_time();elrs_tune(2398u+k*37u%80u,method);
        unsigned took=(unsigned)(esp_timer_get_time()-begin);
        total+=took;if(took>most)most=took;
        if(took<least)least=took;
        vTaskDelay(5);
    }
    (void)modem_ring_stop();
    modem_ring_stats_t r=modem_ring_stats();
    char h[200];snprintf(h,sizeof(h),"ELRSTUNE method=%u count=%u least_us=%u mean_us=%u most_us=%u adc_overruns=%" PRIu32 " bb_overruns=%" PRIu32 " status=%" PRIu32 " depth=%" PRIu32 "\n",
        method,count,least,(unsigned)(total/count),most,r.overruns,r.bb_overruns,r.status,r.bb_depth_max);
    (void)modem_idle();reply(h);
}
static void elrs_frame(const uint8_t *symbols,unsigned count,uint32_t samples,const lora_rx_info_t *info){
    const bool eight=elrs.bytes==8;
    if(count!=(eight?elrs_rate->symbols:elrs_symbols(elrs.bytes)))return;
    uint8_t p[13];unsigned wrong=elrs_decode_sf(eight?elrs_rate->sf:7,count,symbols,elrs.bytes,p);
    if(elrs.hop){elrs_hop_frame(p,wrong,samples,info);return;}
    if(wrong<=ELRS_WRONG_MAX)elrs.automatic=false;
    char h[200];unsigned used=snprintf(h,sizeof(h),"ELRSRX %" PRIu32 " %u %" PRId32 " %u %u ",
        (uint32_t)(esp_timer_get_time()/1000),lora_phy.invert,info->cfo,info->quality,wrong);
    for(unsigned j=0;j<elrs.bytes;j++)used+=snprintf(h+used,sizeof(h)-used,"%02x",p[j]);
    h[used++]=' ';
    for(unsigned j=0;j<count;j++)used+=snprintf(h+used,sizeof(h)-used,"%02x",symbols[j]);
    snprintf(h+used,sizeof(h)-used,"\n");reply(h);
}
static void elrs_poll(void){
    if(elrs.bytes && elrs.hop)elrs_hop_poll();
    if(!elrs.bytes || !elrs.automatic || esp_timer_get_time()<elrs.change_at)return;
    unsigned bytes=elrs.bytes;bool hop=elrs.hop;
    if(!modem_idle())return;
    elrs.bytes=bytes;elrs.hop=hop;lora_phy.invert=!lora_phy.invert;(void)elrs_listen();
}
