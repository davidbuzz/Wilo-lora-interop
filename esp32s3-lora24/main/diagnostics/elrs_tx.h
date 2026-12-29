/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* Tests 6 and 11: an ExpressLRS 3.x transmitter, 150, 250 or 500 Hz, hopping over 80 channels. Bench use only.
 *   ELRSTX <seconds> <binding-ID bytes 2..5, hex> <channel 0..79, or 80 to hop>      at 150 Hz
 * Any line on the serial port ends it. Throttle is down and the arm switch low, always.
 *
 * The DAC plays one endless signal, packets with silence between them, and the oscillator is retuned in the silence
 * after every fourth packet.
 *   core 1  feeds the DAC, interrupts off (as dac_feed.h does, with 64-bit time)
 *   core 0  makes the packets, up to 7 slots ahead; its esp_timer retunes
 *
 * Two-way when it hops: 1 slot in 16 is the receiver's. Core 1 then stops the DAC as soon as the packet before has ended,
 * listens, and starts the DAC again. Listening is on the oscillator setting of sending: both are 2.5 MHz below the
 * channel. The way back to sending takes longer than the gap between packets, so the packet after an answer is not sent. If that
 * would be a SYNC packet, which receivers cannot do without, the S3 sends it and does not listen: 1 answer in 20. */
