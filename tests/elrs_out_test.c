/* SPDX-License-Identifier: GPL-3.0-or-later
 * Bound link and flight controller output, on made-up packets. */
#include <stdio.h>
#include <stdlib.h>
#include "elrs_link.h"
#include "elrs_out.h"
#define CHECK(x) do{if(!(x)){printf("line %d: %s\n",__LINE__,#x);failed++;}}while(0)
static unsigned failed;
static const uint8_t uid[4]={9,0x1f,0xb8,0x20};
static void seal(uint8_t *p,const uint8_t *id,unsigned head){
    uint16_t seed=(uint16_t)(id[2]<<8|id[3])^3,c=elrs_crc(p,7,head,seed&0x3fff,14,0x2e57);p[0]=(p[0]&3)|(c>>8)<<2;p[7]=c;
}
static void sync(uint8_t *p,const uint8_t *id,uint32_t count){
    memset(p,0,8);p[0]=2;p[1]=count/4%240;p[2]=count;p[3]=0x78;memcpy(p+4,id+1,3);seal(p,id,2);
}
static const uint16_t aim[4]={1023,0,512,300};
static void rc(uint8_t *p,uint32_t count,bool arm){
    static const uint8_t value[8]={0,127,64,20,64,127,0,33};
    uint64_t s=0;for(unsigned k=0;k<4;k++)s|=(uint64_t)aim[k]<<10*k;
    p[0]=0;for(unsigned k=0;k<5;k++)p[1+k]=s>>8*k;
    p[6]=value[((count&7)+(count>>3&1))%8]|(arm?128:0);seal(p,uid,(count%4+1)<<2);
}
int main(void){
    uint8_t p[13]={0},f[26];elrs_link_t l;elrs_rc_t r;
    /* The widely published frame with all channels at the centre. */
    static const uint8_t centre[26]={0xc8,0x18,0x16,0xe0,3,0x1f,0xf8,0xc0,7,0x3e,0xf0,0x81,0xf,0x7c,0xe0,3,0x1f,0xf8,0xc0,7,0x3e,0xf0,0x81,0xf,0x7c,0xad};
    uint16_t mid[16];for(unsigned k=0;k<16;k++)mid[k]=992;
    crsf_channels(mid,f);CHECK(!memcmp(f,centre,26));
    /* Another radio is ignored; ours is followed at once. */
    elrs_link_start(&l,8);elrs_link_bind(&l,uid);elrs_rc_start(&r);
    uint8_t other[4]={9,0x1f,0xb8,0x21};
    sync(p,other,1000);CHECK(!elrs_link_packet(&l,p,5000));CHECK(l.state==ELRS_SEARCH);
    sync(p,uid,1001);CHECK(elrs_link_packet(&l,p,10000));CHECK(l.state==ELRS_TRACK && l.wide && l.ratio==4);
    CHECK(elrs_silent(l.ratio)==16);
    int64_t t=10000;uint32_t c=1001;unsigned before=0;
    for(unsigned n=0;n<200;n++){
        c++;t+=6666;if(c%16==0)continue;
        rc(p,c,n>100);CHECK(elrs_link_packet(&l,p,t));elrs_rc_slot(&r,l.count);
        if(!elrs_rc_packet(&r,p,l.count,l.wide,l.ratio,t))before++;
    }
    CHECK(before>=9 && before<20);CHECK(r.live);
    CHECK(r.channel[0]==1811 && r.channel[1]==172 && r.channel[2]>=992 && r.channel[2]<=993);
    CHECK(r.channel[4]==1792);CHECK(r.channel[5]==191 && r.channel[6]==1792 && r.channel[7]==997 && r.channel[11]==191);
    CHECK(elrs_rc_quality(&r,l.count+1,16)==100);
    /* A stick packet with the wrong counter, a broken one, and one off time. */
    rc(p,c+2,false);CHECK(!elrs_link_packet(&l,p,t+6666));
    rc(p,c+1,false);p[2]^=4;CHECK(!elrs_link_packet(&l,p,t+6666));
    rc(p,c+1,false);CHECK(!elrs_link_packet(&l,p,t+6666+1500));
    /* Loss: failsafe after 250 ms and no frames from the first packets after it. */
    CHECK(!elrs_rc_check(&r,t+249000));CHECK(elrs_rc_check(&r,t+251000));CHECK(!r.live && r.failsafes==1);
    CHECK(elrs_rc_quality(&r,l.count+101,16)==0);
    c+=300;t+=300*6666;before=0;bool resumed=false;
    for(unsigned n=0;n<40;n++){
        c++;t+=6666;if(c%16==0)continue;
        rc(p,c,true);CHECK(elrs_link_packet(&l,p,t));
        if(elrs_rc_packet(&r,p,l.count,l.wide,l.ratio,t))resumed=true;else if(!resumed)before++;
    }
    CHECK(resumed && before>=9);
    /* Random junk must never pass. */
    unsigned passed=0;srand(3);
    for(unsigned n=0;n<2000000;n++){for(unsigned k=0;k<8;k++)p[k]=rand();elrs_link_t x=l;passed+=elrs_link_packet(&x,p,t+6666+rand()%6666);}
    printf("random packets accepted: %u of 2000000\n",passed);CHECK(passed<60);
    sbus_channels(r.channel,f);unsigned got=0;for(unsigned b=0;b<11;b++)got|=(f[1+(44+b)/8]>>(44+b)%8&1u)<<b;
    CHECK(f[0]==0x0f && got==1792);
    crsf_link(97,-3,f);CHECK(f[1]==12 && f[5]==97 && f[6]==253);
    puts(failed?"FAILED":"PASSED");return failed!=0;
}
