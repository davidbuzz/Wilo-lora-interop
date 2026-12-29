/* SPDX-License-Identifier: GPL-3.0-or-later
 * Runs on the CYW43439's own Wi-Fi CPU at 160 MHz, in place of the Wi-Fi firmware.
 *
 * Receiving: the radio fills a ring of 8192 samples at 40 MS/s. The CPU takes every 10th, turns the
 * channel's middle to 0 Hz, adds up fours and passes 1 MS/s on to the Pico without a gap. This part
 * is from cyw43-fun's sdr example (MIT, see LICENSE.cyw43-fun), changed for channels on a half MHz.
 * Sending: the same memory holds tones, and the CPU names the next 1 us piece of them, see tones.h.
 * The way of joining pieces is from cyw43-fun's modules/ieee802154. */
#include <stddef.h>
#include "cyw_radio.h"
#include "block.h"
#include "tones.h"

enum {
    RING = CYW_RADIO_RING,
    PART = 64,                  /* results at a time */
    LONG = PART * 4 * 10,       /* samples of the ring for them, 64 us */
    TOO_LATE = RING - 2 * LONG,
    US = 160,                   /* CPU cycles, see cyw_wifi_set_mhz() in main.c */
};

CYW_SHARED(health_t, health);

CYW_CALL(int, start) {
    return cyw_radio_start();
}

/* The board's green LED hangs on this chip, not on the RP2350 */
CYW_CALL(void, led, bool on) {
    cyw_pin_out(CYW_LED, on);
}

/* ---- receiving -------------------------------------------------------------------------------- */
CYW_QUEUE(block_t, blocks, 48);
CYW_SHARED(hop_t, hop);
static uint32_t at, number, part, hopped;
static bool on, going, half, planned;
static uint32_t gain_now, here;         /* the last settings of the receiver; here: half MHz */

#define NEXT()                                                                                     \
    do {                                                                                           \
        w = REG32(MAC_SAMPLE_DATA);     /* asks for the next one first: it comes meanwhile */      \
        from = (from + STEP) & BYTES;                                                              \
        REG32(MAC_SAMPLE_ADDR) = from;                                                             \
    } while (0)
#define I cyw_radio_i40(w)
#define Q cyw_radio_q40(w)
#define PUT(i, q)                                                                                  \
    do {                                                                                           \
        int a = (i) >> 3, b = (q) >> 3;                                                            \
        __asm("ssat %0, #8, %0" : "+r"(a));                                                        \
        __asm("ssat %0, #8, %0" : "+r"(b));                                                        \
        to[0] = a ^ 0x80, to[1] = b ^ 0x80;                                                        \
        to += 2;                                                                                   \
    } while (0)
enum { BYTES = 4 * RING - 1, STEP = 4 * 10 };

/* The channel is 1 MHz above the oscillator: a quarter turn back per sample */
__attribute__((noinline)) static void down_whole(uint32_t from, uint8_t *to) {
    from = from * 4 & BYTES;
    REG32(MAC_SAMPLE_ADDR) = from;
    uint32_t w;
    for (uint8_t *end = to + 2 * PART; to < end;) {
        int i, q;
        NEXT();
        i = I, q = Q;
        NEXT();
        i += Q, q -= I;
        NEXT();
        i -= I, q -= Q;
        NEXT();
        i -= Q, q += I;
        PUT(i, q);
    }
}

/* 0.5 MHz above: an eighth per sample, so every second sum of four has the other sign */
__attribute__((noinline)) static void down_half(uint32_t from, uint8_t *to) {
    from = from * 4 & BYTES;
    REG32(MAC_SAMPLE_ADDR) = from;
    uint32_t w;
#define FOUR()                                                                                     \
    NEXT();                                                                                        \
    i = I, q = Q;                                                                                  \
    NEXT();                                                                                        \
    x = I + Q, y = Q - I;                                                                          \
    NEXT();                                                                                        \
    i += Q, q -= I;                                                                                \
    NEXT();                                                                                        \
    x += Q - I, y -= Q + I;                                                                        \
    i += x * 181 >> 8, q += y * 181 >> 8
    for (uint8_t *end = to + 2 * PART; to < end;) {
        int i, q, x, y;
        FOUR();
        PUT(i, q);
        FOUR();
        PUT(-i, -q);
    }
}

