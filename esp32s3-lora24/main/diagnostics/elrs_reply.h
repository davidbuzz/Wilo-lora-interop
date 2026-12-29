/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* Test 9a: the following receiver answers its transmitter, in the slot that is empty for that, 1 in 16.
 * Only with CONFIG_ESP_SDR_BOOT_FOLLOW, only to the bench sender's made-up ID.
 *
 * The receiver works in pieces of 0.8 ms and the way between receiving and sending is slow, so the
 * packet before the empty slot is given up: receiving stops after packet 14 of 0..15, and starts
 * again after the answer. Every answer has a running number. The Pico sends the last number it got
 * back as channel 4, so a line a second tells about both directions:
 *   ELRSREPLY <sent> <came back> <last number> <failed> <longest us: stop, waveform, transmitter on, back to receiving> <least time to spare us> <last failure>
 * Failures: 1, 2 the DAC was fed late, 4 no waveform, 5 no time left, 6 the receiver did not stop. */
#if CONFIG_ESP_SDR_BOOT_FOLLOW
static struct {
    volatile unsigned sent,back;unsigned failed,why,stop,tables,key,again;int spare;
    volatile uint8_t number;volatile bool confirmed;
} erp;
static void elrs_reply_heard(const uint8_t *p){
    unsigned raw=(p[4]>>6|(unsigned)p[5]<<2)&1023u;     /* channel 4: number*4+1, or the middle, 512 */
    if((raw&3u)==1 && (uint8_t)(raw>>2)==erp.number && !erp.confirmed){erp.confirmed=true;erp.back++;}
}
static void erp_most(unsigned *most,int64_t since){unsigned t=(unsigned)(esp_timer_get_time()-since);if(t>*most)*most=t;}
/* On core 1. Made once: there is no memory for a new task each time. */
static TaskHandle_t erp_feeder;
static void elrs_reply_feed(void *unused){(void)unused;for(;;){(void)ulTaskNotifyTake(pdTRUE,portMAX_DELAY);etx_play();}}
/* start: esp_timer's time at which the answer begins */
static void elrs_reply(int64_t start){
    uint8_t p[8],s[21];const elrs_link_t *l=&elrs_link;
    const uint8_t data[5]={0,0,elrs_rc_quality(&elrs_rc,l->count,elrs_silent(l->ratio)),0,(uint8_t)(erp.number+1u)};
    int64_t t=esp_timer_get_time();
    elrs_replying=true;__asm__ volatile("memw" ::: "memory");
    bool ok=modem_ring_stop();erp_most(&erp.stop,t);t=esp_timer_get_time();
    if(!ok)erp.why=6;
    if(ok){
        memset(&etx,0,sizeof(etx));etx.fixed=ELRS_CHANNELS;
        elrs_reply_packet(l->uid,data,p);elrs_encode(p,8,s);
        ok=lora_stream_put(0,s,21) && lora_stream_put(1,s,0);
        etx_half(IQ_BUFFER,0);etx_half(IQ_BUFFER+FEED_HALF,1);
        etx.other=1;etx_half((uint32_t *)0x3fcc0000u,2);etx_half((uint32_t *)0x3fcc0000u+FEED_HALF,1);
        erp_most(&erp.tables,t);t=esp_timer_get_time();
        prepare_tx(0);phy_stop_tx_tone(1);elrs_load(elrs_mhz-ELRS_LO_FIRST,0);
        etx.owner=REG_READ(SRAM_OWNER_REG);
        REG_WRITE(S3_RX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,(etx.owner&~15u)|4u);
        erp_most(&erp.key,t);
        etx.begin_at=start;etx.blocks_most=29;          /* 29 * 204 us: 48 us longer than a packet */
        int spare=(int)(start-esp_timer_get_time());if(spare<erp.spare)erp.spare=spare;
        if(ok && spare>200){
            erp.number=data[4];erp.confirmed=false;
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
static void elrs_reply_task(void *unused){
    (void)unused;int64_t report=0;uint32_t last=0;
    for(;;){
        vTaskDelay(1);
        int64_t time=esp_timer_get_time();
        if(time>=report){
            report=time+1000000;char h[160];
            snprintf(h,sizeof(h),"ELRSREPLY %u %u %u %u %u %u %u %u %d %u\n",erp.sent,erp.back,erp.number,erp.failed,erp.stop,erp.tables,erp.key,erp.again,erp.spare,erp.why);reply(h);
            erp.stop=erp.tables=erp.key=erp.again=0;erp.spare=99999;
        }
        portENTER_CRITICAL(&elrs_lock);const unsigned state=elrs_link.state;const uint32_t count=elrs_link.count;const int64_t end=elrs_link.end,good=elrs_link.good;portEXIT_CRITICAL(&elrs_lock);
        int64_t now=elrs_now();
        if(!elrs.fly || state!=ELRS_TRACK || !elrs_rc.live || now-good>100000)continue;
        /* the next empty slot, and the end of the last packet to receive before it */
        uint32_t empty=(count+16u)&~15u;
        int64_t stop=end+(int64_t)(int32_t)(empty-2u-count)*ELRS_SEND_PERIOD_US+100;
        if(empty==last || now<stop || now>stop+1500)continue;
        last=empty;
        /* `end` is when a packet was decoded, a buffer later than it ended. The samples themselves began at
         * elrs_first_began, and elrs_lag (quarters of a us) is what elrs_when() adds. */
        elrs_reply(elrs_first_began+end-elrs_lag/4+(int64_t)(int32_t)(empty-count)*ELRS_SEND_PERIOD_US-5868);
    }
}
static void elrs_reply_start(void){
    erp.spare=99999;tx_backoff=80;
    /* The chirp tables take 7 ms to make. The receiver gets banks 1 and 2, so that they can stay in bank 0. */
    (void)lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=elrs_saved.invert;
    if(!modem_ring_banks(2) || !lora_stream_start((void *)0x3fcb0000u,ELRS_TX_OFFSET,ELRS_TX_PERIOD)){reply("ERR elrs_reply\n");return;}
    if(xTaskCreatePinnedToCore(elrs_reply_feed,"elrs_feed",2560,NULL,5,&erp_feeder,1)!=pdPASS ||
       xTaskCreatePinnedToCore(elrs_reply_task,"elrs_reply",3584,NULL,3,NULL,0)!=pdPASS)reply("ERR elrs_reply_memory\n");
}
#else
static void elrs_reply_heard(const uint8_t *p){(void)p;}
#endif
