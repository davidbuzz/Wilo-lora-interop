/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lora_codec.h"
typedef struct {
    uint16_t quality;           /* share of the power in the payload's peaks, 0 to 1000 */
    int32_t cfo;                /* sender minus receiver, Hz */
} in_info_t;
typedef struct {
    uint32_t chips, syncs, headers, packets, header_fail, crc_fail, gaps;
    int32_t cfo;
} in_stats_t;
typedef void (*in_packet_fn)(const uint8_t *data, const lora7_header_t *, const in_info_t *);
/* SF7 receiver for 1 MS/s, 8 bits I, 8 bits Q (127.5 = 0), the channel at 0 Hz. */
void in_start(in_packet_fn, uint8_t sync, bool invert);
/* After in_start(): frames without a header, this many symbols. They go to the callback as they
 * are, the count in h->length. offset: how much of the CFO is known tuning, Hz. 0 = normal frames. */
void in_fixed(unsigned symbols, int32_t offset);
/* After in_start(): another spreading factor, 6 or 7, and up-chirps between the down-chirps and the payload */
void in_spread(int sf, unsigned extra);
void in_gap(void);              /* samples are missing: look for a preamble again */
void in_samples(const uint8_t *iq, unsigned count);
extern in_stats_t in_stats;
extern int in_place;            /* in the callback: where in this in_samples() the frame ended */
