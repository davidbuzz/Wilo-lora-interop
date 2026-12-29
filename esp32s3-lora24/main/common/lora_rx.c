/* SPDX-License-Identifier: GPL-3.0-or-later
 * Streaming SF7, SF6 and SF5 receiver, derived from LORA32's INFO19 receiver.
 * Differences: SX1280 bandwidths, an area-averaging resampler, symbol
 * alignment during the preamble, and fractional offset tracking. These let it
 * decode a frame that is sent once, and hold sync over long frames. */
#include "lora_rx.h"
#include <string.h>
#include <stdlib.h>
static unsigned rx_sf,rx_n,rx_extra;    /* spreading factor, chips in a symbol, see lora_rx_spread() */
#define N rx_n
#define MASK (N-1u)
#define PREAMBLE_QUALITY (rx_sf==5?200u:70u) /* three agreeing peaks are needed as well; noise has higher ones at SF5 */
#define SYNC_QUALITY 50u
#ifdef LORA_HOST_TEST
#include <math.h>
#define HOT
#define CYCLES() 0u
#else
#include "esp_attr.h"
#include "esp_cpu.h"
#define HOT IRAM_ATTR
#define CYCLES() esp_cpu_get_cycle_count()
extern int modem_fft_sc16(int16_t *,int,int16_t *);
extern void modem_dechirp_sc16(const modem_iq_t *,modem_iq_t *,const modem_iq_t *,unsigned);
#endif
enum {SEARCH,PREAMBLE,SYNC2,DOWN,PAYLOAD};
static modem_iq_t up[LORA_N] __attribute__((aligned(16))),down[LORA_N] __attribute__((aligned(16)));
static modem_iq_t shifted[LORA_N] __attribute__((aligned(16))); /* up, moved by a fraction of a bin */
static modem_iq_t table[LORA_N/2] __attribute__((aligned(16))),window[LORA_N] __attribute__((aligned(16))),vector[LORA_N] __attribute__((aligned(16)));
static uint8_t reverse[LORA_N];
static struct {
    modem_iq_t ring[LORA_N],previous;
    int32_t sum_i,sum_q;
    uint32_t end,end_counted,next_fft,sync2_start;
    int need;                       /* units left in the current output chip */
    unsigned phase,state,hits,last,wait,symbol_count,expected;
    int32_t offset;                 /* bin of symbol 0, Q8 */
    int32_t applied;                /* fraction built into shifted[], Q8 */
    unsigned averaged;
    int32_t drift,drifted;
    uint32_t quality_sum;
    int cfo_bins;
    bool half,invert;
    uint8_t in,shift,sync1,sync2;
    uint32_t bw;
    uint8_t symbols[LORA7_MAX_SYMBOLS],payload[255];
    lora7_header_t header;
    lora_packet_fn emit;
    lora_rx_stats_t stats;
} rx;
/* Headerless frames: this many symbols follow the sync word and go to emit as
 * they are. 0 means normal frames with a header. */
static unsigned fixed_symbols;
static int32_t fixed_offset;            /* Hz of the CFO that is a known tuning difference */
HOT static int signed_bin(unsigned b){return (int)((b+N/2)&MASK)-(int)(N/2);}
HOT static int32_t wrap_q8(int32_t v){return (int32_t)((uint32_t)(v+(int32_t)(N*128u))&(N*256u-1u))-(int32_t)(N*128u);}
HOT static bool near(unsigned a,unsigned b,int limit){int d=signed_bin(a-b);return d>=-limit && d<=limit;}
/* Reference chirp exp(j*2pi*(k^2/2N - k/2 + offset*k/N)). */
HOT static void build_reference(modem_iq_t *out,int32_t q8,bool negative){
    for(unsigned k=0;k<N;k++){
        uint32_t p=(uint32_t)(k*k)*(1u<<(31-rx_sf))-(k<<31)+(uint32_t)(q8*(int32_t)k)*(1u<<(24-rx_sf));
        if(negative)p=0u-p;
        out[k]=(modem_iq_t){lora_cos(p),lora_sin(p)};
    }
}
static void spread(unsigned sf){
    if(rx_sf==sf)return;
    rx_sf=sf;rx_n=1u<<sf;
    lora_trig_init();
    build_reference(up,0,false);build_reference(down,0,true);
    for(unsigned k=0;k<N;k++){
        unsigned r=0;for(unsigned j=0;j<sf;j++)r=(r<<1)|((k>>j)&1);reverse[k]=r;
    }
    for(unsigned k=0;k<N/2;k++){uint32_t p=k<<(32-sf);table[reverse[k]>>1]=(modem_iq_t){lora_cos(p),lora_sin(p)};}
}
/* Dechirp and FFT one symbol. *residual is the peak's distance from the bin
 * centre in Q8 (Jacobsen's estimator). */
