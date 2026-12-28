/* SPDX-License-Identifier: GPL-3.0-or-later
 * A LoRa frame out of 1 us pieces of stored tones.
 *
 * The chip's sample memory holds 205 us at 40 MS/s, and a frame is 10 ms or more. So the memory holds
 * 32 tones across the channel. Every microsecond a piece of 40 samples is played: the tone is the
 * chirp's mean frequency in that microsecond, and where in the tone the piece starts sets its phase.
 * The idea is from waybeam-sdr's notes on its ExpressLRS transmitter; this code is new. */
#pragma once
#include "lora_air.h"
enum {
    TONES = 32,
    TONE_WORDS = 128,           /* one copy; each tone is stored twice */
    PIECE = 40,
    TONE_STARTS = TONE_WORDS - PIECE + 1,
    PHASES = 128,
    MAX_PIECES = ((AIR_PREAMBLE + 2 + AIR_MAX_SYMBOLS) * AIR_SYMBOL + 9 * AIR_SYMBOL / 4) / AIR_US + 3,
};
/* The carrier lies this far below the channel, in 0.5 MHz: 3.5 or 3 MHz. Always a whole MHz. */
static inline unsigned tones_offset(unsigned half_mhz) { return half_mhz & 1 ? 7 : 6; }
/* Fills the sample memory's 8192 words, packed as cyw_radio_word(), and the table of starts. */
void tones_make(uint32_t *words, unsigned offset, int amplitude);
/* Writes the first word of each piece; returns their number, 0 if it is too much. */
unsigned tones_pieces(uint16_t *to, unsigned most, const frame_t *frame);
