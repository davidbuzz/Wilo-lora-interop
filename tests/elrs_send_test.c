/* SPDX-License-Identifier: GPL-3.0-or-later
 * The hopping ExpressLRS sender on the PC. Its 40 MS/s stream goes through this project's receiver,
 * hop follower and stick decoder. usage: elrs_send_test [slots]; `symbols HEX`: only the encoder. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "elrs_codec.h"
#include "elrs_link.h"
#include "elrs_out.h"
#include "elrs_send.h"
#include "lora_rx.h"
#include "lora_wave.h"
static const elrs_rate_t *rate=elrs_rates;
#define PERIOD (rate->period*40u)
#define RETUNE_US (rate->air+100u)      /* 100 us after the end of a hop's last packet */
static elrs_send_t sender;static elrs_link_t link;static elrs_rc_t rc;
static uint64_t samples;static uint32_t first;
static unsigned sent,heard,right,off_channel,bad_bits,sync_seen;
static uint16_t stick_of(uint32_t count,unsigned k){return k==0?count*3u&1023u:k==1?1023u-(count&1023u):k==2?0:512;}
static bool packet_of(uint32_t count,uint8_t *p){for(unsigned k=0;k<4;k++)sender.stick[k]=stick_of(count,k);return elrs_send_packet(&sender,count,p);}
static void got(const uint8_t *symbols,const lora7_header_t *h,const lora_rx_info_t *info){
    (void)info;uint8_t p[13],want[8];
    unsigned wrong=elrs_decode_sf(rate->sf,rate->symbols,symbols,8,p);if(h->length!=rate->symbols || wrong>3)return;
    bad_bits+=wrong;
    int64_t at=samples/40;uint32_t count=first+(uint32_t)((at-rate->air/2)/rate->period);   /* called a little after the packet */
    int64_t next;unsigned mine=elrs_link_channel(&link,at-rate->air/2,40,&next);
    if(mine!=elrs_send_channel(&sender,count)){off_channel++;return;}  /* tuned elsewhere: not heard */
    heard++;
    if(!elrs_link_packet(&link,p,at))return;
    if(!packet_of(count,want)||memcmp(p,want,8))return;
    if((p[0]&3)==2)sync_seen++;
    else{
        elrs_rc_packet(&rc,p,link.count,link.wide,link.ratio,at);
        for(unsigned k=0;k<4;k++)if(rc.channel[k]!=172u+(stick_of(count,k)*1639u*2u/1023u+1u)/2u)return;
        if(rc.channel[4]!=CRSF_LOW)return;
    }
    right++;
}
int main(int argc,char **argv){
    if(argc==3){
        uint8_t p[8],s[21];for(unsigned k=0;k<8;k++){unsigned v;sscanf(argv[2]+2*k,"%2x",&v);p[k]=v;}
        elrs_encode(p,8,s);for(unsigned k=0;k<21;k++)printf("%u ",s[k]);
        puts("");return 0;
    }
    const unsigned slots=argc>1?atoi(argv[1]):1500;unsigned failed=0;
    static uint32_t half[8160] __attribute__((aligned(16)));
    void *memory=aligned_alloc(16,65536);
    /* the end of a packet damaged at 500 Hz: the data can still be read */
    for(unsigned k=0;k<1000;k++){
        uint8_t p[8],q[8],s[24];for(unsigned j=0;j<8;j++)p[j]=rand()>>7;
        elrs_encode_sf(5,20,p,8,s);for(unsigned j=13;j<20;j++)s[j]=rand()&31;
        elrs_decode_plain(5,20,s,8,q);if(memcmp(p,q,8)){failed++;puts("elrs_decode_plain is wrong");break;}
    }
    for(unsigned which=0;which<2*ELRS_RATES;which++){
        const unsigned invert=which&1u;rate=&elrs_rates[which/2];lora_wave_spread(rate->sf,rate->preamble,rate->extra);
        const uint8_t uid[4]={0x31,0x8c,0x5a,0x70|invert};
        lora_trig_init();lora_phy_bandwidth(812);lora_phy.sync=0x12;lora_phy.invert=invert;
        elrs_send_start(&sender,uid,4);sender.rate=rate->index;first=320u*4u-40u;   /* soon on the sync channel */
        elrs_link_start(&link,8);link.period=rate->period;elrs_link_bind(&link,uid);elrs_rc_start(&rc);
        samples=0;sent=heard=right=off_channel=bad_bits=sync_seen=0;
        if(!lora_stream_start(memory,2400000,PERIOD))return 2;
        lora_rx_start(got);lora_rx_fixed(rate->symbols,0);lora_rx_spread(rate->sf,rate->extra);
        uint32_t filled=0,loud=0,longest=0,least_track=0;float phase=0,re=0,im=0;const float step=2*3.14159265f*(2.4e6f-.5e6f)/40e6f;
        float c[400],q[400];for(unsigned k=0;k<400;k++){c[k]=cosf(step*k);q[k]=-sinf(step*k);} /* 1.9 MHz repeats after 400 */
        (void)phase;modem_iq_t out[32];unsigned n=0,held=0,turn=0;
        while(samples<(uint64_t)slots*PERIOD){
            uint32_t slot=samples/PERIOD;
            for(;filled<slot+6;filled++){
                uint8_t p[8],s[24];bool on=packet_of(first+filled,p);
                if(filled<slots)sent+=on;
                if(on)elrs_encode_sf(rate->sf,rate->symbols,p,8,s);
                if(!lora_stream_put(filled,s,on?rate->symbols:0)){puts("a frame does not fit");return 1;}
            }
            lora_stream_render(half,slot,samples%PERIOD,8160);
            for(unsigned k=0;k<8160;k++){
                int32_t i=(int32_t)(half[k]<<22)>>22,v=(int32_t)(half[k]<<12)>>22;
                uint32_t at=samples%PERIOD;samples++;
                if((i||v) && at>longest)longest=at;
                if((i||v) && at>=(RETUNE_US)*40u)loud++;
                re+=i*c[turn]-v*q[turn];im+=i*q[turn]+v*c[turn];if(++turn==400)turn=0;
                if(++held==10){held=0;out[n++]=(modem_iq_t){(int16_t)(re*4),(int16_t)(im*4)};re=im=0;
                    if(n==32){lora_rx_block(out,32);n=0;elrs_link_check(&link,samples/40);
                        if(link.state==ELRS_TRACK && !least_track)least_track=samples/PERIOD;}}
            }
        }
        /* everything after the first SYNC packet has to arrive */
        unsigned silent=0;for(uint32_t k=0;k<least_track;k++){uint8_t p[8];silent+=packet_of(first+k,p);}
        bool ok=link.state==ELRS_TRACK && right+silent+1>=sent && right>slots/2 && !loud && !lora_stream_missed() && rc.live;
        failed+=!ok;
        printf("%u Hz, %s: sent %u, %u before the first SYNC was heard, then heard %u, right %u (%u SYNC), wrong bits %u; on the wrong channel %u; "
               "packet ends %.1f us into its slot; samples on air while retuning %u; late slots %u; sticks %s%s\n",rate->hz,invert?"inverted":"normal",
               sent,silent,heard,right,sync_seen,bad_bits,off_channel,longest/40.,loud,lora_stream_missed(),rc.live?"live":"not live",ok?"":"  FAIL");
    }
    puts(failed?"FAILED":"PASSED");return failed!=0;
}