HOT static unsigned detect(const modem_iq_t *chirp,uint16_t *quality,int32_t *residual){
    unsigned start=CYCLES(),first=rx.end&MASK;
    /* Scale weak input up: the fixed-point FFT halves at every stage. Each
     * word holds I (low) and Q (high); XOR with its sign gives the size. */
    const uint32_t *ring=(const uint32_t *)rx.ring;uint32_t seen=0;
    for(unsigned k=0;k<N;k++){
        uint32_t w=ring[k],sign=(w>>15)&0x00010001u;
        seen|=w^((sign<<16)-sign);
    }
    uint32_t peak_in=(seen|seen>>16)&0x7fffu;
    unsigned gain=0;while(peak_in && gain<10 && (peak_in<<(gain+1))<16384)gain++;
    uint32_t *to=(uint32_t *)window;
    for(unsigned part=0;part<2;part++){
        const uint32_t *from=part?ring:ring+first;
        for(unsigned k=part?first:N-first;k;k--){
            uint32_t w=*from++;
            *to++=((w<<gain)&0xffffu)|((w&0xffff0000u)<<gain);
        }
    }
#ifdef LORA_HOST_TEST
    int32_t vi[LORA_N],vq[LORA_N];
    for(unsigned k=0;k<N;k++){
        int32_t i=window[k].i,q=window[k].q,c=chirp[k].i,s=chirp[k].q;
        vi[reverse[k]]=(i*c+q*s)>>15;vq[reverse[k]]=(q*c-i*s)>>15;
    }
    for(unsigned length=2;length<=N;length*=2){unsigned half=length/2,stride=N/length;
        for(unsigned at=0;at<N;at+=length)for(unsigned j=0;j<half;j++){
            uint32_t p=0u-((uint32_t)(j*stride)<<(32-rx_sf));int32_t c=lora_cos(p),s=lora_sin(p);
            unsigned a=at+j,b=a+half;int32_t i=(vi[b]*c-vq[b]*s)>>15,q=(vi[b]*s+vq[b]*c)>>15,ai=vi[a],aq=vq[a];
            vi[a]=(ai+i)>>1;vq[a]=(aq+q)>>1;vi[b]=(ai-i)>>1;vq[b]=(aq-q)>>1;
        }
    }
#define BIN(k) ((modem_iq_t){vi[k],vq[k]})
#define ORDER(k) (k)
#else
    modem_dechirp_sc16(window,vector,chirp,N/4);
    modem_fft_sc16((int16_t *)vector,N,(int16_t *)table);
#define BIN(k) (vector[reverse[k]])
#define ORDER(k) (reverse[k])
#endif
    unsigned best=0;uint32_t total=0,peak=0;
    for(unsigned k=0;k<N;k++){
#ifdef LORA_HOST_TEST
        int32_t i=vi[k],q=vq[k];
#else
        uint32_t p=((const uint32_t *)vector)[k];int32_t i=(int32_t)(p<<16)>>16,q=(int32_t)p>>16;
#endif
        uint32_t power=i*i+q*q;total+=power;if(power>peak){peak=power;best=k;}
    }
    best=ORDER(best);
    /* total stays below 2^30, so the float conversion is only a rounding. */
    *quality=total?(uint16_t)(1000.0f*(float)peak/(float)total):0;
    modem_iq_t a=BIN((best-1u)&MASK),b=BIN(best),c=BIN((best+1u)&MASK);
    float ni=a.i-c.i,nq=a.q-c.q,di=2*b.i-a.i-c.i,dq=2*b.q-a.q-c.q,power=di*di+dq*dq;
    float delta=power>0?(ni*di+nq*dq)/power:0;
    if(delta>0.6f)delta=0.6f;
    if(delta<-0.6f)delta=-0.6f;
    *residual=(int32_t)(delta*256.0f);
    unsigned cost=CYCLES()-start;if(cost>rx.stats.fft_max)rx.stats.fft_max=cost;
    rx.stats.fft_cycles+=cost;rx.stats.ffts++;rx.stats.quality=*quality;return best;
}
HOT static void search(void){rx.state=SEARCH;rx.hits=rx.symbol_count=rx.expected=0;rx.next_fft=rx.end+N;}
/* Remember the offset. The whole part is subtracted from the peak bin, the
 * fraction is removed before the FFT so peaks stay on bin centres. */
