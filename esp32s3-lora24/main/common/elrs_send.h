/* SPDX-License-Identifier: GPL-3.0-or-later
 * ExpressLRS 3.x packets, the sender's side of elrs_codec.h and elrs_link.h.
 * No hardware access. Include those two first. */
#pragma once
#define ELRS_SEND_PERIOD_US 6666u
/* ExpressLRS inverts I/Q if the last byte of the binding ID is odd (InvertIQ in its tx_main.cpp). What this
 * project calls inverted is the LR1121's standard: a TX16S MK3 with an even ID is received only as "inverted",
 * by the S3 (test 2) and by the Pico 2 W (test 8). So the setting for our radios is the opposite. */
#define ELRS_INVERT(uid) (!((uid)[3]&1u))
/* The reverse of elrs_decode_sf(). At SF6 and SF5 four bits are left over in the last symbol. A real radio (LR1121)
 * puts bits 1 to 4 of the packet there: read from raw recordings at 250 and 500 Hz. */
static void elrs_encode_sf(unsigned sf,unsigned count,const uint8_t *in,unsigned bytes,uint8_t *symbols){
    static const uint8_t code[16]={0x00,0x8b,0x4e,0xc5,0x2d,0xa6,0x63,0xe8,0x17,0x9c,0x59,0xd2,0x3a,0xb1,0x74,0xff};
    static const uint8_t white[13]={0xff,0xfe,0xfc,0xf8,0xf0,0xe1,0xc2,0x85,0x0b,0x17,0x2f,0x5e,0xbc};
    unsigned at=0;const unsigned all=2*bytes*elrs_code_bits(sf);
    for(unsigned k=0;k<count;k++){
        const bool few=k<8 && sf>6;unsigned n=few?sf-2u:sf,gray=0,v=0;
        for(unsigned j=0;j<n && (at<all || sf<7);j++,at++){
            const unsigned from=at<all?at:at-all+1u,c=from%(2*bytes),byte=in[c/2]^white[c/2],word=code[c&1u?byte>>4:byte&15u];
            gray|=(word>>(7u-from/(2*bytes))&1u)<<j;
        }
        for(;gray;gray>>=1)v^=gray;
        symbols[k]=((few?v<<2:v)+1u)&((1u<<sf)-1u);
    }
}
/* 8 bytes to 21 symbols, 150 Hz */
static void elrs_encode(const uint8_t *in,unsigned bytes,uint8_t *symbols){elrs_encode_sf(7,elrs_symbols(bytes),in,bytes,symbols);}
typedef struct {
    uint8_t uid[4];                    /* binding-ID bytes 2 to 5 */
    unsigned ratio;                    /* telemetry, 0 none, 4 = 1:16 as in SYNC. Those slots stay empty */
    uint16_t stick[4];                 /* 0..1023 */
    bool armed;
    uint8_t rate;                      /* the packet rate's number in SYNC; 7, 150 Hz, at first */
    uint8_t order[ELRS_PLACES];
} elrs_send_t;
static void elrs_send_start(elrs_send_t *s,const uint8_t uid[4],unsigned ratio){
    memset(s,0,sizeof(*s));memcpy(s->uid,uid,4);s->ratio=ratio;s->rate=elrs_rates[0].index;elrs_order(uid,s->order);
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
        p[0]=head=2;p[1]=place;p[2]=nonce;p[3]=s->ratio<<1|s->rate<<4;memcpy(p+4,s->uid+1,3); /* "Wide" switches */
    }else{
        uint64_t sticks=0;for(unsigned k=0;k<4;k++)sticks|=(uint64_t)(s->stick[k]&1023u)<<10*k;
        for(unsigned k=0;k<5;k++)p[1+k]=sticks>>8*k;
        p[6]=s->armed?128u:0;           /* every switch low */
        if(((count&7u)+(count>>3&1u))%8u==7u)p[6]|=1u;  /* power: 1 is 10 mW, the lowest an ExpressLRS radio reports */
        head=(count%ELRS_PER_HOP+1u)<<2;
    }
    const uint16_t crc=elrs_crc(p,7,head,seed,14,0x2e57);
    p[0]|=crc>>8<<2;p[7]=crc;return true;
}
/* The receiver's answer, for the empty slot: link statistics, OTA_LinkStats_s in ExpressLRS's OTA.h. A receiver with
 * no telemetry data to send answers with this every time. tests/elrs_official_test.py compares it with ExpressLRS. */
