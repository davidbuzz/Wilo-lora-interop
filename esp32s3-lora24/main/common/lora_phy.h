/* SPDX-License-Identifier: GPL-3.0-or-later
 * Radio settings shared by the transmitter and the receiver. SF is fixed at 7.
 * 812.5 and 1625 kHz are SX1280 bandwidths. 1250 kHz is LORA32's own setting. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define LORA_N 128u
#define LORA_PREAMBLE 12u          /* SX1280 default */
#define LORA_TX_RATE 40000000u
#define LORA_CARRIER_OFFSET 2500000u /* waveform centre above the LO */
#define LORA_CARRIER_NOMINAL 2440000000u
typedef struct {
    uint32_t bw;                   /* Hz */
    /* Samples per symbol at 40 MS/s = tx_num/tx_den. */
    uint32_t tx_num,tx_den;
    /* One 2 MS/s input sample is rx_in units; one output chip is 1<<rx_shift. */
    uint8_t rx_in,rx_shift;
} lora_bw_t;
typedef struct {
    const lora_bw_t *bw;
    uint8_t sync;                  /* 0x12 private, 0x34 public */
    bool invert;                   /* inverted IQ, both directions */
} lora_phy_t;
extern lora_phy_t lora_phy;
/* khz: 812, 1625 or 1250. Call only while the radio is idle. */
bool lora_phy_bandwidth(unsigned khz);
/* cos of phase (full turn = 2^32), Q15. Sine is lora_cos(p-0x40000000). */
void lora_trig_init(void);
extern int16_t lora_cos_table[1024];
static inline int32_t lora_cos(uint32_t p){return lora_cos_table[(uint32_t)(p+(1u<<21))>>22];}
static inline int32_t lora_sin(uint32_t p){return lora_cos(p-0x40000000u);}