HOT static int apply_offset(void){
    int whole=(rx.offset+128)>>8;int32_t fraction=rx.offset-whole*256;
    if(abs(fraction-rx.applied)>=16){build_reference(shifted,fraction,false);rx.applied=fraction;}
    return whole;
}
HOT static void finish(void){
    if(fixed_symbols){
        rx.stats.packets++;
        lora7_header_t header={0};header.length=rx.symbol_count;
        lora_rx_info_t info={(uint16_t)(rx.quality_sum/rx.symbol_count),rx.stats.cfo};
        if(rx.emit)rx.emit(rx.symbols,&header,&info);
        search();return;
    }
    if(lora7_decode(rx.symbols,rx.symbol_count,rx.payload,sizeof(rx.payload),&rx.header)){
        rx.stats.packets++;
        lora_rx_info_t info={(uint16_t)(rx.quality_sum/rx.symbol_count),rx.stats.cfo};
        if(rx.emit)rx.emit(rx.payload,&rx.header,&info);
    }else rx.stats.crc_fail++;
    search();
}
HOT static void payload_symbol(void){
    uint16_t quality;int32_t residual;
    int whole=apply_offset();
    int32_t fraction=rx.applied;
    unsigned bin=detect(shifted,&quality,&residual);
    /* Follow clock drift slowly; one wrong symbol moves this by < 0.1 bin. */
    rx.offset+=(whole*256+fraction+residual-rx.offset)/8;
    rx.drifted+=rx.drift;
    int units=(rx.drifted+32768)>>16;rx.drifted-=units*65536;rx.need-=units;
    rx.quality_sum+=quality;
    rx.symbols[rx.symbol_count++]=(bin-(unsigned)whole)&MASK;
    rx.next_fft=rx.end+N;
    if(fixed_symbols)rx.expected=fixed_symbols;
    else if(rx.symbol_count==8){
        /* Header symbols only use every fourth bin: round to the nearest. */
        for(unsigned j=0;j<8;j++)rx.symbols[j]=((((rx.symbols[j]+1u)&MASK)>>2<<2)+1u)&MASK;
        if(!lora7_header(rx.symbols,8,&rx.header)){rx.stats.header_fail++;search();return;}
        rx.stats.headers++;
        rx.expected=8+((2u*rx.header.length+(rx.header.crc?4u:0u)+6u)/7u)*(4u+rx.header.cr);
    }
    if(rx.expected && rx.symbol_count==rx.expected)finish();
}
HOT static void tick(void){
    if(rx.state==PAYLOAD){payload_symbol();return;}
    uint16_t quality;int32_t residual;
    unsigned bin=detect(rx.state==DOWN?down:up,&quality,&residual),start=rx.end-N;
    rx.next_fft=rx.end+N;
    if(rx.state==SEARCH){
        if(quality<PREAMBLE_QUALITY){rx.hits=0;return;}
        rx.hits=rx.hits && near(bin,rx.last,1)?rx.hits+1:1;rx.last=bin;
        if(rx.hits>=3){
            /* Slide the window so the preamble falls near bin 0. Windows then
             * match symbol edges to within the carrier offset, and the sync
             * symbols are not split between two windows. */
            unsigned slide=(N-bin)&MASK;if(slide<N/8)slide+=N;
            rx.next_fft=rx.end+slide;
            rx.state=PREAMBLE;rx.averaged=0;rx.offset=0;rx.wait=0;
        }
        return;
    }
    if(quality<SYNC_QUALITY){search();return;}
    if(rx.state==PREAMBLE){
        int base=(rx.offset+128)>>8;
        if(near(bin,rx.averaged?(unsigned)base:0u,2)){
            int32_t exact=signed_bin(bin)*256+residual;
            rx.averaged++;rx.offset+=(exact-rx.offset)/(int32_t)(rx.averaged<8?rx.averaged:8);
            if(++rx.wait>200)search();
            return;
        }
        if(rx.averaged && near(bin,(unsigned)base+rx.sync1,2)){rx.state=SYNC2;return;}
        search();return;
    }
    int base=(rx.offset+128)>>8;
    if(rx.state==SYNC2){
        if(near(bin,(unsigned)base+rx.sync2,2)){rx.state=DOWN;rx.sync2_start=start;return;}
        search();return;
    }
    /* Upchirp bin = cfo+timing, downchirp bin = cfo-timing (chips, mod 128).
     * The window is already near a symbol edge, so take the small timing. */
    int32_t timing=wrap_q8(rx.offset-(signed_bin(bin)*256+residual))/2,cfo=wrap_q8(rx.offset-timing);
    rx.stats.timing=timing/256;rx.stats.syncs++;
    int32_t hertz=(int32_t)((int64_t)cfo*rx.bw/(int32_t)(N*256));
    rx.stats.cfo=rx.invert?-hertz:hertz;
    /* Move the sampling instants too. A fraction of a chip matters: the two
     * parts of a wrapped chirp cancel when timing is off by half a chip. */
    int32_t later=-timing,whole=later>>8;
    rx.need+=((later-whole*256)<<rx.shift)>>8;
    rx.offset=cfo;
    /* Both radios derive carrier and symbol rate from one crystal, so the
     * carrier offset also gives the symbol clock error. Q16 resampler units
     * per symbol. */
    rx.drift=(int32_t)((int64_t)(rx.stats.cfo-fixed_offset)*(int32_t)(N<<rx.shift)*65536/(int64_t)LORA_CARRIER_NOMINAL);
    rx.drifted=0;
    rx.next_fft=rx.sync2_start+(unsigned)whole+13u*N/4u+rx_extra*N+N;
    rx.quality_sum=0;rx.symbol_count=rx.expected=0;rx.applied=100000;rx.state=PAYLOAD;
}
static void configure(void){
    rx.in=lora_phy.bw->rx_in;rx.shift=lora_phy.bw->rx_shift;rx.need=1<<rx.shift;rx.bw=lora_phy.bw->bw;
    rx.invert=lora_phy.invert;rx.sync1=(lora_phy.sync>>4)*8u;rx.sync2=(lora_phy.sync&15u)*8u;
    rx.next_fft=N;
}
/* Straight from the ADC at 16 MS/s, for 812.5 kHz only. A chip is 256/13
 * samples. Each output chip is the mean of the 20 samples from the nearest start,
 * mixed down by 2.5 MHz, which repeats every 32 samples. That one step replaces
 * the native mixer, its decimation by four, and the resampler below. */
