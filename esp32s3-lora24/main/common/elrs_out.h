/* SPDX-License-Identifier: GPL-3.0-or-later
 * ExpressLRS 3.x stick packets (8 bytes) to receiver output for a flight
 * controller: CRSF or SBUS frames. No hardware access.
 *
 * Failsafe is silence. A frame goes out only because a good packet has just come
 * in, never from a timer. When packets stop, so do frames, and the flight
 * controller must act on that. After a gap of ELRS_FAILSAFE_US output resumes
 * only when ELRS_RESUME packets have arrived and every switch is known again. */
#pragma once
#ifndef ELRS_HOT /* IRAM_ATTR where this has to be quick */
#define ELRS_HOT
#endif
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#define ELRS_FAILSAFE_US 250000
#define ELRS_RESUME 10u
#define CRSF_LOW 191u
#define CRSF_MIDDLE 992u
#define CRSF_HIGH 1792u
typedef struct {
    uint16_t channel[16];              /* 172..1811, the scale of both CRSF and SBUS */
    unsigned run;                      /* good packets since the last failsafe */
    unsigned heard;                    /* switches received since then, one bit each */
    int64_t last;
    uint32_t slots[4],newest;          /* which of the last 128 packet slots were received */
    uint32_t frames,failsafes;
    bool live;
} elrs_rc_t;
static void elrs_rc_start(elrs_rc_t *r){
    memset(r,0,sizeof(*r));
    for(unsigned k=0;k<16;k++)r->channel[k]=CRSF_MIDDLE;
    r->channel[2]=172;r->channel[4]=CRSF_LOW; /* throttle down, disarmed */
}
/* Any good packet counts for link quality. */
ELRS_HOT static void elrs_rc_slot(elrs_rc_t *r,uint32_t count){
    if((int32_t)(count-r->newest)>128 || (int32_t)(count-r->newest)<-128){memset(r->slots,0,sizeof(r->slots));r->newest=count;}
    while((int32_t)(count-r->newest)>0){r->newest++;r->slots[r->newest/32%4]&=~(1u<<r->newest%32);}
    r->slots[count/32%4]|=1u<<count%32;
}
/* Share of the last 100 slots received, 0..100, leaving out the radio's silent
 * ones: every `silent`-th, 1 for none. */
static unsigned elrs_rc_quality(const elrs_rc_t *r,uint32_t now,unsigned silent){
    unsigned got=0,of=0;
    for(uint32_t k=now-100;k!=now;k++){
        if(silent>1 && k%silent==0)continue;
        of++;
        if((int32_t)(r->newest-k)>=0 && (int32_t)(r->newest-k)<128)got+=r->slots[k/32%4]>>k%32&1u;
    }
    return got*100u/of;
}
static unsigned elrs_silent(unsigned ratio){return ratio?256u>>ratio:1u;} /* 1 is 1:128 ... 7 is 1:2 */
/* True when failsafe has just begun. */
ELRS_HOT static bool elrs_rc_check(elrs_rc_t *r,int64_t now){
    if(!r->run || now-r->last<ELRS_FAILSAFE_US)return false;
    bool was=r->live;
    r->run=r->heard=0;r->live=false;r->failsafes+=was;return was;
}
/* A good stick packet. True if a frame should be sent now. */
ELRS_HOT static bool elrs_rc_packet(elrs_rc_t *r,const uint8_t *p,uint32_t count,bool wide,unsigned ratio,int64_t now){
    (void)elrs_rc_check(r,now);
    uint64_t sticks=0;for(unsigned k=0;k<5;k++)sticks|=(uint64_t)p[1+k]<<8*k;
    for(unsigned k=0;k<4;k++)r->channel[k]=172u+((sticks>>10*k&1023u)*1639u*2u/1023u+1u)/2u;
    r->channel[4]=p[6]&128u?CRSF_HIGH:CRSF_LOW;
    unsigned value=p[6]&127u;
    if(wide){
        /* The counter says which switch this is. Frequent telemetry takes one bit. */
        unsigned which=((count&7u)+(count>>3&1u))&7u,most=ratio>=6?63u:127u;
        if(which<7){r->channel[5+which]=(value&most)*(CRSF_HIGH-CRSF_LOW)/most+CRSF_LOW;r->heard|=1u<<which;}
    }else{
        unsigned which=value>>3&7u,step=value&7u;
        if(which>=6){r->channel[11]=(value&15u)*(CRSF_HIGH-CRSF_LOW)/15u+CRSF_LOW;r->heard|=64u;}
        else{r->channel[5+which]=step==0?CRSF_LOW:step==5?CRSF_HIGH:step>5?CRSF_MIDDLE:step*240u+391u;r->heard|=1u<<which;}
    }
    r->last=now;if(r->run<1000)r->run++;
    if(r->run>=ELRS_RESUME && r->heard==127u)r->live=true;
    r->frames+=r->live;return r->live;
}
static void elrs_pack(const uint16_t *channel,uint8_t *out){
    memset(out,0,22);
    for(unsigned k=0;k<176;k++)out[k/8]|=(channel[k/11]>>k%11&1u)<<k%8;
}
static uint8_t crsf_crc(const uint8_t *p,unsigned n){
    unsigned c=0;
    while(n--){c^=*p++;for(unsigned k=0;k<8;k++)c=c&128u?(c<<1^0xd5u)&255u:c<<1;}
    return c;
}
#define CRSF_CHANNELS_SIZE 26u
static void crsf_channels(const uint16_t *channel,uint8_t *out){
    out[0]=0xc8;out[1]=24;out[2]=0x16;elrs_pack(channel,out+3);out[25]=crsf_crc(out+2,23);
}
/* We know link quality and a rough SNR. Signal strength is not measured: 0. */
#define CRSF_LINK_SIZE 14u
static void crsf_link(unsigned quality,int snr,uint8_t *out){
    memset(out,0,CRSF_LINK_SIZE);
    out[0]=0xc8;out[1]=12;out[2]=0x14;out[5]=quality;out[6]=(uint8_t)(int8_t)snr;out[8]=5; /* 5: ELRS's number for 150 Hz */
    out[13]=crsf_crc(out+2,11);
}
#define SBUS_SIZE 25u
static void sbus_channels(const uint16_t *channel,uint8_t *out){out[0]=0x0f;elrs_pack(channel,out+1);out[23]=out[24]=0;}
