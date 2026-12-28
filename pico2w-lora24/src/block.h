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
} health_t;
