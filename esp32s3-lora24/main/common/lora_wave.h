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