CYW_CALL(int, listen, uint32_t half_mhz, uint32_t gain) {
    on = going = planned = false;
    here = half_mhz, half = half_mhz & 1;
    int e = cyw_radio_tune(half ? half_mhz / 2 : half_mhz / 2 - 1);
    if (e < 0)
        return e;
    cyw_radio_gain_narrow(gain_now = gain);
    cyw_radio_listen();
    cyw_radio_zero();
    cyw_wait_us(250);           /* the ring is full */
    on = true;
    return CYW_OK;
}

CYW_CALL(void, stop) {
    on = false;
    cyw_radio_capture_stop();
}

static block_t b;

static void part_done(void) {
    at = (at + LONG) % RING;
    if (++part < SAMPLES / PART)
        return;
    part = 0;
    b.number = number++;
    health.blocks++;
    if (!cyw_push(blocks, &b))
        health.lost++;
}

/* Retunes when the time in `hop` has come. The ring turns over once or more meanwhile. The clock of
 * the CPU tells how often, and the parts that are gone go to the Pico as silence: its count of
 * samples stays the time. */
static void hop_check(void) {
    hop_t h = hop;
    if (h.check != (h.at ^ h.half_mhz ^ HOP_CHECK) || h.at == hopped ||
        (int32_t)(number * SAMPLES + part * PART - h.at) < 0)
        return;
    hopped = h.at, here = h.half_mhz;
    uint32_t t = cyw_cycles(), from = cyw_radio_newest();
    half = h.half_mhz & 1;
    if (cyw_radio_tune(half ? h.half_mhz / 2 : h.half_mhz / 2 - 1) < 0)
        health.hop_errors++;
    cyw_wait_us(10);
    t = cyw_cycles() - t;
    uint32_t to = cyw_radio_newest(), gone = t / (US / 40);     /* samples, almost */
    gone += (int32_t)((((to - from) - gone + RING / 2) % RING)) - RING / 2;
    health.hops++;
    if (t / US > health.hop_worst)
        health.hop_worst = t / US;
    uint32_t ahead = (from - at) % RING + gone;                 /* from our place to the newest */
    for (uint32_t k = ahead / LONG; k; k--) {
        memset(b.iq + 2 * PART * part, 0x80, 2 * PART);
        part_done();
    }
}

static void plan_slot(void);
static void answer_now(void);

void cyw_loop(void) {
    if (planned)
        plan_slot();
    if (!on)
        return;
    if (!going) {               /* from the newest sample on, and at an even place for down_half() */
        at = (cyw_radio_newest() - 20) % RING;
        number += 1000;         /* so the Pico sees the gap */
        part = 0;
        going = true;
    }
    for (int i = 0; i < 16; i++) {      /* 1 ms, then calls get their turn */
        uint32_t end = (at + LONG) % RING, behind;
        do
            behind = (cyw_radio_newest() - end - 4) % RING;
        while (behind >= RING - LONG - 8);      /* not there yet */
        if (behind > health.behind)
            health.behind = behind;
        if (behind > TOO_LATE) {
            health.late++;
            going = false;
            return;
        }
        (half ? down_half : down_whole)(at, b.iq + 2 * PART * part);
        part_done();
        answer_now();
        hop_check();
    }
}

/* ---- sending ---------------------------------------------------------------------------------- */
static uint32_t words[8192];
static uint16_t piece[MAX_PIECES + 1];
static int made;                /* the offset the tones in `words` are for */

/* Plays n pieces; p[n] is a last one, cut short. start: the CPU cycle of the first sample, or NULL for
 * now. Returns CYW_OK, or an error if nothing was sent. */
static int play(const uint16_t *p, uint32_t n, const uint32_t *start) {
    uint32_t was = cyw_lock(), late = 0, worst = 0;
    int e = cyw_radio_play_on(p[0], p[0] + PIECE - 1);
    if (e == CYW_OK) {
        uint32_t t = start ? *start : cyw_cycles() + 20 * US;   /* the amplifier settles */
        if ((int32_t)(cyw_cycles() - t) > 0)
            e = CYW_E_BUSY;
        else {
            while ((int32_t)(cyw_cycles() - t) < 0) {
            }
            t += US / 4;
            cyw_radio_play_start();
            for (uint32_t i = 0; i < n; i++, t += US) { /* a quarter into piece i: what follows it */
                uint32_t last = p[i] + PIECE - 1, next = p[i + 1];
                int32_t d = cyw_cycles() - t;
                if (d > (int32_t)worst)
                    worst = d;
                if (d > US / 2)
                    late++;
                while (d < 0)
                    d = cyw_cycles() - t;
                cyw_radio_play_next(last, next);
            }
            while ((int32_t)(cyw_cycles() - (t - US / 4)) < 0) {
            }
        }
        cyw_radio_play_off();
    }
    cyw_unlock(was);
    if (e != CYW_OK)
        return e;
    health.frames++;
    health.pieces += n;
    health.tx_late += late;
    if (worst > health.tx_worst)
        health.tx_worst = worst;
    return CYW_OK;
}