#define RAW_TAPS 20u
#define RAW_READ 24u                    /* samples lora_chip may touch */
/* [phase][I, Q word half][four samples][real, imaginary result][halfwords] */
static int16_t raw_taps[32][2][RAW_TAPS/4][2][8] __attribute__((aligned(16)));
static const int16_t raw_ones[8] __attribute__((aligned(16)))={1,1,1,1,1,1,1,1};
static struct {int32_t at;unsigned phase,held;uint32_t carry[2*RAW_READ];} raw; /* at: next chip, in 1/13 sample */
static void raw_start(void){
    for(unsigned phase=0;phase<32;phase++)for(unsigned k=0;k<RAW_TAPS;k++){
        /* The radio hands over conjugated samples: (I-jQ) exp(-jp). */
        uint32_t p=(phase+k)*(5u<<27);int32_t c=lora_cos(p),s=lora_sin(p),flip=rx.invert?-1:1;
        const int16_t value[2][2]={{c,-s*flip},{-s,-c*flip}};
        for(unsigned half=0;half<2;half++)for(unsigned part=0;part<2;part++){
            int16_t *to=raw_taps[phase][half][k/4][part]+2*(k&3);
            to[half]=value[half][part];to[!half]=0;
        }
    }
    memset(&raw,0,sizeof(raw));
}
static uint32_t lora_chip_c(const uint32_t *words,const int16_t *taps,const int16_t *ones){
    (void)ones;int64_t re=0,im[8]={0};int32_t sum=0;
    for(unsigned half=0;half<2;half++)for(unsigned k=0;k<RAW_TAPS;k++){
        uint32_t w=words[k]<<(half?12:6);
        const int16_t *t=taps+(half*(RAW_TAPS/4)+k/4)*16+2*(k&3);
        for(unsigned j=0;j<2;j++){
            int32_t v=(int16_t)(w>>16*j);re+=v*t[j];im[2*(k&3)+j]+=v*t[8+j];
        }
    }
    for(unsigned j=0;j<8;j++){int64_t v=im[j]>>18;sum+=v>32767?32767:v<-32768?-32768:v;}
    return ((uint32_t)(re>>20)&0xffffu)|(uint32_t)(sum>>2)<<16;
}
#ifdef LORA_HOST_TEST
#define lora_chip lora_chip_c
#else
extern uint32_t lora_chip(const uint32_t *,const int16_t *,const int16_t *);
#endif
/* All chips that start before `stop` and whose samples are there. */
HOT static void raw_run(const uint32_t *words,unsigned count,unsigned stop){
    int32_t at=raw.at;uint32_t end=rx.end;const unsigned phase=raw.phase;
    for(;;){
        unsigned start=(unsigned)(at+6)/13u;
        if(start>=stop || start+RAW_READ>count)break;
        ((uint32_t *)rx.ring)[end&MASK]=lora_chip(words+start,raw_taps[(phase+start)&31][0][0][0],raw_ones);
        at+=256;
        /* tick moves the sampling instants by changing rx.need, in 1/32 chip */
        if(++end==rx.next_fft){rx.end=end;rx.need=0;tick();at+=rx.need*8;}
    }
    rx.end=end;raw.at=at;
}
HOT static void raw_drop(unsigned count){raw.at-=(int32_t)count*13;raw.phase+=count;}
/* `count` samples from words[first], in a ring of 16384. */
HOT void lora_rx_raw(const uint32_t *words,unsigned first,unsigned count){
    unsigned begin=CYCLES();rx.stats.input+=count/4;
    while(count){
        const uint32_t *from=words+first;unsigned n=16384u-first;if(n>count)n=count;
        first=(first+n)&16383u;count-=n;
        if(raw.held){
            unsigned more=n<RAW_READ?n:RAW_READ,held=raw.held;
            for(unsigned k=0;k<more;k++)raw.carry[held+k]=from[k];
            raw_run(raw.carry,held+more,held);
            unsigned start=(unsigned)(raw.at+6)/13u;
            if(start<held){ /* a very short piece: wait for the next */
                held+=more;raw.held=held-start;
                for(unsigned k=start;k<held;k++)raw.carry[k-start]=raw.carry[k];
                raw_drop(start);continue;
            }
            raw_drop(held);raw.held=0;
        }
        raw_run(from,n,n);
        unsigned start=(unsigned)(raw.at+6)/13u;if(start>n)start=n;
        for(unsigned k=start;k<n;k++)raw.carry[k-start]=from[k];
        raw.held=n-start;raw_drop(start);
    }
    rx.stats.samples+=rx.end-rx.end_counted;rx.end_counted=rx.end;
    unsigned cost=CYCLES()-begin;if(cost>rx.stats.block_max)rx.stats.block_max=cost;
    rx.stats.block_cycles+=cost;
}
/* Largest difference between the two versions of lora_chip, and cycles for 1000. */
unsigned lora_rx_raw_check(const uint32_t *words,unsigned *cycles){
    int worst=0;
    for(unsigned k=0;k<1000;k++){
        const int16_t *t=raw_taps[k&31][0][0][0];
        uint32_t a=lora_chip(words+k,t,raw_ones),b=lora_chip_c(words+k,t,raw_ones);
        int i=abs((int16_t)a-(int16_t)b),q=abs((int16_t)(a>>16)-(int16_t)(b>>16));
        if(i>worst)worst=i;
        if(q>worst)worst=q;
    }
    unsigned begin=CYCLES();for(unsigned k=0;k<1000;k++)(void)lora_chip(words+k,raw_taps[k&31][0][0][0],raw_ones);
    *cycles=CYCLES()-begin;return worst;
}
void lora_rx_start(lora_packet_fn emit){spread(7);rx_extra=0;lora7_init();memset(&rx,0,sizeof(rx));rx.emit=emit;fixed_symbols=0;fixed_offset=0;configure();raw_start();}
void lora_rx_spread(unsigned sf,unsigned extra){spread(sf);rx_extra=extra;rx.next_fft=N;rx.applied=100000;}
void lora_rx_fixed(unsigned symbols,int32_t offset){fixed_symbols=symbols;fixed_offset=offset;}
HOT void lora_rx_discontinuity(void){
    lora_packet_fn emit=rx.emit;lora_rx_stats_t stats=rx.stats;
    memset(&rx,0,sizeof(rx));rx.emit=emit;rx.stats=stats;rx.stats.discontinuities++;configure();
    raw.at=0;raw.held=0;
}
HOT void lora_rx_block(const modem_iq_t *input,unsigned count){
    unsigned start=CYCLES();
    rx.stats.input+=count;
    /* Working copies keep the loop in registers. tick() may move rx.need. */
    const int in=rx.in,shift=rx.shift,flip=rx.invert?-1:1;
    int need=rx.need;
    int32_t sum_i=rx.sum_i,sum_q=rx.sum_q;
    unsigned phase=rx.phase;
    uint32_t end=rx.end;
    const modem_iq_t *p=input,*stop=input+count;
    modem_iq_t first=rx.previous;
    if(p<stop && !rx.half)first=*p++;
    bool half=count || rx.half;
    /* PAIR adds two samples in phase at +500 kHz (the second times
     * exp(-j*pi/4)), which nulls the band that decimation folds in. It then
     * applies the exact -500 kHz mixer at 2 MS/s: 1,-j,-1,+j. */
#define SPIN 23170
#define PAIR(step) do{ \
        int32_t a=p->i,b=p->q; \
        int32_t re=(first.i+((a+b)*SPIN>>15))>>1,im=(first.q+((b-a)*SPIN>>15))>>1; \
        int32_t i=(step)==0?re:(step)==1?im:(step)==2?-re:-im; \
        int32_t q=(step)==0?im:(step)==1?-re:(step)==2?-im:re; \
        /* Average over each output chip, splitting samples at chip edges. */ \
        if(in<need){sum_i+=i*in;sum_q+=q*in;need-=in;} \
        else{ \
            int rest=in-need; \
            rx.ring[end&MASK]=(modem_iq_t){(int16_t)((sum_i+i*need)>>shift),(int16_t)(((sum_q+q*need)>>shift)*flip)}; \
            sum_i=i*rest;sum_q=q*rest;need=full-rest; \
            if(++end==rx.next_fft){rx.end=end;rx.need=need;tick();need=rx.need;} \
        } \
    }while(0)
    const int full=1<<shift;
    /* `first` is loaded and p points at its partner. */
    while(p<stop){
        if(!(phase&3u) && stop-p>=8){
            PAIR(0);first=p[1];p+=2;PAIR(1);first=p[1];p+=2;
            PAIR(2);first=p[1];p+=2;PAIR(3);p+=1;phase+=4;
        }else{
            switch(phase++&3u){case 0:PAIR(0);break;case 1:PAIR(1);break;case 2:PAIR(2);break;default:PAIR(3);}
            p++;
        }
        half=p<stop;
        if(half)first=*p++;
    }
    rx.previous=first;rx.half=half;rx.need=need;rx.sum_i=sum_i;rx.sum_q=sum_q;rx.phase=phase;
    rx.stats.samples+=end-rx.end_counted;rx.end_counted=rx.end=end;
    unsigned cost=CYCLES()-start;if(cost>rx.stats.block_max)rx.stats.block_max=cost;
    rx.stats.block_cycles+=cost;
}
lora_rx_stats_t lora_rx_stats(void){return rx.stats;}
