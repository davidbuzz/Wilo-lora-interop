/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* Tests 9a and 10: the following receiver answers its transmitter with ExpressLRS link statistics, in the slots that
 * the telemetry ratio in the SYNC packet leaves empty.
 * Only with CONFIG_ESP_SDR_BOOT_FOLLOW, and only to
 * the bench sender's made-up ID and to the radio whose binding is saved in this board's flash. To any other it only listens.
 *
 * The receiver works in pieces of 0.8 ms and the way between receiving and sending is slow, so the
 * packet before the empty slot is given up. So with 1:2 and 1:4 it answers only every 8th slot. The signal strength
 * sent is approximate, see elrs_dbm(). A line a second:
 *   ELRSREPLY <sent> <failed> <SNR, quarter dB> <longest us: stop, waveform, transmitter on, back to receiving> <least time to spare us> <last failure>
 * Failures: 1, 2 the DAC was fed late, 4 no waveform, 5 no time left, 6 the receiver did not stop. */
#if CONFIG_ESP_SDR_BOOT_FOLLOW
#define ERP_BENCH "\x39\x85\x57\x9d"    /* phrase "buzz-bench-test-6" */
static uint8_t erp_own[4];static bool erp_bound;   /* the saved binding */
static bool elrs_reply_allowed(const uint8_t *uid){
    return !memcmp(uid,ERP_BENCH,4) || (erp_bound && !((uid[0]^erp_own[0])&127u) && !memcmp(uid+1,erp_own+1,3));
}
static struct {
    unsigned sent,failed,why,make,stop,tables,key,again;int spare;
    volatile int8_t snr;elrs_msp_t msp;
} erp;
static void elrs_reply_heard(const uint8_t *p){
    if((p[0]&3u)!=1 || !elrs_reply_allowed(elrs_link.uid) || !elrs_msp_packet(&erp.msp,p))return;
    const int model=elrs_msp_model(&erp.msp);
    if(model>=0 && model!=elrs_model){elrs_model_at=esp_timer_get_time()+1000000;elrs_model_new=model;}
}
/* The FFT gathers the signal in one bin, so the peak's share of the power is S/(S+N) before despreading */
static void elrs_reply_snr(unsigned quality){
    float q=quality<1?1:quality>999?999:quality;erp.snr=(int8_t)lrintf(40.f*log10f(q/(1000.f-q)));
}
/* What the packet says: -dBm */
static uint8_t elrs_reply_rssi(void){
    const int dbm=(int)lrintf(elrs_dbm_mean);
    return (uint8_t)(dbm>-1?1:dbm<-127?127:-dbm);
}
static void erp_most(unsigned *most,int64_t since){unsigned t=(unsigned)(esp_timer_get_time()-since);if(t>*most)*most=t;}
/* On core 1. Made once: there is no memory for a new task each time. */
static TaskHandle_t erp_feeder;
static void elrs_reply_feed(void *unused){(void)unused;for(;;){(void)ulTaskNotifyTake(pdTRUE,portMAX_DELAY);etx_play();}}
/* start: esp_timer's time at which the answer begins; stop: the link's time at which to end receiving */
static void elrs_reply(int64_t start,int64_t stop){
    uint8_t p[8],s[24];const elrs_rate_t *rate=elrs_rate;const elrs_link_t *l=&elrs_link;
    const elrs_stats_t stats={elrs_reply_rssi(),elrs_rc_quality(&elrs_rc,l->count,elrs_silent(l->ratio)),erp.snr,elrs_mine(l),erp.msp.confirm};
    int64_t t=esp_timer_get_time();
    /* the packet, while still receiving */
    elrs_reply_packet(l->uid,&stats,p);elrs_encode_sf(rate->sf,rate->symbols,p,8,s);
    const bool made=lora_stream_put(0,s,rate->symbols) && lora_stream_put(1,s,0);
    erp_most(&erp.make,t);while(elrs_now()<stop){}
    t=esp_timer_get_time();
    elrs_replying=true;__asm__ volatile("memw" ::: "memory");
    bool ok=modem_ring_stop();erp_most(&erp.stop,t);t=esp_timer_get_time();
    if(!ok)erp.why=6;
    if(ok){
        memset(&etx,0,sizeof(etx));etx.fixed=ELRS_CHANNELS;etx.period=rate->period*40u;ok=made;
        etx_half(IQ_BUFFER,0);etx_half(IQ_BUFFER+FEED_HALF,1);
        etx.other=1;etx_half((uint32_t *)0x3fcc0000u,2);etx_half((uint32_t *)0x3fcc0000u+FEED_HALF,1);
        erp_most(&erp.tables,t);t=esp_timer_get_time();
        prepare_tx(0);phy_stop_tx_tone(1);elrs_load(elrs_mhz-ELRS_LO_FIRST,0);
        etx.owner=REG_READ(SRAM_OWNER_REG);
        REG_WRITE(S3_RX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,(etx.owner&~15u)|4u);
        erp_most(&erp.key,t);
        etx.begin_at=start;etx.blocks_most=(rate->air+48u+203u)/204u;     /* 204 us each */
        int spare=(int)(start-esp_timer_get_time());if(spare<erp.spare)erp.spare=spare;
        if(ok && spare>200){
            xTaskNotifyGive(erp_feeder);
            while(!etx.done)vTaskDelay(1);
            if(etx.status){erp.why=etx.status;ok=false;}
        }else{erp.why=ok?5:4;ok=false;}
        t=esp_timer_get_time();
        REG_WRITE(S3_TX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,etx.owner);tx_teardown();
        /* prepare_rx() without its slow way to tune */
        phy_stop_tx_tone(1);phy_pbus_workmode();phy_pbus_xpd_tx_off();phy_pbus_xpd_rx_on(1);phy_set_rxclk_en(1);gain_apply();
        elrs_load(elrs_mhz-ELRS_LO_FIRST,0);
    }
    (void)modem_ring_start(modem_node,1,true);
    erp_most(&erp.again,t);
    elrs_replying=false;
    if(ok)erp.sent++;else erp.failed++;
}
#define ERP_NEED_US 4600u
/* The chirps of a packet rate, about 7 ms of work */
static const elrs_rate_t *erp_rate;
static bool elrs_reply_waves(const elrs_rate_t *rate){
    lora_wave_spread(rate->sf,rate->preamble,rate->extra);erp_rate=rate;
    return lora_stream_start((void *)0x3fcb0000u,ELRS_TX_OFFSET,rate->period*40u);
}
static void elrs_reply_task(void *unused){
    (void)unused;int64_t report=0;uint32_t last=0;
    for(;;){
        vTaskDelay(1);
        int64_t time=esp_timer_get_time();
        if(time>=report){
            report=time+1000000;char h[220];
            snprintf(h,sizeof(h),"ELRSREPLY %u %u %d %u %u %u %u %d %u gain=%d level=%u clipped=%u/1000 mean=%.1f dB of %u rssi=-%u model=%u match=%u rate=%u make=%u\n",erp.sent,erp.failed,erp.snr,erp.stop,erp.tables,erp.key,erp.again,erp.spare,erp.why,
                gain_mode==GAIN_MANUAL?(int)gain_code:-1,(unsigned)elrs_level,elrs_clipped,elrs_level_of?elrs_level_sum/elrs_level_of:0.f,elrs_level_of,elrs_reply_rssi(),elrs_model,elrs_mine(&elrs_link),elrs_rate->hz,erp.make);reply(h);elrs_level_sum=0;elrs_level_of=0;
            erp.make=erp.stop=erp.tables=erp.key=erp.again=0;erp.spare=99999;
        }
        portENTER_CRITICAL(&elrs_lock);const unsigned state=elrs_link.state;const uint32_t count=elrs_link.count;const int64_t end=elrs_link.end,good=elrs_link.good;const unsigned silent=elrs_silent(elrs_link.ratio);const bool allowed=elrs_reply_allowed(elrs_link.uid);portEXIT_CRITICAL(&elrs_lock);
        int64_t now=elrs_now();
        if(!allowed || !elrs.fly || state!=ELRS_TRACK || !elrs_rc.live || now-good>100000)continue;
        /* the next empty slot, and the end of the last packet to receive before it */
        if(silent<2)continue;                   /* the radio wants no telemetry */
        const elrs_rate_t *rate=elrs_rate;
        if(erp_rate!=rate || elrs_waves_gone){elrs_waves_gone=false;elrs_reply_waves(rate);continue;}
        /* Stopping, starting to send and all else takes about 4.5 ms: how many packets before the answer to stop */
        unsigned early=2;while(early*rate->period-rate->air<ERP_NEED_US)early++;
        const uint32_t step=silent<8?8:silent,empty=(count+step)&~(step-1u);
        int64_t stop=end+(int64_t)(int32_t)(empty-early-count)*rate->period+100;
        if(empty==last || now<stop-2000 || now>stop+800)continue;      /* a look every ms, and 0.7 ms to make the packet */
        last=empty;
        /* `end` is when a packet was decoded, a buffer later than it ended. The samples themselves began at
         * elrs_first_began, and elrs_lag (quarters of a us) is what elrs_when() adds. */
        elrs_reply(elrs_first_began+end-elrs_lag/4+(int64_t)(int32_t)(empty-count)*rate->period-rate->air,stop);
    }
}
static void elrs_reply_start(void){
    erp.spare=99999;tx_backoff=80;elrs_msp_start(&erp.msp);
    /* The chirp tables take 7 ms to make. The receiver gets banks 1 and 2, so that they can stay in bank 0. */
    (void)lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=ELRS_INVERT(ERP_BENCH);
    if(!modem_ring_banks(2) || !elrs_reply_waves(elrs_rate)){reply("ERR elrs_reply\n");return;}
    if(xTaskCreatePinnedToCore(elrs_reply_feed,"elrs_feed",2560,NULL,5,&erp_feeder,1)!=pdPASS ||
       xTaskCreatePinnedToCore(elrs_reply_task,"elrs_reply",3584,NULL,3,NULL,0)!=pdPASS)reply("ERR elrs_reply_memory\n");
}
#else
static void elrs_reply_heard(const uint8_t *p){(void)p;}
static void elrs_reply_snr(unsigned quality){(void)quality;}
#endif
