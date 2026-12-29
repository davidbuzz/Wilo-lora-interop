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
    uint32_t hops, hop_worst, hop_errors;       /* retunes on time by hop_t or plan_t; the longest in us */
    uint32_t missed;                            /* slots without a plan, or too late to send */
    uint32_t received, load, back;              /* slots listened in; longest reload of the tones, and from
                                                 * the end of listening until ready to send, us */
    uint32_t answers, no_answer;                /* answer_t: sent, or too late */
    int32_t spare;                              /* us left before the last answer */
} health_t;
typedef struct {                /* one retune to come. Samples count as 1 us: number * 256 + place */
    uint32_t at;
    uint32_t half_mhz;
    uint32_t check;             /* at ^ half_mhz ^ HOP_CHECK, as it is read while the Pico writes */
} hop_t;
enum { HOP_CHECK = 0x5a3c9617 };

/* One packet to send while following: the Pico writes the pieces to the start of `pieces`, then this.
 * from, at: times as in hop_t, when to stop listening and when the packet begins. */
typedef struct {
    uint32_t from, at, count;
    uint32_t mhz;               /* carrier */
    uint32_t check;             /* answer_check() */
} answer_t;
static inline uint32_t answer_check(const answer_t *a) {
    return a->from ^ a->at << 1 ^ a->count << 16 ^ a->mhz ^ 0x71c3a95e;
}

/* Sending by a plan, in slots (tests 9 and 11); plan_start() sets their length and the pieces in a packet. The Pico writes the pieces of a slot, then its plan. */
enum { PLAN_SLOTS = 4, PLAN_PIECES = 5872, PLAN_CHECK = 0x3c965a17 };
enum { PLAN_NOTHING, PLAN_SEND, PLAN_RECEIVE };
typedef struct {
    uint32_t slot;
    uint16_t mhz;               /* carrier. Receiving: the channel is 0.5 MHz above */
    uint8_t what, led;
    uint32_t check;             /* plan_check(), as it is read while the Pico writes */
} plan_t;
static inline uint32_t plan_check(const plan_t *p) {
    return p->slot ^ (uint32_t)p->mhz << 16 ^ p->what << 8 ^ p->led ^ PLAN_CHECK;
}