static void tones_load(int offset) {
    if (made != offset)
        tones_make(words, offset, CYW_RADIO_FULL), made = offset;
    cyw_radio_play_load(0, 8192, words);
}

/* Sends one frame. Returns the microseconds on air, or an error below 0. After it, listen() again. */
CYW_CALL(int, send, const frame_t *f) {
    on = planned = false;
    if (f->count > AIR_MAX_SYMBOLS)
        return CYW_E_BAND;
    int offset = tones_offset(f->air.half_mhz);
    if (made != offset)         /* the table of starts comes with them */
        tones_make(words, offset, CYW_RADIO_FULL), made = offset;
    unsigned n = tones_pieces(piece, MAX_PIECES, f, offset);
    if (!n)
        return CYW_E_BAND;
    piece[n] = piece[n - 1] ^ TONE_WORDS;       /* the other copy of the last tone, cut short */
    int e = cyw_radio_tune((5 * f->air.half_mhz - offset) / 10);
    if (e < 0)
        return e;
    cyw_pin_out(CYW_LED, true);         /* main.c switches it off */
    cyw_radio_power(f->air.dbm);
    tones_load(offset);
    e = play(piece, n, NULL);
    return e == CYW_OK ? (int)n : e;
}

/* ---- sending by a plan ------------------------------------------------------------------------ */
CYW_SHARED(uint16_t, pieces[PLAN_SLOTS * PLAN_PIECES]);
CYW_SHARED(plan_t, plan[PLAN_SLOTS]);
CYW_SHARED(uint32_t, playing) = ~0u;    /* the slot in work */
static uint32_t slot_start, planned_mhz, slot_us, slot_pieces;
static int planned_dbm, planned_gain;

CYW_CALL(int, plan_start, int dbm, uint32_t gain, uint32_t period, uint32_t count) {
    on = planned = false;
    slot_us = period, slot_pieces = count;
    if (cyw_radio_tune(2441) < 0)
        return CYW_E_TUNE;
    cyw_radio_gain_narrow(planned_gain = gain);
    cyw_radio_listen();
    cyw_radio_zero();
    cyw_radio_capture_stop();
    tones_load(TONES_ELRS);
    planned_dbm = dbm, planned_mhz = 0, playing = ~0u;
    slot_start = cyw_cycles() + 50000 * US;     /* the Pico fills the first slots */
    planned = true;
    return CYW_OK;
}

static uint32_t back_from;      /* listening ended then */

static void plan_tune(uint32_t mhz) {
    if (mhz == planned_mhz)
        return;
    uint32_t t = cyw_cycles();
    planned_mhz = mhz;
    if (cyw_radio_tune(mhz) < 0)
        health.hop_errors++, planned_mhz = 0;
    t = (cyw_cycles() - t) / US;
    health.hops++;
    if (t > health.hop_worst)
        health.hop_worst = t;
}

/* The tones into the sample memory again, after listening */
static void tones_back(void) {
    uint32_t t = cyw_cycles();
    REG32(MAC_SAMPLE_ADDR) = 0;
    for (const uint32_t *w = words; w < words + 2 * TONES * tone_words; w += 8) {
        uint32_t c = w[0], d = w[1], e = w[2], f = w[3];
        REG32(MAC_SAMPLE_DATA) = c, REG32(MAC_SAMPLE_DATA) = d, REG32(MAC_SAMPLE_DATA) = e, REG32(MAC_SAMPLE_DATA) = f;
        c = w[4], d = w[5], e = w[6], f = w[7];
        REG32(MAC_SAMPLE_DATA) = c, REG32(MAC_SAMPLE_DATA) = d, REG32(MAC_SAMPLE_DATA) = e, REG32(MAC_SAMPLE_DATA) = f;
    }
    t = (cyw_cycles() - t) / US;
    if (t > health.load)
        health.load = t;
}

