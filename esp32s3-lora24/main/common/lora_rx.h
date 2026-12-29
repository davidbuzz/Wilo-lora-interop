#pragma once
#include "modem_dsp.h"
#include "lora_codec.h"
#include "lora_phy.h"
/* quality: mean dechirped peak power fraction of the payload, 0..1000.
 * cfo: carrier offset estimate in Hz (sender minus receiver). */
typedef struct {uint16_t quality;int32_t cfo;} lora_rx_info_t;
typedef void (*lora_packet_fn)(const uint8_t *,const lora7_header_t *,const lora_rx_info_t *);
typedef struct {
    uint32_t input,samples,ffts,syncs,headers,packets,header_fail,crc_fail,discontinuities;
    uint32_t fft_max,block_max,fft_cycles,block_cycles;
    uint16_t quality;
    int16_t timing;
    int32_t cfo;
} lora_rx_stats_t;
/* SF7 receiver at the lora_phy bandwidth. Input is 4 MS/s complex baseband
 * from the native mixer, with a remaining +500 kHz carrier. */
void lora_rx_start(lora_packet_fn);
/* After lora_rx_start, before the stream runs: receive headerless frames of
 * this many symbols. emit gets the symbols instead of bytes. offset is the part
 * of the carrier offset, in Hz, that comes from tuning and not from the crystals. */
void lora_rx_fixed(unsigned symbols,int32_t offset);
/* After lora_rx_start, before the stream runs: another spreading factor, 6 or 7, and how many up-chirps come between
 * the down-chirps and the payload. */
void lora_rx_spread(unsigned sf,unsigned extra);
void lora_rx_block(const modem_iq_t *,unsigned);
/* The same receiver fed with ADC words (a ring of 16384), 812.5 kHz only. */
void lora_rx_raw(const uint32_t *words,unsigned first,unsigned count);
unsigned lora_rx_raw_check(const uint32_t *words,unsigned *cycles);
void lora_rx_discontinuity(void);
lora_rx_stats_t lora_rx_stats(void);
