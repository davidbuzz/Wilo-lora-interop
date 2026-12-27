/* SPDX-License-Identifier: GPL-3.0-or-later
 * ExpressLRS 2.4 GHz LoRa payloads at SF7: the SX1280's long-interleaved 4/8
 * code without a header. 8 bytes are 21 symbols (150 Hz), 13 bytes are 32
 * (100 Hz Full). tools/elrs_phy.py is the same decoder for the PC. */
#pragma once
#include <stdint.h>
#include <string.h>
#define ELRS_SYMBOLS_MAX 32u
static inline unsigned elrs_symbols(unsigned bytes){return 8u+(16u*bytes-40u+6u)/7u;}
/* Returns how many wrong bits were put right. Real packets have few; noise has
 * about 2 for each of the 2*bytes codewords. */
static unsigned elrs_decode(const uint8_t *symbols,unsigned bytes,uint8_t *out){
    static const uint8_t code[16]={0x00,0x8b,0x4e,0xc5,0x2d,0xa6,0x63,0xe8,0x17,0x9c,0x59,0xd2,0x3a,0xb1,0x74,0xff};
    static const uint8_t white[13]={0xff,0xfe,0xfc,0xf8,0xf0,0xe1,0xc2,0x85,0x0b,0x17,0x2f,0x5e,0xbc};
    uint8_t word[26]={0};unsigned at=0,wrong=0;
    for(unsigned k=0;k<elrs_symbols(bytes);k++){
        unsigned v=(symbols[k]-1u)&127u,n=7;
        if(k<8){v=((symbols[k]+1u)&127u)>>2;n=5;} /* only every fourth bin is used */
        v^=v>>1;
        for(unsigned j=0;j<n && at<16*bytes;j++,at++)if(v>>j&1u)word[at%(2*bytes)]|=0x80u>>at/(2*bytes);
    }
    memset(out,0,bytes);
    for(unsigned c=0;c<2*bytes;c++){
        unsigned best=0,least=9;
        for(unsigned n=0;n<16;n++){unsigned d=__builtin_popcount(word[c]^code[n]);if(d<least){least=d;best=n;}}
        wrong+=least;out[c/2]|=best<<(c&1u?4:0);
    }
    for(unsigned j=0;j<bytes;j++)out[j]^=white[j];
    return wrong;
}
