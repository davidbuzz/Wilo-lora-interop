/* SPDX-License-Identifier: GPL-3.0-or-later
 * Feed the packets of a Test 2 log to elrs_link.h. The log's times are only good
 * to a few ms, so they are first moved to the nearest packet slot.
 *   elrs_link_replay < docs/test-2/s3-150hz-long.log */
#include <math.h>
#include <stdio.h>
#include "elrs_link.h"
int main(void){
    char line[400];elrs_link_t l;elrs_link_start(&l,8);
    double base=0,slot=0;unsigned packets=0,good=0,was=ELRS_SEARCH,direct=0,tracked=0;const double T=20.0/3000*1e6;
    while(fgets(line,sizeof(line),stdin)){
        unsigned ms,inv,q,wrong;int cfo;char hex[40];
        if(sscanf(line,"ELRSRX %u %u %d %u %u %39s",&ms,&inv,&cfo,&q,&wrong,hex)!=6 || wrong>3)continue;
        uint8_t p[13];for(unsigned k=0;k<8;k++){unsigned v;sscanf(hex+2*k,"%2x",&v);p[k]=v;}
        double t=ms*1e3;if(!packets)base=t;
        double s=round((t-base)/T);if(s<=slot && packets)s=slot+1;
        base+=0.02*(t-base-s*T);slot=s;              /* follow the clocks */
        packets++;int64_t at=(int64_t)(s*6666);
        elrs_link_check(&l,at);
        bool ok=elrs_link_packet(&l,p,at);good+=ok;
        for(unsigned k=0;k<5;k++)elrs_learn_step(&l);
        if(ok && l.state==ELRS_TRACK){tracked++;direct+=l.order[elrs_place(&l,l.count)]%4==1;}
        if(l.state!=was){printf("%.1f s: state %u, learning scores %u and %u\n",ms/1e3,l.state,(unsigned)l.best,(unsigned)l.second);was=l.state;}
    }
    printf("%u packets, %u accepted, %u of %u while tracking were on the channels Test 2 found\n",packets,good,direct,tracked);
    return 0;
}