/* Listens from now to the end of the slot's packet, then puts the tones back */
static void plan_receive(uint32_t mhz, uint32_t start) {
    plan_tune(mhz);
    cyw_radio_gain_narrow(planned_gain);
    cyw_radio_listen();
    cyw_wait_us(5);
    half = true;
    at = (cyw_radio_newest() - 20) % RING;
    number += 1000;             /* so the Pico sees the gap */
    part = 0;
    while ((int32_t)(cyw_cycles() - (start + (slot_pieces + 10) * US)) < 0) {
        while ((cyw_radio_newest() - (at + LONG) - 4) % RING >= RING - LONG - 8) {
        }
        down_half(at, b.iq + 2 * PART * part);
        part_done();
    }
    back_from = cyw_cycles();
    cyw_radio_capture_stop();
    for (int k = SAMPLES / PART + (SAMPLES / PART - part) % (SAMPLES / PART); k; k--) { /* push the end through */
        memset(b.iq + 2 * PART * part, 0x80, 2 * PART);
        part_done();
    }
    tones_back();
    health.received++;
}

static void plan_slot(void) {
    uint32_t s = playing + 1, start = slot_start;
    plan_t p;
    bool good;
    do {
        p = plan[s % PLAN_SLOTS];
        good = p.slot == s && p.check == plan_check(&p);
    } while (!good && (int32_t)(cyw_cycles() - (start - 250 * US)) < 0);
    playing = s;
    slot_start = start + slot_us * US;
    if (!good) {
        health.missed++;
        return;
    }
    if (p.what == PLAN_RECEIVE)
        plan_receive(p.mhz, start);
    if (p.what == PLAN_SEND) {
        plan_tune(p.mhz);
        cyw_radio_power(planned_dbm);
        if (back_from) {
            uint32_t t = (cyw_cycles() - back_from) / US;
            if (t > health.back)
                health.back = t;
            back_from = 0;
        }
        while ((int32_t)(cyw_cycles() - (start - 45 * US)) < 0) {
        }
        uint16_t *q = pieces + s % PLAN_SLOTS * PLAN_PIECES;
        if (play(q, slot_pieces, &start) != CYW_OK)
            health.missed++;
    }
    cyw_pin_out(CYW_LED, p.led);
}

/* ---- answering while following ---------------------------------------------------------------- */
CYW_SHARED(answer_t, answer);
static uint32_t answered;

/* Once, before answers and while not listening: makes short tones, as there is no time for more between packets */
CYW_CALL(void, answers_on) {
    tone_words = TONES_SHORT;
    tones_make(words, TONES_ELRS, CYW_RADIO_FULL), made = TONES_ELRS;
}

/* Stops listening when the time in `answer` has come, sends, and listens again. As in hop_check(), the time
 * meanwhile goes to the Pico as silence. A retune due meanwhile is done on the way back. */
static void answer_now(void) {
    answer_t a = answer;
    uint32_t t = number * SAMPLES + part * PART;        /* time of the sample at `at` */
    if (a.check != answer_check(&a) || a.at == answered || (int32_t)(t - a.from) < 0)
        return;
    answered = a.at;
    if ((int32_t)(a.at - t) < 400 || a.count > PLAN_PIECES - 1) {
        health.no_answer++;
        health.spare = (int32_t)(a.at - t);
        return;
    }
    uint32_t zero = cyw_cycles() - (cyw_radio_newest() - at) % RING * (US / 40), start = zero + (a.at - t) * US;
    cyw_radio_capture_stop();
    int e = cyw_radio_tune(a.mhz);
    if (e < 0)
        health.hop_errors++;
    else {
        cyw_radio_power(-4);            /* the lowest */
        tones_back();
        health.spare = (int32_t)(start - cyw_cycles()) / US;
        while ((int32_t)(cyw_cycles() - (start - 45 * US)) < 0) {
        }
        e = play(pieces, a.count, &start);
    }
    if (e == CYW_OK)
        health.answers++;
    else
        health.no_answer++;
    hop_t h = hop;
    if (h.check == (h.at ^ h.half_mhz ^ HOP_CHECK) && (int32_t)(t + (cyw_cycles() - zero) / US + 100 - h.at) >= 0)
        hopped = h.at, here = h.half_mhz;
    half = here & 1;
    if (cyw_radio_tune(half ? here / 2 : here / 2 - 1) < 0)
        health.hop_errors++;
    cyw_radio_gain_narrow(gain_now);
    cyw_radio_listen();
    uint32_t k = ((cyw_cycles() - zero) / US + 150) / PART + 1, then = zero + k * PART * US;
    for (; k; k--) {
        memset(b.iq + 2 * PART * part, 0x80, 2 * PART);
        part_done();
    }
    while ((int32_t)(cyw_cycles() - then) < 0) {
    }
    at = (cyw_radio_newest() - (cyw_cycles() - then) / (US / 40)) % RING;
}
