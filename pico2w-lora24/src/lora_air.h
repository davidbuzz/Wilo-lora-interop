/* SPDX-License-Identifier: GPL-3.0-or-later
 * The one LoRa setting used here: SF7, 812.5 kHz (an SX1280 bandwidth), explicit
 * header. All times are whole numbers in units of 1/13 us:
 * a chip is 16 units, a symbol 2048 units (157.54 us). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum {
    AIR_N = 128,
    AIR_CHIP = 16,
    AIR_SYMBOL = 2048,
    AIR_US = 13,
    AIR_BW = 812500,
    AIR_PREAMBLE = 12,
    AIR_MAX_SYMBOLS = 400,      /* 255 bytes at CR 4/5 need 378 */
};
typedef struct {
    uint16_t half_mhz;          /* centre of the LoRa channel, in 0.5 MHz: 4879 = 2439.5 MHz */
    uint8_t sync;               /* 0x12 private, 0x34 public */
    uint8_t invert;             /* 1 = inverted IQ */
    int8_t dbm;                 /* transmit power, -4 to 10 */
    uint8_t gain;               /* receive gain, 0 to 7, 3 dB each */
} air_t;
typedef struct {
    air_t air;
    uint16_t count;
    uint8_t symbols[AIR_MAX_SYMBOLS];
} frame_t;
