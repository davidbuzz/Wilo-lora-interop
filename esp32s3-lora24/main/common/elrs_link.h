/* SPDX-License-Identifier: GPL-3.0-or-later
 * Follow an ExpressLRS 3.x transmitter's hops on 2.4 GHz. No hardware access:
 * times are microseconds on the receiver's own sample clock.
 *
 * SEARCH  sit on the sync channel until a SYNC packet passes its checksum. It
 *         gives binding-ID bytes 3 to 5, the packet counter and the hop place.
 * LEARN   byte 2 is not sent. Stay put and note at which hop places packets get
 *         through. They come from few channels, so the right byte 2 is the one
 *         whose hop order puts them on the fewest channels.
 * TRACK   hop along. Every packet corrects the clock.
 *
 * A bound link knows its radio: it ignores every other and skips LEARN. */
#pragma once
#ifndef ELRS_HOT /* IRAM_ATTR where this has to be quick */
#define ELRS_HOT
#endif
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#define ELRS_CHANNELS 80u
#define ELRS_PLACES 240u
#define ELRS_SYNC_CHANNEL 41u
#define ELRS_PER_HOP 4u
#define ELRS_LOST_US 2000000
#define ELRS_BOUND_LOST_US 5000000 /* the clocks drift apart 0.2 ms at most in this time */
#define ELRS_VERSION 3u
enum {ELRS_SEARCH,ELRS_LEARN,ELRS_TRACK};
typedef struct {
    unsigned state,bytes,period;       /* us between packets */
    uint8_t uid[4];                    /* binding-ID bytes 2 to 5; the top bit of byte 2 has no effect */
    bool known;                        /* order[] is right for uid */
    bool bound;
    bool matched;                      /* the last SYNC was not for another model number (Model Match) */
    uint8_t mask;                      /* what Model Match changed in the last SYNC's ID: the inverse of the number, 6 bits */
    uint8_t maybe[4];                  /* ID bytes 3 to 5 worked out from one SYNC, and 1 */
    bool wide;unsigned ratio;          /* from SYNC: switch mode, telemetry ratio */
    uint16_t seed;
    uint32_t count;                    /* packet counter at `end`; low byte is the ELRS nonce */
    unsigned base;                     /* hop place = base + count/4 */
    int64_t end,good;                  /* end of packet `count`; last good packet */
    uint8_t order[ELRS_PLACES];
    uint16_t heard[ELRS_PLACES];unsigned heard_total,heard_next;
    uint16_t sample[ELRS_PLACES];bool learning;unsigned try,winner;
    uint32_t track_from,track_got;     /* since TRACK began */
    uint32_t best,second;              /* scores of the last learning attempt */
} elrs_link_t;
static void elrs_order(const uint8_t uid[4],uint8_t *order){
    uint32_t seed=(uint32_t)uid[0]<<24|(uint32_t)uid[1]<<16|(uint32_t)uid[2]<<8|(uid[3]^ELRS_VERSION);
    for(unsigned k=0;k<ELRS_PLACES;k++){unsigned c=k%ELRS_CHANNELS;order[k]=c==0?ELRS_SYNC_CHANNEL:c==ELRS_SYNC_CHANNEL?0:c;}
    for(unsigned k=0;k<ELRS_PLACES;k++)if(k%ELRS_CHANNELS){
        seed=(seed*214013u+2531011u)&0x7fffffffu;
        unsigned other=k/ELRS_CHANNELS*ELRS_CHANNELS+(seed>>16)%(ELRS_CHANNELS-1u)+1u;
        uint8_t held=order[k];order[k]=order[other];order[other]=held;
    }
}
ELRS_HOT static uint16_t elrs_crc(const uint8_t *p,unsigned n,unsigned head,uint32_t crc,unsigned bits,unsigned poly){
    for(unsigned k=0;k<n;k++){
        crc^=(uint32_t)(k?p[k]:head)<<(bits-8);
        for(unsigned b=0;b<8;b++)crc=crc<<1^(crc>>(bits-1)&1u?poly:0u);
        crc&=(1u<<bits)-1u;
    }
    return crc;
}
/* With "Wide" switches, stick packets count 1..4 in the checksum: `slot`. */
ELRS_HOT static bool elrs_checksum(const uint8_t *p,unsigned bytes,uint16_t seed,unsigned slot){
    if(bytes==13)return elrs_crc(p,11,p[0],seed,16,0x3d65)==(p[11]|p[12]<<8);
    unsigned sent=(unsigned)(p[0]>>2)<<8|p[7],type=p[0]&3u;
    return elrs_crc(p,7,type|(type?0u:slot<<2),seed&0x3fffu,14,0x2e57)==sent;
}
ELRS_HOT static inline unsigned elrs_place(const elrs_link_t *l,uint32_t count){return (l->base+count/ELRS_PER_HOP)%ELRS_PLACES;}
static void elrs_link_start(elrs_link_t *l,unsigned bytes){
    memset(l,0,sizeof(*l));l->bytes=bytes;l->period=bytes==13?10000:6666;
}
ELRS_HOT static void elrs_link_state(elrs_link_t *l,unsigned state){
    l->state=state;
    if(state==ELRS_LEARN){memset(l->heard,0,sizeof(l->heard));l->heard_total=0;l->heard_next=128;l->learning=false;l->try=0;}
    if(state==ELRS_TRACK){l->track_from=l->count;l->track_got=0;}
}
static void elrs_link_bind(elrs_link_t *l,const uint8_t uid[4]){
    memcpy(l->uid,uid,4);elrs_order(l->uid,l->order);l->known=l->bound=true;
    l->seed=(uint16_t)(uid[2]<<8|uid[3])^ELRS_VERSION;
}
/* Try one of the 128 values of byte 2, about 0.1 ms. All at once would hold up
 * the decoder for too long. True when the hop order has just been found. */
