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
/* Chips in a symbol, up-chirps in the preamble, and between the down-chirps and the payload */
#define EXTRA 1u                         /* what the extra ones carry, read from a real radio; ELRS_EXTRA */
static unsigned wave_n=LORA_N,wave_preamble=LORA_PREAMBLE,wave_extra;
void lora_wave_spread(unsigned sf,unsigned preamble,unsigned extra){wave_n=1u<<sf;wave_preamble=preamble;wave_extra=extra;}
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
static bool build_tables(void *memory,uint32_t offset){
    const uint32_t num=lora_phy.bw->tx_num,den=lora_phy.bw->tx_den;
    const unsigned size=(num/den*wave_n/LORA_N+1+16+7)&~7u;
    if(size>LORA_WAVE_TABLE)return false;
    const double turn=18446744073709551616.0,bw=lora_phy.bw->bw,fs=LORA_TX_RATE;
    step.carrier=(uint64_t)(turn*(offset/fs));
    step.linear=(uint64_t)(turn*(bw/(2*fs)));
    step.square=(uint64_t)(turn*(bw*bw/(2.0*wave_n*fs*fs)));
    wave.table[0]=memory;wave.table[1]=wave.table[0]+LORA_WAVE_TABLE;
    for(unsigned t=0;t<2;t++)for(unsigned j=0;j<size;j++)wave.table[t][j]=pack(table_phase(t,j),AMPLITUDE);
    return true;
}
/* Fills `runs`; returns their number, the last one silent, or 0 if `most` is too few. */
static unsigned build_runs(lora_run_t *runs,unsigned most,const uint8_t *symbols,unsigned count){
    const uint32_t num=lora_phy.bw->tx_num,den=lora_phy.bw->tx_den;
    uint32_t phase=0;unsigned used=0;
    /* All times below are in 1/(128*den) samples. A chip is num such units. */
    const uint32_t unit=128u*den;
    uint64_t at=0;
    const unsigned n=wave_n,head=wave_preamble+2,body=head+3+wave_extra,total=body+count;
    for(unsigned k=0;k<total;k++){
        bool down=k>=head && k<head+3;
        unsigned chips=k==head+2?n/4:n,s=0;
        if(k==wave_preamble)s=(lora_phy.sync>>4)*8u;
        else if(k==wave_preamble+1)s=(lora_phy.sync&15u)*8u;
        else if(k>=body)s=symbols[k-body]&(n-1u);
        else if(k>=head+3)s=EXTRA;
        /* Part 0 runs to the band edge, part 1 is the wrapped remainder. */
        for(unsigned part=0;part<(s?2u:1u);part++){
            uint64_t from=at+(part?(uint64_t)(n-s)*num:0);
            uint32_t start=round_to(from,unit,8);
            int64_t index=(int64_t)start*unit-(int64_t)from+(part?0:(int64_t)s*num);
            uint32_t j=index<0?0:round_to((uint64_t)index,unit,4);
            if(used+1>=most)return 0;
            if(used){
                const lora_run_t *p=&runs[used-1];
                phase+=table_phase(p->table&1,p->index+start-p->start);
            }
            unsigned table=down!=lora_phy.invert;
            phase-=table_phase(table,j);
            runs[used++]=(lora_run_t){start,(uint16_t)j,(uint16_t)table,pack(phase,32767)};
        }
        at+=(uint64_t)chips*num;
    }
    runs[used++]=(lora_run_t){round_to(at,unit,8),0,SILENT,0};
    return used;
}
uint32_t lora_wave_build(void *memory,const uint8_t *symbols,unsigned count){
    if(!count || !build_tables(memory,LORA_CARRIER_OFFSET))return 0;
    wave.runs=(lora_run_t *)(wave.table[1]+LORA_WAVE_TABLE);
    wave.count=build_runs(wave.runs,LORA_WAVE_RUNS,symbols,count);
    if(!wave.count)return 0;
    wave.samples=wave.runs[wave.count-1].start;
    lora_wave_schedule(1,0);
    return wave.samples;
}
void lora_wave_schedule(unsigned repeats,uint32_t gap){
    wave.period=wave.samples+(gap&~7u);wave.end=wave.period*repeats;
}
HOT static void silence(uint32_t *dst,uint32_t words){
    for(;words;words-=8,dst+=8)dst[0]=dst[1]=dst[2]=dst[3]=dst[4]=dst[5]=dst[6]=dst[7]=0;
}
/* Samples [at, at+left) of one frame. The last run is silent and has no end. */
HOT static void render_runs(uint32_t *dst,const lora_run_t *runs,unsigned count,uint32_t at,uint32_t left){
    uint32_t rotation[4] __attribute__((aligned(16)));
    unsigned lo=0,hi=count-1;
    while(lo<hi){unsigned mid=(lo+hi+1)/2;if(runs[mid].start<=at)lo=mid;else hi=mid-1;}
    for(const lora_run_t *run=runs+lo;left;run++){
        uint32_t n=left;
        if(run->table!=SILENT && n>run[1].start-at)n=run[1].start-at;
        if(run->table==SILENT)silence(dst,n);
        else{
            rotation[0]=rotation[1]=rotation[2]=rotation[3]=run->rotate;
            lora_rotate_pack(dst,wave.table[run->table]+run->index+(at-run->start),rotation,n/4);
        }
        dst+=n;at+=n;left-=n;
    }
}
HOT void lora_wave_render(uint32_t *dst,uint32_t offset,uint32_t words){
    while(words){
        uint32_t left=words;
        if(offset>=wave.end){
            silence(dst,left);
            break;
        }
        uint32_t at=offset%wave.period;
        if(left>wave.period-at)left=wave.period-at;
        offset+=left;words-=left;
        render_runs(dst,wave.runs,wave.count,at,left);
        dst+=left;
    }
    MEMW();
}
/* An endless signal: one frame, or silence, in each slot of `period` samples. */
typedef struct {volatile uint32_t slot;unsigned count;lora_run_t runs[LORA_STREAM_RUNS];} stream_slot_t;
_Static_assert(LORA_STREAM_BYTES>=8u*LORA_WAVE_TABLE+LORA_STREAM_SLOTS*sizeof(stream_slot_t),"LORA_STREAM_BYTES");
static struct {uint32_t period;stream_slot_t *ring;volatile uint32_t missed;} stream;
bool lora_stream_start(void *memory,uint32_t offset_hz,uint32_t period){
    stream.period=period;stream.missed=0;stream.ring=(stream_slot_t *)((uint32_t *)memory+2u*LORA_WAVE_TABLE);
    for(unsigned k=0;k<LORA_STREAM_SLOTS;k++)stream.ring[k].slot=UINT32_MAX;
    return !(period&7u) && build_tables(memory,offset_hz);
}
bool lora_stream_put(uint32_t slot,const uint8_t *symbols,unsigned count){
    unsigned k=slot%LORA_STREAM_SLOTS;
    stream.ring[k].slot=UINT32_MAX;MEMW();
    unsigned used=count?build_runs(stream.ring[k].runs,LORA_STREAM_RUNS,symbols,count):0;
    if(count && (!used || stream.ring[k].runs[used-1].start>stream.period))return false;
    stream.ring[k].count=used;MEMW();stream.ring[k].slot=slot;return true;
}
uint32_t lora_stream_missed(void){return stream.missed;}
/* Samples from `at` on in slot `slot`; may run into the next slots. */
HOT void lora_stream_render(uint32_t *dst,uint32_t slot,uint32_t at,uint32_t words){
    while(words){
        uint32_t left=stream.period-at;if(left>words)left=words;
        unsigned k=slot%LORA_STREAM_SLOTS;
        if(stream.ring[k].slot!=slot){stream.missed++;silence(dst,left);}
        else if(!stream.ring[k].count)silence(dst,left);
        else render_runs(dst,stream.ring[k].runs,stream.ring[k].count,at,left);
        dst+=left;words-=left;at=0;slot++;
    }
    MEMW();
}
