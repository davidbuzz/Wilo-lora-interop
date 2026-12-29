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
    TONE_WORDS = 128,           /* one copy, at most; each tone is stored twice */
    PIECE = 40,
    TONE_STARTS = TONE_WORDS - PIECE + 1,
    PHASES = 128,
    MAX_PIECES = ((AIR_PREAMBLE + 2 + AIR_MAX_SYMBOLS) * AIR_SYMBOL + 9 * AIR_SYMBOL / 4) / AIR_US + 3,
};
/* The channel lies this far above the carrier, in 0.1 MHz. The carrier is always a whole MHz: 3.5 or
 * 3 MHz below, or for ExpressLRS's 2400.4 + k MHz 2.6 above, as it may not go below 2400. */
static inline int tones_offset(unsigned half_mhz) { return half_mhz & 1 ? 35 : 30; }
enum { TONES_ELRS = -26 };
/* Length of a copy now: TONE_WORDS at first. Set it before tones_make(). TONES_SHORT loads in half the time, for
 * answers, but has fewer places to start from and so coarser phases. */
extern unsigned tone_words;
enum { TONES_SHORT = 64 };
/* Fills the sample memory's 2 * TONES * tone_words words, packed as cyw_radio_word(), and the table of starts. */
void tones_make(uint32_t *words, int offset, int amplitude);
/* Another spreading factor, 5 to 7, preamble and number of up-chirps between the down-chirps and the payload,
 * and what those carry. At first 7, AIR_PREAMBLE and none. */
void tones_spread(unsigned sf, unsigned preamble, unsigned extra, unsigned value);
/* Writes the first word of each piece; returns their number, 0 if it is too much. */
unsigned tones_pieces(uint16_t *to, unsigned most, const frame_t *frame, int offset);
/* The same for the settings at the start, but leaves out the first TONES_HEAD: preamble and sync word, 16.25 symbols or 2560 us exactly.
 * They are the same for every frame with this sync word, IQ and offset. */
enum { TONES_HEAD = 2560 };
unsigned tones_pieces_after(uint16_t *to, unsigned most, const frame_t *frame, int offset);
