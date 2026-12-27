/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* Is there an SF7, 812.5 kHz LoRa chirp in 4096 raw ADC words taken at 16 MS/s?
 * The carrier sits 2.5 MHz above the receiver's frequency. Removing the chirp
 * turns LoRa into a few steady tones, so most of the energy lands in a few FFT
 * bins. Noise and Wi-Fi stay spread out. Up- and down-chirps are both tried,
 * because ExpressLRS uses inverted I/Q for half of all binding IDs. */
#include <math.h>
#include <stdint.h>
#define DETECT_WORDS 4096u
#define DETECT_N 512u
#define DETECT_TOP 16u
static float detect_mix[32][2],detect_chirp[DETECT_N][2],detect_turn[DETECT_N/2][2];
static void detect_init(void){
    const double pi=3.14159265358979323846,bw=812500.0;
    for(unsigned k=0;k<32;k++){double p=-2*pi*2.5e6/16e6*k;detect_mix[k][0]=cos(p);detect_mix[k][1]=sin(p);}
    for(unsigned k=0;k<DETECT_N;k++){double t=k/2e6,p=-pi*bw*bw/128*t*t;detect_chirp[k][0]=cos(p);detect_chirp[k][1]=sin(p);}
    for(unsigned k=0;k<DETECT_N/2;k++){double p=-2*pi*k/DETECT_N;detect_turn[k][0]=cos(p);detect_turn[k][1]=sin(p);}
}
static float detect_base[DETECT_N][2]; /* 2 MS/s around the carrier */
static void detect_filter(const uint32_t *words){
    int si=0,sq=0;
    for(unsigned k=0;k<DETECT_WORDS;k++){si+=(int32_t)(words[k]<<22)>>22;sq+=(int32_t)(words[k]<<12)>>22;}
    const float mi=si/(float)DETECT_WORDS,mq=sq/(float)DETECT_WORDS;
    float older[2]={0,0};
    for(unsigned n=0;n<DETECT_N;n++){
        /* Mix to the carrier, then filter with a 16-tap triangle, keeping 1 in 8. */
        float now[2]={0,0},next[2]={0,0};
        for(unsigned j=0;j<8;j++){
            unsigned k=8*n+j;
            float i=((int32_t)(words[k]<<22)>>22)-mi,q=mq-((int32_t)(words[k]<<12)>>22); /* Q arrives negated */
            const float *m=detect_mix[k&31];
            float a=i*m[0]-q*m[1],b=i*m[1]+q*m[0],w=(j+0.5f)*0.125f;
            now[0]+=a*(1-w);now[1]+=b*(1-w);next[0]+=a*w;next[1]+=b*w;
        }
        float a=older[0]+now[0],b=older[1]+now[1];
        older[0]=next[0];older[1]=next[1];
        detect_base[n][0]=a;detect_base[n][1]=b;
    }
}
static float detect_direction(float sign){
    static float x[DETECT_N][2],power[DETECT_N];
    for(unsigned n=0;n<DETECT_N;n++){
        const float a=detect_base[n][0],b=detect_base[n][1],c=detect_chirp[n][0],d=sign*detect_chirp[n][1];
        unsigned r=0;for(unsigned bit=1,v=n;bit<DETECT_N;bit<<=1,v>>=1)r=r<<1|(v&1);
        x[r][0]=a*c-b*d;x[r][1]=a*d+b*c;
    }
    for(unsigned half=1;half<DETECT_N;half<<=1)
        for(unsigned at=0;at<DETECT_N;at+=2*half)
            for(unsigned j=0;j<half;j++){
                const float *w=detect_turn[j*(DETECT_N/2/half)];
                float *p=x[at+j],*q=x[at+j+half];
                float a=q[0]*w[0]-q[1]*w[1],b=q[0]*w[1]+q[1]*w[0];
                q[0]=p[0]-a;q[1]=p[1]-b;p[0]+=a;p[1]+=b;
            }
    float total=1e-9f,top=0;
    for(unsigned k=0;k<DETECT_N;k++)total+=power[k]=x[k][0]*x[k][0]+x[k][1]*x[k][1];
    for(unsigned n=0;n<DETECT_TOP;n++){
        unsigned best=0;for(unsigned k=1;k<DETECT_N;k++)if(power[k]>power[best])best=k;
        top+=power[best];power[best]=0;
    }
    return top/total;
}
/* Share of the energy in the strongest bins, 0..1. About 0.15 for noise. */
static float detect_share(const uint32_t *words){
    detect_filter(words);
    float up=detect_direction(1),down=detect_direction(-1);
    return up>down?up:down;
}
