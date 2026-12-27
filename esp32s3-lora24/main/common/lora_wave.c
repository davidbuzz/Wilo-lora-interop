/* SPDX-License-Identifier: GPL-3.0-or-later
 * LoRa frame synthesis at 40 MS/s for bandwidths whose symbols are not a whole
 * number of samples. Symbol edges come from exact rational time, so rounding
 * them (to 8 samples, 0.2 us) never accumulates. */
#include "lora_wave.h"
#include <math.h>
#include <string.h>
#ifdef LORA_HOST_TEST
#define HOT
#define MEMW() ((void)0)
/* Bit-exact model of the assembly renderer in modem_vector.S. */
static void lora_rotate_pack(uint32_t *dst,const uint32_t *src,const uint32_t *rotation,unsigned groups){
    int32_t c=(int16_t)rotation[0],s=(int16_t)(rotation[0]>>16);
    for(unsigned k=0;k<groups*4;k++){
        int32_t i=(int16_t)src[k],q=(int16_t)(src[k]>>16);
        int32_t a=(i*c-q*s)>>15,b=(i*s+q*c)>>15;
        dst[k]=((uint32_t)a&1023u)|(((uint32_t)b&1023u)<<10);
    }
}
#else
#include "esp_attr.h"
#define HOT IRAM_ATTR
#define MEMW() __asm__ volatile("memw" ::: "memory")
extern void lora_rotate_pack(uint32_t *,const uint32_t *,const uint32_t *,unsigned);
#endif
#define AMPLITUDE 180
#define SILENT 2u
static const lora_bw_t widths[]={
    {812500,81920,13,13,5},{1625000,40960,13,13,4},{1250000,4096,1,5,3}};
lora_phy_t lora_phy={&widths[0],0x12,false};
int16_t lora_cos_table[1024];
static struct {uint32_t *table[2];lora_run_t *runs;unsigned count;uint32_t samples,period,end;} wave;

bool lora_phy_bandwidth(unsigned khz){
    for(unsigned k=0;k<3;k++)if(widths[k].bw/1000==khz){lora_phy.bw=&widths[k];return true;}
    return false;
}
void lora_trig_init(void){
    for(unsigned k=0;k<1024;k++)lora_cos_table[k]=lrintf(32767.0f*cosf(6.28318530718f*k/1024));
}
static uint32_t pack(uint32_t phase,int amplitude){
    int32_t i=(lora_cos(phase)*amplitude+16384)>>15,q=(lora_sin(phase)*amplitude+16384)>>15;
    return (uint16_t)i|((uint32_t)(uint16_t)q<<16);
}
/* Table phase in turns/2^32: carrier*j +/- (rate*j^2/2 - bw/2*j).
 * rate/2 = bw^2/(2*N*fs^2) turns per sample^2, held with 64 fraction bits. */
static struct {uint64_t carrier,linear,square;} step;
static uint32_t table_phase(bool down,uint32_t j){
    uint64_t chirp=step.square*((uint64_t)j*j)-step.linear*j;
    return (uint32_t)((step.carrier*j+(down?-chirp:chirp))>>32);
}
static uint32_t round_to(uint64_t num,uint32_t den,uint32_t unit){
    return (uint32_t)((num+(uint64_t)den*unit/2)/((uint64_t)den*unit))*unit;
}
uint32_t lora_wave_build(void *memory,const uint8_t *symbols,unsigned count){
    const uint32_t num=lora_phy.bw->tx_num,den=lora_phy.bw->tx_den;
    const unsigned size=(num/den+1+16+7)&~7u;
    if(!count || size>LORA_WAVE_TABLE)return 0;
    const double turn=18446744073709551616.0,bw=lora_phy.bw->bw,fs=LORA_TX_RATE;
    step.carrier=(uint64_t)(turn*(LORA_CARRIER_OFFSET/fs));
    step.linear=(uint64_t)(turn*(bw/(2*fs)));
    step.square=(uint64_t)(turn*(bw*bw/(2.0*LORA_N*fs*fs)));
    wave.table[0]=memory;wave.table[1]=wave.table[0]+LORA_WAVE_TABLE;
    wave.runs=(lora_run_t *)(wave.table[1]+LORA_WAVE_TABLE);wave.count=0;
    for(unsigned t=0;t<2;t++)for(unsigned j=0;j<size;j++)wave.table[t][j]=pack(table_phase(t,j),AMPLITUDE);

    uint32_t phase=0;
    /* All times below are in 1/(128*den) samples. A chip is num such units. */
    const uint32_t unit=128u*den;
    uint64_t at=0;
    const unsigned head=LORA_PREAMBLE+2,total=head+3+count;
    for(unsigned k=0;k<total;k++){
        bool down=k>=head && k<head+3;
        unsigned chips=k==head+2?32:128,s=0;
        if(k==LORA_PREAMBLE)s=(lora_phy.sync>>4)*8u;
        else if(k==LORA_PREAMBLE+1)s=(lora_phy.sync&15u)*8u;
        else if(k>=head+3)s=symbols[k-head-3]&127u;
        /* Part 0 runs to the band edge, part 1 is the wrapped remainder. */
        for(unsigned part=0;part<(s?2u:1u);part++){
            uint64_t from=at+(part?(uint64_t)(128-s)*num:0);
            uint32_t start=round_to(from,unit,8);
            int64_t index=(int64_t)start*unit-(int64_t)from+(part?0:(int64_t)s*num);
            uint32_t j=index<0?0:round_to((uint64_t)index,unit,4);
            if(wave.count+1>=LORA_WAVE_RUNS)return 0;
            if(wave.count){
                const lora_run_t *p=&wave.runs[wave.count-1];
                phase+=table_phase(p->table&1,p->index+start-p->start);
            }
            unsigned table=down!=lora_phy.invert;
            phase-=table_phase(table,j);
            wave.runs[wave.count++]=(lora_run_t){start,(uint16_t)j,(uint16_t)table,pack(phase,32767)};
        }
        at+=(uint64_t)chips*num;
    }
    wave.samples=round_to(at,unit,8);
    wave.runs[wave.count++]=(lora_run_t){wave.samples,0,SILENT,0};
    lora_wave_schedule(1,0);
    return wave.samples;
}
void lora_wave_schedule(unsigned repeats,uint32_t gap){
    wave.period=wave.samples+(gap&~7u);wave.end=wave.period*repeats;
}
HOT void lora_wave_render(uint32_t *dst,uint32_t offset,uint32_t words){
    uint32_t rotation[4] __attribute__((aligned(16)));
    while(words){
        uint32_t left=words;
        if(offset>=wave.end){
            for(uint32_t k=0;k<left;k++)dst[k]=0;
            break;
        }
        uint32_t at=offset%wave.period;
        if(left>wave.period-at)left=wave.period-at;
        offset+=left;words-=left;
        unsigned lo=0,hi=wave.count-1;
        while(lo<hi){unsigned mid=(lo+hi+1)/2;if(wave.runs[mid].start<=at)lo=mid;else hi=mid-1;}
        for(const lora_run_t *run=wave.runs+lo;left;run++){
            uint32_t n=left;
            if(run->table!=SILENT && n>run[1].start-at)n=run[1].start-at;
            if(run->table==SILENT)for(uint32_t k=0;k<n;k++)dst[k]=0;
            else{
                rotation[0]=rotation[1]=rotation[2]=rotation[3]=run->rotate;
                lora_rotate_pack(dst,wave.table[run->table]+run->index+(at-run->start),rotation,n/4);
            }
            dst+=n;at+=n;left-=n;
        }
    }
    MEMW();
}