static bool elrs_learn_step(elrs_link_t *l){
    static uint8_t order[ELRS_PLACES];
    if(l->state!=ELRS_LEARN || !l->learning)return false;
    if(l->try==0){l->best=l->second=0;memcpy(l->sample,l->heard,sizeof(l->sample));}
    uint8_t uid[4];memcpy(uid,l->uid,4);uid[0]=l->try;elrs_order(uid,order);
    uint32_t channel[ELRS_CHANNELS]={0},score=0;
    for(unsigned j=0;j<ELRS_PLACES;j++)channel[order[j]]+=l->sample[j];
    for(unsigned j=0;j<ELRS_CHANNELS;j++)score+=channel[j]*channel[j];
    if(score>l->best){l->second=l->best;l->best=score;l->winner=l->try;}else if(score>l->second)l->second=score;
    if(++l->try<128)return false;
    l->try=0;l->learning=false;l->heard_next=l->heard_total+32;
    if(l->best*4u<l->second*5u)return false;
    l->uid[0]=l->winner;elrs_order(l->uid,l->order);l->known=true;
    elrs_link_state(l,ELRS_TRACK);return true;
}
/* The last ID byte, or -1 if this SYNC packet is damaged or another radio's. With Model Match on, the radio sends
 * its low 6 bits XORed with the model number (GenerateSyncPacketData in ExpressLRS's tx_main.cpp). The checksum
 * still starts from the true byte, so it tells which of the 64 is right. A chance fit is likelier with so many,
 * so two SYNC packets must agree. */
