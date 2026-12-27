/* Host build of the firmware's transmitter and receiver. GPL-3.0-or-later.
 *   host_modem tx <khz> <cr> <invert> <hexpayload>   -> int16 I/Q at 40 MS/s on stdout
 *   host_modem rx <khz> <invert>                     <- raw ADC words (uint32) at 16 MS/s on stdin
 *   host_modem elrs 812 <invert> <bytes>             <- the same words, ExpressLRS packets
 *   host_modem elrsraw 812 <invert> <bytes>          <- the same, by the one-core receiver
 * The rx path includes the radio's conjugated I/Q order, as on the board. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lora_rx.h"
#include "lora_wave.h"
#include "elrs_codec.h"
/* The board hands over 32 samples at a time. */
static void collect(const modem_iq_t *in,unsigned count){
    static modem_iq_t held[32];static unsigned used;
    while(count--){held[used++]=*in++;if(used==32){lora_rx_block(held,32);used=0;}}
}
static void emit(const uint8_t *p,const lora7_header_t *h,const lora_rx_info_t *info){
    printf("PACKET cr=%u crc=%u quality=%u cfo=%d hex=",h->cr,h->crc,info->quality,(int)info->cfo);
    for(unsigned k=0;k<h->length;k++)printf("%02x",p[k]);
    putchar('\n');
}
static unsigned elrs_bytes;
static void emit_elrs(const uint8_t *symbols,const lora7_header_t *h,const lora_rx_info_t *info){
    uint8_t p[13];unsigned wrong=elrs_decode(symbols,elrs_bytes,p);
    if(h->length!=elrs_symbols(elrs_bytes))return;
    printf("ELRS wrong=%u quality=%u cfo=%d hex=",wrong,info->quality,(int)info->cfo);
    for(unsigned k=0;k<elrs_bytes;k++)printf("%02x",p[k]);
    putchar('\n');
}
int main(int argc,char **argv){
    if(argc<4 || !lora_phy_bandwidth(atoi(argv[2])))return 2;
    lora7_init();lora_trig_init();
    if(!strcmp(argv[1],"tx") && argc==6){
        static uint32_t block[8160];
        lora_phy.invert=atoi(argv[4]);
        uint8_t p[255],s[LORA7_MAX_SYMBOLS];unsigned n=strlen(argv[5])/2;
        for(unsigned k=0;k<n;k++){unsigned v;sscanf(argv[5]+2*k,"%2x",&v);p[k]=v;}
        unsigned count=lora7_encode(p,n,atoi(argv[3]),true,s,sizeof(s));
        void *memory=aligned_alloc(16,65536);
        uint32_t total=count?lora_wave_build(memory,s,count):0;
        if(!total || LORA_WAVE_BYTES>65536)return 3;
        for(uint32_t at=0;at<total+8160;at+=8160){
            lora_wave_render(block,at,8160);
            int16_t iq[2*8160];
            for(unsigned k=0;k<8160;k++){iq[2*k]=(int32_t)(block[k]<<22)>>22;iq[2*k+1]=(int32_t)(block[k]<<12)>>22;}
            fwrite(iq,4,8160,stdout);
        }
        return 0;
    }
    if(!strcmp(argv[1],"rx") || (!strncmp(argv[1],"elrs",4) && argc==5)){
        static uint32_t words[16384];size_t n;
        lora_phy.invert=atoi(argv[3]);
        modem_dsp_init();modem_decoder_start(1,NULL,NULL);
        if(argc==5){elrs_bytes=atoi(argv[4]);lora_rx_start(emit_elrs);lora_rx_fixed(elrs_symbols(elrs_bytes),lora_phy.invert?100000:-100000);}
        else lora_rx_start(emit);modem_native_sink(collect);
        if(!strcmp(argv[1],"elrsraw")){
            /* As on the board: pieces of 512 that wrap around the ring, and odd ones. */
            static uint32_t piece[512];unsigned at=16000,turn=0;
            while((n=fread(piece,4,++turn%5?512:turn%19+1,stdin))){
                for(unsigned k=0;k<n;k++)words[(at+k)&16383]=piece[k];
                lora_rx_raw(words,at,n);at=(at+n)&16383;
            }
        }else while((n=fread(words,4,16384,stdin)))modem_decoder_native(words,0,n,1,true);
        lora_rx_stats_t s=lora_rx_stats();
        printf("STATS syncs=%u headers=%u packets=%u header_fail=%u crc_fail=%u\n",s.syncs,s.headers,s.packets,s.header_fail,s.crc_fail);
        return 0;
    }
    return 2;
}