typedef struct {
    uint8_t rssi;                      /* -dBm, 0 to 127 */
    uint8_t quality;                   /* 0 to 100 % */
    int8_t snr;                        /* quarters of a dB */
    bool match;                        /* the last SYNC was for this model */
    bool confirm;                      /* flips with every piece of data from the radio, elrs_msp_t */
} elrs_stats_t;
static void elrs_reply_packet(const uint8_t uid[4],const elrs_stats_t *s,uint8_t p[8]){
    const uint16_t seed=((uint16_t)(uid[2]<<8|uid[3])^ELRS_VERSION)&0x3fffu;
    p[0]=3;p[1]=1;p[2]=p[3]=s->rssi&127u;p[3]|=s->match?128u:0u;p[4]=(s->quality&127u)|(s->confirm?128u:0u);p[5]=(uint8_t)s->snr;p[6]=0;
    const uint16_t crc=elrs_crc(p,7,3,seed,14,0x2e57);
    p[0]|=crc>>8<<2;p[7]=crc;
}
/* The transmitter's side: an answer from its symbols. 0: none of ours, 1: good, 2: good, but its check bits were damaged.
 * At 500 Hz the end of an answer is often damaged. It holds only check bits, and the 6-bit words of 4/6 coding tell of a wrong
 * bit but not which. So then the data as they are, and the packet's own checksum decides. */
static unsigned elrs_reply_read(const elrs_rate_t *rate,const uint8_t uid[4],const uint8_t *symbols,uint8_t p[8]){
    const uint16_t seed=(uint16_t)(uid[2]<<8|uid[3])^ELRS_VERSION;
    if(elrs_decode_sf(rate->sf,rate->symbols,symbols,8,p)<=3 && (p[0]&3u)==3 && elrs_checksum(p,8,seed,0))return 1;
    if(rate->sf!=5)return 0;
    elrs_decode_plain(rate->sf,rate->symbols,symbols,8,p);
    return (p[0]&3u)==3 && elrs_checksum(p,8,seed,0)?2:0;
}
/* Data from the radio, packet type 1: tells it that each piece has arrived, as StubbornReceiver::ReceiveData does.
 * Kept is the start of the data, as the radio tells the receiver its model number this way (Model Match). */
#define ELRS_MSP_RESYNC 14u            /* ELRS_MSP_MAX_PACKAGES */
typedef struct {uint8_t expected;bool confirm;uint8_t at,data[15];} elrs_msp_t;
static void elrs_msp_start(elrs_msp_t *m){memset(m,0,sizeof(*m));m->expected=1;}
/* True: all of it has arrived */
static bool elrs_msp_packet(elrs_msp_t *m,const uint8_t p[8]){
    const unsigned index=p[1]&127u;
    if(index==ELRS_MSP_RESYNC){m->expected=1;m->at=0;m->confirm=!m->confirm;return false;}
    if(index==0 && m->expected>1)m->expected=1;            /* the last piece */
    else if(index==m->expected)m->expected++;
    else if(index==1 && m->expected>1){m->expected=2;m->at=0;}            /* the radio began again */
    else return false;
    if(index==1)m->at=0;
    if(m->at<sizeof(m->data)){memcpy(m->data+m->at,p+2,5);m->at+=5;}
    m->confirm=!m->confirm;return index==0;
}
/* The model number in complete data (0xff: Model Match off), or -1. A CRSF frame that holds MSP_SET_RX_CONFIG,
 * MSP_ELRS_MODEL_ID and the number, as in MspReceiveComplete() of ExpressLRS. */
static int elrs_msp_model(const elrs_msp_t *m){
    return m->at>=10 && m->data[2]==0x7c && m->data[7]==45 && m->data[8]==10?m->data[9]:-1;
}
