#pragma once
#include <stdint.h>
#include "lora_air.h"
enum { SAMPLES = 256 };
typedef struct {                /* 256 us at 1 MS/s, the channel at 0 Hz */
    uint32_t number;
    uint8_t iq[2 * SAMPLES];    /* I, Q, I, Q ...; 127.5 = 0 */
} block_t;
typedef struct {
    uint32_t blocks, late, lost, behind;        /* receiving: see chip.c */
    uint32_t frames, pieces, tx_late, tx_worst; /* sending: pieces named late, the latest in CPU cycles */
    uint32_t hops, hop_worst, hop_errors;       /* retunes on time by hop_t; the longest in us */
} health_t;
typedef struct {                /* one retune to come. Samples count as 1 us: number * 256 + place */
    uint32_t at;
    uint32_t half_mhz;
    uint32_t check;             /* at ^ half_mhz ^ HOP_CHECK, as it is read while the Pico writes */
} hop_t;
enum { HOP_CHECK = 0x5a3c9617 };
