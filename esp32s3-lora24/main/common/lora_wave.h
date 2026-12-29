/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include "lora_phy.h"
/* A frame is a list of straight runs through one of two 40 MS/s chirp tables.
 * Every run starts on a multiple of 8 samples and of 4 table words, as the
 * vector renderer needs. Rotations keep the phase continuous across runs. */
typedef struct {uint32_t start;uint16_t index,table;uint32_t rotate;} lora_run_t;
#define LORA_WAVE_TABLE 6320u      /* longest symbol (812.5 kHz) plus margin */
#define LORA_WAVE_RUNS 1230u
#define LORA_WAVE_BYTES (2u*4u*LORA_WAVE_TABLE+sizeof(lora_run_t)*LORA_WAVE_RUNS)
/* memory: 16-byte aligned, LORA_WAVE_BYTES. Returns samples in the frame, 0 on error. */
uint32_t lora_wave_build(void *memory,const uint8_t *symbols,unsigned count);
/* Repeat the frame `repeats` times with `gap` silent samples after each. */
void lora_wave_schedule(unsigned repeats,uint32_t gap);
/* Render samples [offset, offset+words). Both must be multiples of 8. */
void lora_wave_render(uint32_t *dst,uint32_t offset,uint32_t words);
/* An endless signal with a frame in each slot of `period` samples, a multiple of 8.
 * memory: 16-byte aligned, LORA_STREAM_BYTES. offset_hz: centre above the LO. */
#define LORA_STREAM_SLOTS 8u
#define LORA_STREAM_RUNS 84u        /* 12 + 2 + 3 and 32 symbols, two runs each */
#define LORA_STREAM_BYTES (2u*4u*LORA_WAVE_TABLE+LORA_STREAM_SLOTS*(8u+sizeof(lora_run_t)*LORA_STREAM_RUNS))
/* Before lora_stream_start: another spreading factor, 6 or 7, with this many preamble up-chirps and `extra` ones between
 * the down-chirps and the payload. */
void lora_wave_spread(unsigned sf,unsigned preamble,unsigned extra);
bool lora_stream_start(void *memory,uint32_t offset_hz,uint32_t period);
/* Sets slot `slot`; count 0 is silence. Not for a slot that may be playing. */
bool lora_stream_put(uint32_t slot,const uint8_t *symbols,unsigned count);
void lora_stream_render(uint32_t *dst,uint32_t slot,uint32_t at,uint32_t words);
uint32_t lora_stream_missed(void);  /* slots that were not set in time */
