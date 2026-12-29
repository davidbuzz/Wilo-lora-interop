/* SPDX-License-Identifier: GPL-3.0-or-later
 * ExpressLRS 3.x packets at 150 Hz, the sender's side of elrs_codec.h and elrs_link.h.
 * No hardware access. Include those two first. */
#pragma once
#define ELRS_SEND_PERIOD_US 6666u
#define ELRS_SEND_RATE 7u              /* number of 150 Hz in the SYNC packet */
/* 8 bytes to 21 symbols; the reverse of elrs_decode(). */
static void elrs_encode(const uint8_t *in,unsigned bytes,uint8_t *symbols){
    static const uint8_t code[16]={0x00,0x8b,0x4e,0xc5,0x2d,0xa6,0x63,0xe8,0x17,0x9c,0x59,0xd2,0x3a,0xb1,0x74,0xff};
    static const uint8_t white[13]={0xff,0xfe,0xfc,0xf8,0xf0,0xe1,0xc2,0x85,0x0b,0x17,0x2f,0x5e,0xbc};
    unsigned at=0;
    for(unsigned k=0;k<elrs_symbols(bytes);k++){
        unsigned n=k<8?5u:7u,gray=0,v=0;
        for(unsigned j=0;j<n && at<16*bytes;j++,at++){
            const unsigned c=at%(2*bytes),byte=in[c/2]^white[c/2],word=code[c&1u?byte>>4:byte&15u];
            gray|=(word>>(7u-at/(2*bytes))&1u)<<j;
        }
        for(;gray;gray>>=1)v^=gray;
        symbols[k]=((k<8?v<<2:v)+1u)&127u;
    }
}
typedef struct {
    uint8_t uid[4];                    /* binding-ID bytes 2 to 5 */
    unsigned ratio;                    /* telemetry, 0 none, 4 = 1:16 as in SYNC. Those slots stay empty */
    uint16_t stick[4];                 /* 0..1023 */
    bool armed;
    uint8_t order[ELRS_PLACES];
} elrs_send_t;
static void elrs_send_start(elrs_send_t *s,const uint8_t uid[4],unsigned ratio){
    memset(s,0,sizeof(*s));memcpy(s->uid,uid,4);s->ratio=ratio;elrs_order(uid,s->order);
    s->stick[0]=s->stick[1]=s->stick[3]=512; /* throttle, the third, is down */
}
static inline unsigned elrs_send_place(uint32_t count){return count/ELRS_PER_HOP%ELRS_PLACES;}
/* Channel of packet `count`. */
static inline unsigned elrs_send_channel(const elrs_send_t *s,uint32_t count){return s->order[elrs_send_place(count)];}
/* False if this slot is the receiver's. */
static bool elrs_send_packet(const elrs_send_t *s,uint32_t count,uint8_t p[8]){
    const unsigned place=elrs_send_place(count),nonce=count&255u;
    if(s->ratio && nonce%(256u>>s->ratio)==0)return false;
    memset(p,0,8);
    const uint16_t seed=((uint16_t)(s->uid[2]<<8|s->uid[3])^ELRS_VERSION)&0x3fffu;
    unsigned head;
    if(place%ELRS_CHANNELS==0 && count%ELRS_PER_HOP==1){
        p[0]=head=2;p[1]=place;p[2]=nonce;p[3]=s->ratio<<1|ELRS_SEND_RATE<<4;memcpy(p+4,s->uid+1,3); /* "Wide" switches */
    }else{
        uint64_t sticks=0;for(unsigned k=0;k<4;k++)sticks|=(uint64_t)(s->stick[k]&1023u)<<10*k;
        for(unsigned k=0;k<5;k++)p[1+k]=sticks>>8*k;
        p[6]=s->armed?128u:0;           /* every switch low */
        head=(count%ELRS_PER_HOP+1u)<<2;
    }
    const uint16_t crc=elrs_crc(p,7,head,seed,14,0x2e57);
    p[0]|=crc>>8<<2;p[7]=crc;return true;
}
/* The receiver's answer, for the empty slot. Type, checksum and place of the link quality are meant to be
 * those of ExpressLRS's link statistics; this has not been compared with a real receiver's.
 * data: signal, signal 2, link quality, SNR, and here a running number. */
static void elrs_reply_packet(const uint8_t uid[4],const uint8_t data[5],uint8_t p[8]){
    const uint16_t seed=((uint16_t)(uid[2]<<8|uid[3])^ELRS_VERSION)&0x3fffu;
    p[0]=3;p[1]=1;memcpy(p+2,data,5);
    const uint16_t crc=elrs_crc(p,7,3,seed,14,0x2e57);
    p[0]|=crc>>8<<2;p[7]=crc;
}
