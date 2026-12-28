/* SPDX-License-Identifier: GPL-3.0-or-later
 * Runs on the CYW43439's own Wi-Fi CPU at 160 MHz, in place of the Wi-Fi firmware.
 *
 * Receiving: the radio fills a ring of 8192 samples at 40 MS/s. The CPU takes every 10th, turns the
 * channel's middle to 0 Hz, adds up fours and passes 1 MS/s on to the Pico without a gap. This part
 * is from cyw43-fun's sdr example (MIT, see LICENSE.cyw43-fun), changed for channels on a half MHz.
 * Sending: the same memory holds tones, and the CPU names the next 1 us piece of them, see tones.h.
 * The way of joining pieces is from cyw43-fun's modules/ieee802154. */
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
static uint32_t at, number, part;
static bool on, going, half;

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
    on = going = false;
    half = half_mhz & 1;
    int e = cyw_radio_tune(half ? half_mhz / 2 : half_mhz / 2 - 1);
    if (e < 0)
        return e;
    cyw_radio_gain_narrow(gain);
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

void cyw_loop(void) {
    static block_t b;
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
        at = end;
        if (++part == SAMPLES / PART) {
            part = 0;
            b.number = number++;
            health.blocks++;
            if (!cyw_push(blocks, &b))
                health.lost++;
        }
    }
}

/* ---- sending ---------------------------------------------------------------------------------- */
static uint32_t words[8192];
static uint16_t piece[MAX_PIECES + 1];

/* Sends one frame. Returns the microseconds on air, or an error below 0. After it, listen() again. */
CYW_CALL(int, send, const frame_t *f) {
    static unsigned made;
    on = false;
    if (f->count > AIR_MAX_SYMBOLS)
        return CYW_E_BAND;
    unsigned offset = tones_offset(f->air.half_mhz), n = tones_pieces(piece, MAX_PIECES, f);
    if (!n)
        return CYW_E_BAND;
    if (made != offset)
        tones_make(words, offset, CYW_RADIO_FULL), made = offset;
    piece[n] = piece[n - 1] ^ TONE_WORDS;       /* the other copy of the last tone, cut short below */
    int e = cyw_radio_tune((f->air.half_mhz - offset) / 2);
    if (e < 0)
        return e;
    cyw_pin_out(CYW_LED, true);         /* main.c switches it off */
    cyw_radio_power(f->air.dbm);
    cyw_radio_play_load(0, 8192, words);
    uint32_t was = cyw_lock(), late = 0, worst = 0;
    e = cyw_radio_play_on(piece[0], piece[0] + PIECE - 1);
    if (e == CYW_OK) {
        cyw_wait_us(20);                        /* the amplifier settles */
        uint32_t t = cyw_cycles() + US / 4;
        cyw_radio_play_start();
        for (uint32_t i = 0; i < n; i++, t += US) {     /* a quarter into piece i: what follows it */
            uint32_t last = piece[i] + PIECE - 1, next = piece[i + 1];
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
        cyw_radio_play_off();
    }
    cyw_unlock(was);
    health.frames++;
    health.pieces += n;
    health.tx_late += late;
    if (worst > health.tx_worst)
        health.tx_worst = worst;
    return e == CYW_OK ? (int)n : e;
}