#include "elrs_send.h"
#define ELRS_TX_OFFSET 2400000u         /* channel k is 2400.4 + k MHz, the LO 2398 + k */
#define ELRS_TX_HOP_US 100u             /* after a packet has ended */
#define ELRS_TX_SECONDS 600u
_Static_assert(LORA_STREAM_BYTES<=65536u,"tables and slots must fit RF bank 1");
static struct {
    elrs_send_t send;const elrs_rate_t *rate;uint32_t first;unsigned fixed;
    unsigned owner,copy_max,late,status;uint32_t blocks;
    volatile bool stop,done,started;volatile int64_t epoch;
    int64_t begin_at;uint32_t blocks_most;     /* 0: at once, without end */
    uint32_t period;                            /* samples in a slot */
    unsigned other;                             /* the bank that takes turns with bank 2: 0 or 1 */
    uint32_t block0;int64_t end_at;             /* the first block; when to stop, 0: not */
    bool listen;
    uint32_t hop_slot;unsigned hops,hop_late,hop_took,nudges,channel;
} etx;
static esp_timer_handle_t etx_timer;
static unsigned etx_channel(uint32_t slot){return etx.fixed<ELRS_CHANNELS?etx.fixed:elrs_send_channel(&etx.send,etx.first+slot);}
IRAM_ATTR static void etx_half(uint32_t *dst,uint32_t half){
    uint64_t at=(uint64_t)half*FEED_HALF;
    uint32_t slot=(uint32_t)(at/etx.period);
    lora_stream_render(dst,slot,(uint32_t)(at-(uint64_t)slot*etx.period),FEED_HALF);
}
/* The first two blocks to play in bank 2, the next in the other */
IRAM_ATTR static void etx_fill(uint32_t block){
    uint32_t *other=(uint32_t *)(0x3fcb0000u+etx.other*65536u);
    etx_half(IQ_BUFFER,block);etx_half(IQ_BUFFER+FEED_HALF,block+1u);
    etx_half(other,block+2u);etx_half(other+FEED_HALF,block+1u);
}
IRAM_ATTR static void etx_play(void){
    const uint32_t half_cycles=FEED_HALF*6u,ctrl=FEED_WORDS|BIT(19);
    unsigned irq=portSET_INTERRUPT_MASK_FROM_ISR(),active=2;
    REG_WRITE(S3_TX_CTRL_REG,ctrl);
    while(esp_timer_get_time()<etx.begin_at){}
    uint32_t begin=esp_cpu_get_cycle_count();
    REG_WRITE(S3_TX_CTRL_REG,ctrl|BIT(31));
    const int64_t began=esp_timer_get_time();if(!etx.started){etx.epoch=began;etx.started=true;}
    /* in cycles, as esp_timer is too slow to ask in the loop below: that may be 512 cycles late at most */
    const uint32_t stop_at=begin+(uint32_t)(etx.end_at-began)*240u;const bool stops=etx.end_at!=0;
    for(uint32_t block=1;!etx.stop;block++){
        begin+=half_cycles;             /* now the cycle at which this block began to play */
        while((int32_t)(esp_cpu_get_cycle_count()-begin-FEED_GUARD)<0)if(stops && (int32_t)(esp_cpu_get_cycle_count()-stop_at)>=0)goto end;
        uint32_t late=esp_cpu_get_cycle_count()-begin-FEED_GUARD;if(late>etx.late)etx.late=late;
        if(late>512){etx.status=1;break;}
        if(etx.blocks_most && block>=etx.blocks_most)break;
        unsigned half=block&1u,next=active==2?etx.other:2;
        REG_WRITE(SRAM_OWNER_REG,(etx.owner&~15u)|(1u<<next));
        __asm__ volatile("memw" ::: "memory");
        uint32_t t=esp_cpu_get_cycle_count();
        uint32_t *released=(uint32_t *)(0x3fcb0000u+active*65536u);
        etx_half(released+half*FEED_HALF,etx.block0+block+2u);
        etx_half(released+(1u-half)*FEED_HALF,etx.block0+block+1u);
        active=next;etx.blocks=block;
        uint32_t cost=esp_cpu_get_cycle_count()-t;if(cost>etx.copy_max)etx.copy_max=cost;
        if((int32_t)(esp_cpu_get_cycle_count()-begin-half_cycles+FEED_GUARD)>0){etx.status=2;break;}
    }
end:
    REG_WRITE(S3_TX_CTRL_REG,0);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
    __asm__ volatile("memw" ::: "memory");
    if(!etx.listen || etx.status)etx.done=true;
}
/* ---- the answers, all on core 1 ---- */
static struct {
    volatile uint32_t replies,wrong,mended,listened,lost,late;  /* lost: samples missing; late: more than one packet not sent */
    volatile int64_t at;                                        /* the last answer */
    volatile uint8_t packet[8];
    unsigned to_rx,rx_end,to_tx;                                /* longest us: until it listens, until all is decoded, until it can send */
    int spare;                                                  /* least us left before the DAC had to start */
    uint32_t level;                                             /* most power at the ADC in a slice */
} ein;
#define EIN_BLOCK_US (FEED_HALF/40u)
#define EIN_AFTER_US 25                 /* listen this much longer than the answer lasts */
static bool etx_listens(uint32_t slot){
    const uint32_t count=etx.first+slot;
    return etx.listen && (count&255u)%(256u>>etx.send.ratio)==0 && elrs_send_place(count)%ELRS_CHANNELS!=0;
}
static void ein_packet(const uint8_t *symbols,const lora7_header_t *h,const lora_rx_info_t *info){
    (void)info;uint8_t p[8];
    const unsigned how=h->length==etx.rate->symbols?elrs_reply_read(etx.rate,etx.send.uid,symbols,p):0;
    if(!how){ein.wrong++;return;}
    for(unsigned k=0;k<8;k++)ein.packet[k]=p[k];
    ein.mended+=how==2;ein.at=esp_timer_get_time();ein.replies++;
}
IRAM_ATTR static void ein_raw(const uint32_t *words,unsigned first,unsigned count){
    uint32_t power=0;
    if(count>=512){
        for(unsigned k=0;k<16;k++){const uint32_t w=words[(first+k*29u)&16383u];const int i=(int32_t)(w<<22)>>22,q=(int32_t)(w<<12)>>22;power+=i*i+q*q;}
        if(power/16u>ein.level)ein.level=power/16u;
    }
    lora_rx_raw(words,first,count);
}
static void ein_most(unsigned *most,int64_t since){unsigned t=(unsigned)(esp_timer_get_time()-since);if(t>*most)*most=t;}
static void ein_listen(uint32_t slot){
    const int64_t start=etx.epoch+(int64_t)slot*etx.rate->period,end=start+etx.rate->air+EIN_AFTER_US;
    int64_t t=esp_timer_get_time();
    REG_WRITE(SRAM_OWNER_REG,etx.owner);tx_teardown();
    phy_stop_tx_tone(1);phy_pbus_workmode();phy_pbus_xpd_tx_off();phy_pbus_xpd_rx_on(1);phy_set_rxclk_en(1);gain_apply();
    elrs_load(etx_channel(slot),0);
    ein_most(&ein.to_rx,t);
    lora_rx_discontinuity();ein.level=0;
    if(!modem_ring_listen(end))ein.lost++;
    ein.listened++;ein_most(&ein.rx_end,end);t=esp_timer_get_time();
    /* the gain for the next one, as elrs_gain() */
    if(ein.level>50000 && gain_code>2)gain_code-=3;
    else if(ein.level<6000 && gain_code<ELRS_GAIN_SEARCH)gain_code+=3;
    prepare_tx(0);phy_stop_tx_tone(1);elrs_load(etx_channel(slot+1u),0);
    REG_WRITE(S3_RX_CTRL_REG,0);
    ein_most(&ein.to_tx,t);
}
static void etx_two_way(void){
    uint32_t slot=0;                    /* the next to be sent */
    while(!etx.stop){
        uint32_t answer=slot;while(!etx_listens(answer))answer++;
        etx.end_at=etx.epoch?etx.epoch+(int64_t)(answer-1u)*etx.rate->period+etx.rate->air+5:0;
        if(!etx.epoch){                 /* the first time: etx_play() sets the epoch as it starts */
            etx.end_at=esp_timer_get_time()+(int64_t)(answer-1u)*etx.rate->period+etx.rate->air+20;
        }
        etx_play();
        if(etx.stop || etx.status)break;
        ein_listen(answer);
        /* The DAC starts with a block, 204 us each, at least 50 us before the packet; four blocks take 0.4 ms to make */
        slot=answer+2u;int64_t begin;
        for(;;slot++){
            etx.block0=((uint64_t)slot*etx.rate->period-50u)/EIN_BLOCK_US;
            begin=etx.epoch+(int64_t)etx.block0*EIN_BLOCK_US;
            if(begin-esp_timer_get_time()>400)break;
            ein.late++;
        }
        etx_fill(etx.block0);
        REG_WRITE(SRAM_OWNER_REG,(etx.owner&~15u)|4u);
        const int spare=(int)(begin-esp_timer_get_time());if(spare<ein.spare)ein.spare=spare;
        etx.begin_at=begin;
    }
    etx.done=true;
}
static void etx_feed(void *unused){(void)unused;etx_play();vTaskDelete(NULL);}
/* hop_slot: the last packet before the next retune. */
static int64_t etx_hop_time(void){return etx.epoch+(int64_t)etx.hop_slot*etx.rate->period+etx.rate->air+ELRS_TX_HOP_US;}
static void etx_arm(void){int64_t wait=etx_hop_time()-esp_timer_get_time();(void)esp_timer_start_once(etx_timer,wait<1?1:wait);}
static void etx_hop(void *unused){
    (void)unused;
    if(etx.stop)return;
    if(etx_listens(etx.hop_slot+1u)){etx.hop_slot+=ELRS_PER_HOP;etx.hops++;etx.channel=etx_channel(etx.hop_slot);etx_arm();return;}  /* core 1 does it */
    int64_t begin=esp_timer_get_time();unsigned late=(unsigned)(begin-etx_hop_time()),state=elrs_unlocked();
    if(state){elrs_pll[etx.channel].cap=(elrs_pll[etx.channel].cap+(state==2?-1:1))&511u;etx.nudges++;} /* as elrs_correct() */
    etx.channel=etx_channel(etx.hop_slot+1u);elrs_load(etx.channel,0);
    unsigned took=(unsigned)(esp_timer_get_time()-begin);
    if(late>etx.hop_late)etx.hop_late=late;
    if(took>etx.hop_took)etx.hop_took=took;
    etx.hops++;etx.hop_slot+=ELRS_PER_HOP;etx_arm();
}
static bool etx_put(uint32_t slot){
    uint8_t p[8],s[24];const uint32_t count=etx.first+slot;
    etx.send.stick[0]=count*3u&1023u;etx.send.stick[1]=1023u-(count&1023u); /* ramps, so a receiver's output can be checked */
    bool on=elrs_send_packet(&etx.send,count,p) && !(slot && etx_listens(slot-1u));
    if(on)elrs_encode_sf(etx.rate->sf,etx.rate->symbols,p,8,s);
    return lora_stream_put(slot,s,on?etx.rate->symbols:0u);
}
/* The LED's colour, 0 to 2, from the hop place: 0.43 s each. A receiver that follows can show the same. */
static unsigned etx_colour(uint32_t slot){return elrs_send_place(etx.first+slot)/16u%3u;}
/* seconds 0: until a line comes on the serial port. False for a line, or if it could not start */
static bool elrs_transmit(unsigned seconds,uint32_t id,unsigned channel,const elrs_rate_t *rate){
    const uint8_t uid[4]={id>>24,id>>16,id>>8,id};
    if(!memcmp(uid,elrs_saved_uid(),4)){reply("ERR elrs_tx: that is the bound radio's own ID\n");return false;}
    if(!modem_idle())return false;
    if(!etx_timer){
        const esp_timer_create_args_t args={.callback=etx_hop,.name="elrs_tx"};
        if(esp_timer_create(&args,&etx_timer)!=ESP_OK){reply("ERR elrs_tx_timer\n");return false;}
    }
    const lora_phy_t phy=lora_phy;
    (void)lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=ELRS_INVERT(uid);
    memset(&etx,0,sizeof(etx));etx.fixed=channel;etx.rate=rate;etx.period=rate->period*40u;lora_wave_spread(rate->sf,rate->preamble,rate->extra);
    elrs_send_start(&etx.send,uid,4);etx.send.rate=rate->index;
    etx.first=ELRS_PER_HOP*(4u*ELRS_PLACES-1u);         /* one hop before the sync channel */
    /* Two-way: tables in bank 0, and banks 1 and 2 in turn for sending and for receiving */
    etx.listen=channel>=ELRS_CHANNELS && etx.send.ratio && modem_ring_banks(2);etx.other=etx.listen;
    bool ok=lora_stream_start((void *)(etx.listen?0x3fcb0000u:0x3fcc0000u),ELRS_TX_OFFSET,etx.period);
    uint32_t filled=0;
    for(;ok && filled<LORA_STREAM_SLOTS-1u;filled++)ok=etx_put(filled);
    etx.hop_slot=ELRS_PER_HOP-1u;etx.channel=etx_channel(0);
    if(!ok){lora_phy=phy;reply("ERR elrs_tx_frame\n");return false;}
    elrs_calibrate();
    const burst_gain_mode_t mode=gain_mode;const unsigned code=gain_code;
    if(etx.listen){
        memset(&ein,0,sizeof(ein));ein.spare=99999;gain_mode=GAIN_MANUAL;gain_code=ELRS_GAIN_SEARCH;
        lora_rx_start(ein_packet);lora_rx_fixed(rate->symbols,lora_phy.invert?-ELRS_TUNING_HZ:ELRS_TUNING_HZ);lora_rx_spread(rate->sf,rate->extra);
        modem_ring_decoder_sink(lora_rx_block);modem_ring_decoder_reset(lora_rx_discontinuity);modem_ring_raw_sink(ein_raw);
    }
    etx_fill(0);
    tx_led(true);
    prepare_tx(0);phy_stop_tx_tone(1);elrs_load(etx.channel,0);
    etx.owner=REG_READ(SRAM_OWNER_REG);
    REG_WRITE(S3_RX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,(etx.owner&~15u)|4u);
    TaskHandle_t task;
    if(etx.listen?!modem_ring_job(etx_two_way):xTaskCreatePinnedToCore(etx_feed,"elrs_tx",4096,NULL,4,&task,1)!=pdPASS){etx.status=3;etx.done=true;}
    while(!etx.started && !etx.done)vTaskDelay(1);
    char h[340];
    if(!etx.done){
        etx_arm();
        snprintf(h,sizeof(h),"ELRSTXON %08" PRIx32 " rate=%u channel=%u invert=%u backoff=%u\n",id,rate->hz,channel,lora_phy.invert,tx_backoff);reply(h);
    }
    const int64_t end=etx.epoch+(int64_t)seconds*1000000;char line[BURST_SERIAL_LINE_CAPACITY];
    unsigned colour=3;bool ended=true;int64_t report=etx.epoch+1000000;uint32_t replies=0;
    while(!etx.done){
        int64_t now=esp_timer_get_time();
        if(seconds && now>=end)etx.stop=true;
        if(burst_serial_poll_line(line,sizeof(line))){etx.stop=true;ended=false;}
        uint32_t playing=(uint32_t)((now-etx.epoch)/rate->period);
        /* the feeder works up to 3 halves, 0.6 ms, ahead: leave the slot before `playing` alone too */
        while(!etx.stop && filled<playing+LORA_STREAM_SLOTS-1u && etx_put(filled))filled++;
        if(channel>=ELRS_CHANNELS){     /* hopping: red, green, blue */
            /* not answered: the colours flicker */
            const bool dark=etx.listen && (!ein.replies || now-ein.at>500000) && (now/60000&1);
            unsigned step=dark?3u:etx_colour(playing);
            if(step!=colour){colour=step;led_colour(step==0,step==1,step==2);}
        }
        if(etx.listen && now>=report){
            report+=1000000;
            snprintf(h,sizeof(h),"ELRSTXLINK rate=%u slot=%" PRIu32 " listened=%" PRIu32 " replies=%" PRIu32 " (+%" PRIu32 ") wrong=%" PRIu32 " mended=%" PRIu32 " lost=%" PRIu32 " late=%" PRIu32 " to_rx=%uus decoded=%dus to_tx=%uus spare=%dus gain=%u level=%" PRIu32 " | rssi=-%u quality=%u%% snr=%d/4 match=%u\n",
                rate->hz,playing,ein.listened,ein.replies,ein.replies-replies,ein.wrong,ein.mended,ein.lost,ein.late,ein.to_rx,(int)ein.rx_end,ein.to_tx,ein.spare,gain_code,ein.level,
                ein.packet[2]&127u,ein.packet[4]&127u,(int8_t)ein.packet[5],ein.packet[3]>>7);reply(h);
            replies=ein.replies;
        }
        vTaskDelay(1);
    }
    etx.stop=true;(void)esp_timer_stop(etx_timer);vTaskDelay(2);(void)esp_timer_stop(etx_timer);
    REG_WRITE(S3_TX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,etx.owner);tx_teardown();tx_led(false);
    if(etx.listen){modem_ring_raw_sink(NULL);modem_ring_decoder_sink(NULL);modem_ring_decoder_reset(NULL);(void)modem_ring_banks(3);gain_mode=mode;gain_code=code;}
    lora_phy=phy;rx_ready=false;prepare_rx();s_loaded_words=0;
    snprintf(h,sizeof(h),"ELRSTXEND status=%u blocks=%" PRIu32 " slots=%" PRIu32 " slots_missed=%" PRIu32 " late_cycles=%u copy_cycles=%u copy_budget=%u hops=%u hop_late_us=%u hop_took_us=%u nudges=%u\n",
        etx.status,etx.blocks,filled,lora_stream_missed(),etx.late,etx.copy_max,FEED_HALF*6u-2*FEED_GUARD,etx.hops,etx.hop_late,etx.hop_took,etx.nudges);reply(h);
    return ended;
}