ELRS_HOT static int elrs_sync_last(elrs_link_t *l,const uint8_t *p){
#define ELRS_SYNC_FITS(last) elrs_checksum(p,l->bytes,(uint16_t)(p[5]<<8|(last))^ELRS_VERSION,0)
    if(p[4]==l->uid[1] && p[5]==l->uid[2] && (p[6]^l->uid[3])<64 && ELRS_SYNC_FITS(l->uid[3]))return l->uid[3];
    if(l->bound || l->state!=ELRS_SEARCH)return -1;
    if(ELRS_SYNC_FITS(p[6]))return p[6];
    for(unsigned x=1;x<64;x++)if(ELRS_SYNC_FITS(p[6]^x)){
        const uint8_t found[4]={p[4],p[5],p[6]^x,1};
        if(!memcmp(found,l->maybe,4))return found[2];
        memcpy(l->maybe,found,4);break;
    }
    return -1;
#undef ELRS_SYNC_FITS
}
/* A decoded packet that ended at `at`. True if its checksum and timing fit. */
ELRS_HOT static bool elrs_link_packet(elrs_link_t *l,const uint8_t *p,int64_t at){
    bool sync=(p[0]&3u)==2u,seat=false;
    if(sync){
        const int last=p[1]<ELRS_PLACES?elrs_sync_last(l,p):-1;
        if(last<0)return false;
        const uint8_t id[3]={p[4],p[5],(uint8_t)last};
        if(memcmp(id,l->uid+1,3))l->known=false;
        memcpy(l->uid+1,id,3);l->seed=(uint16_t)(id[1]<<8|id[2])^ELRS_VERSION;l->matched=p[6]==id[2];l->mask=p[6]^id[2];l->wide=!(p[3]&1u);l->ratio=p[3]>>1&7u;
        seat=l->state==ELRS_SEARCH;
    }else if(l->state==ELRS_SEARCH)return false;
    if(!seat){
        int64_t since=at-l->end;
        int32_t steps=(int32_t)((since+(since<0?-(int64_t)l->period/2:(int64_t)l->period/2))/(int32_t)l->period);
        int32_t error=(int32_t)(since-(int64_t)steps*(int32_t)l->period);
        uint32_t count=l->count+(uint32_t)steps;
        bool fits=error>-700 && error<700;
        if(sync && (!fits || (count&255u)!=p[2] || elrs_place(l,count)!=p[1]))seat=true; /* the radio restarted */
        else{
            if(!fits || (!sync && !elrs_checksum(p,l->bytes,l->seed,l->wide?count%ELRS_PER_HOP+1u:0u)))return false;
            l->count=count;l->end=at-error+error/4;
        }
    }
    if(seat){
        l->count=p[2]+256u;l->end=at;l->base=(p[1]+ELRS_PLACES-l->count/ELRS_PER_HOP%ELRS_PLACES)%ELRS_PLACES;
        elrs_link_state(l,l->known?ELRS_TRACK:ELRS_LEARN);
    }
    l->good=at;
    if(l->state==ELRS_TRACK)l->track_got++;
    if(l->state==ELRS_LEARN){
        l->heard[elrs_place(l,l->count)]++;
        if(++l->heard_total>=l->heard_next)l->learning=true; /* elrs_learn_step does it */
    }
    return true;
}
/* Which channel to be on at `now`, and when that next changes. `guard` is how
 * long after the end of a packet to retune. */
ELRS_HOT static unsigned elrs_link_channel(const elrs_link_t *l,int64_t now,unsigned guard,int64_t *change){
    if(l->state!=ELRS_TRACK){*change=now+10000;return ELRS_SYNC_CHANNEL;}
    int64_t since=now-(int64_t)guard-l->end;
    int32_t steps=since>=0?(int32_t)(since/l->period)+1:-(int32_t)((-since-1)/l->period);
    uint32_t slot=l->count+(uint32_t)steps,last=slot|(ELRS_PER_HOP-1u);
    *change=l->end+(int64_t)(int32_t)(last-l->count)*(int32_t)l->period+(int64_t)guard;
    return l->order[elrs_place(l,slot)];
}
/* Call now and then. True if the link has just been given up. */
ELRS_HOT static bool elrs_link_check(elrs_link_t *l,int64_t now){
    if(l->state==ELRS_SEARCH)return false;
    /* A wrong hop order gets almost nothing in its first second. */
    if(l->state==ELRS_TRACK){
        int64_t gone=(now-l->end)/(int32_t)l->period+(int32_t)(l->count-l->track_from);
        if(!l->bound && gone>1000000/(int32_t)l->period && gone<1200000/(int32_t)l->period && l->track_got*10<gone)l->known=false;
        else if(now-l->good<(l->bound?ELRS_BOUND_LOST_US:ELRS_LOST_US))return false;
    }else if(now-l->good<ELRS_LOST_US*2)return false;
    l->state=ELRS_SEARCH;return true;
}
