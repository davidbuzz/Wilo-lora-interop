/* SPDX-License-Identifier: GPL-3.0-or-later
 * Host test of elrs_link.h against a simulated radio. "fold" is how the S3 hears:
 * a packet gets through if its channel is a multiple of 4 MHz from ours. */
#include <stdio.h>
#include <stdlib.h>
#include "elrs_link.h"
static uint8_t uid[4],model; /* model: what Model Match XORs into the last ID byte, 0 = off */
static void make(uint8_t *p,unsigned bytes,bool sync,uint32_t count,unsigned place){
    memset(p,0,13);p[0]=sync?2:0;
    if(sync){p[1]=place;p[2]=count;p[3]=0x78;memcpy(p+4,uid+1,3);p[6]^=model;}
    uint16_t seed=(uint16_t)(uid[2]<<8|uid[3])^3;
    if(bytes==13){uint16_t c=elrs_crc(p,11,p[0],seed,16,0x3d65);p[11]=c;p[12]=c>>8;}
    else{unsigned head=sync?2:(count%4+1)<<2;uint16_t c=elrs_crc(p,7,head,seed&0x3fff,14,0x2e57);p[0]|=(c>>8)<<2;p[7]=c;}
}
int main(void){
    unsigned failed=0;srand(4);
    for(unsigned match=0;match<2;match++)for(unsigned bytes=8;bytes<=13;bytes+=5)for(unsigned loss=0;loss<=50;loss+=25){
        unsigned locked=0,right=0;double worst=1,lock_s=0;
        for(unsigned trial=0;trial<40;trial++){
            for(unsigned k=0;k<4;k++)uid[k]=rand();
            model=match?~(rand()%63)&63:0;
            uint8_t order[240],p[13];elrs_order(uid,order);
            elrs_link_t l;elrs_link_start(&l,bytes);
            double ppm=(rand()%41-20)*1e-6,period=l.period*(1+ppm),t0=rand()%100000;
            uint32_t start=rand();unsigned sent=0,got=0;double at_lock=0;
            for(unsigned n=0;n<(bytes==8?6000u:4000u)*(match?2u:1u); /* two SYNC packets have to agree */n++){
                uint32_t count=start+n;unsigned place=(count/4)%240;
                double end=t0+n*period;
                int64_t change,now=(int64_t)(end-5000);              /* early in the packet */
                bool off=n>4500 && n<4650;                            /* one second of silence */
                elrs_link_check(&l,now);
                unsigned mine=elrs_link_channel(&l,now,40,&change);
                if(change<=now)failed++;
                bool tracking=l.state==ELRS_TRACK;
                if(tracking && !at_lock)at_lock=end/1e6;
                if(tracking && !off){sent++;}
                if(off || (mine+80-order[place])%4 || rand()%100<(int)loss)continue;
                if(tracking && mine==order[place])got++;
                make(p,bytes,place%80==0 && count%4==1,count,place);
                /* the counter's low byte must match the hop place's phase */
                elrs_link_packet(&l,p,(int64_t)end+rand()%17-8);
                for(unsigned k=0;k<5;k++)elrs_learn_step(&l); /* the S3 does one a millisecond */
            }
            if(at_lock){locked++;lock_s+=at_lock;right+=!((l.uid[0]^uid[0])&127) && !memcmp(l.uid+1,uid+1,3) && l.matched==!match;double share=got/(double)sent;if(share<worst)worst=share;}
        }
        bool ok=locked==40 && right==40 && worst>(100-loss)/100.0-0.06;
        failed+=!ok;
        printf("Model Match %s, %2u bytes, %2u%% lost: locked %u of 40, right order %u, after %.1f s, worst share on channel %.0f%%%s\n",match?"on":"off",bytes,loss,locked,right,locked?lock_s/locked:0,worst*100,ok?"":"  FAIL");
    }
    puts(failed?"FAILED":"PASSED");return failed!=0;
}
