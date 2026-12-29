/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "tones.h"
#include <math.h>

static uint8_t start_of[TONES][PHASES];
unsigned tone_words = TONE_WORDS;
/* Turns per sample * 2^32 of tone k. The tones are the middles of 32 equal parts of the channel. */
static uint32_t tone_step(unsigned k, int offset) {
    /* MHz = offset/10 + 0.8125*(2k-31)/64, over 40 */
    int64_t num = (int64_t)offset * 64 * 1000 + (int64_t)8125 * (2 * (int)k - 31);
    return (uint32_t)(num * (1ll << 32) / ((int64_t)64 * 10000 * 40));
}

void tones_make(uint32_t *words, int offset, int amplitude) {
    static int16_t wave[1024];
    for (int i = 0; i < 1024; i++)
        wave[i] = lroundf(amplitude * cosf(i * 6.28318531f / 1024));
    for (unsigned k = 0; k < TONES; k++) {
        uint32_t step = tone_step(k, offset);
        for (unsigned i = 0; i < 2 * tone_words; i++) {
            uint32_t p = (step * (i % tone_words) + (1u << 21)) >> 22;
            int re = wave[p & 1023], im = wave[(p - 256) & 1023];
            words[k * 2 * tone_words + i] = (uint32_t)re << 16 | (im & 0xffff);
        }
        for (unsigned p = 0; p < PHASES; p++) {
            uint32_t best = ~0u;
            for (unsigned o = 0; o < tone_words - PIECE + 1; o++) {
                /* phase in the middle of the piece */
                int32_t d = step * o + step / 2 * (PIECE - 1) - p * (0x80000000u / (PHASES / 2));
                uint32_t e = d < 0 ? 0u - (uint32_t)d : (uint32_t)d;
                if (e < best)
                    best = e, start_of[k][p] = o;
            }
        }
    }
}

static unsigned spread = 7, preamble = AIR_PREAMBLE, extra_symbols, extra_value;
void tones_spread(unsigned sf, unsigned up, unsigned extra, unsigned value) {
    spread = sf, preamble = up, extra_symbols = extra, extra_value = value;
}

/* Phase of the up-chirp x units after its lower edge, 2^32 = a turn. It is a whole number of turns
 * at both ends, so every symbol starts and ends at phase 0 and the frame has no steps. */
static uint32_t chirp(uint32_t x) {
    return ((x * x) << (23 - spread)) - (x << 27);
}

unsigned tones_head(void) {
    return ((4 * (preamble + 2 + extra_symbols) + 9) * (AIR_CHIP << spread) / 4) / AIR_US;
}

/* n: the first piece to write. The one before is worked out too, for the phase at its end, and put back. */
static unsigned make(uint16_t *to, unsigned most, const frame_t *f, int offset, unsigned n) {
    const int64_t edge = 1744830464; /* 0.40625 turns in a microsecond: the edge of the channel */
    const uint32_t symbol = AIR_CHIP << spread, head = preamble + 2, body = head + 3 + extra_symbols;
    const uint32_t end = (head + extra_symbols + f->count) * symbol + 9 * symbol / 4;
    uint32_t before = 0;
    const uint16_t kept = n ? to[n - 1] : 0;
    const unsigned first = n;
    n -= n > 0;
    /* turns of the offset in half a microsecond, and in a whole one; 2^32 = a turn */
    const uint32_t step = (uint32_t)((int64_t)offset * (1ll << 32) / 10);
    uint32_t shift = (uint32_t)((int64_t)offset * (1ll << 32) / 20) + n * step;
    for (uint32_t t = n * AIR_US, k = 0, from = 0; t < end; n++) {
        if (n >= most)
            return 0;
        t += AIR_US;
        uint32_t phase = 0;
        if (t < end) {
            uint32_t length;
            while (length = k == head + 2 ? symbol / 4 : symbol, t >= from + length)
                from += length, k++;
            unsigned s = k < preamble    ? 0
                         : k == preamble ? (f->air.sync >> 4) * 8
                         : k == head - 1 ? (f->air.sync & 15) * 8
                         : k < head + 3  ? 0
                         : k < body      ? extra_value
                                         : f->symbols[k - body] & ((1u << spread) - 1);
            uint32_t x = s * AIR_CHIP;
            phase = chirp((x + t - from) % symbol) - chirp(x);
            if ((k >= head && k < head + 3) != (f->air.invert != 0))
                phase = 0u - phase;
        }
        int32_t turned = phase - before;
        int tone = (int)((turned + edge) * TONES / (2 * edge));
        tone = tone < 0 ? 0 : tone >= TONES ? TONES - 1 : tone;
        uint32_t middle = before + (uint32_t)(turned / 2) + shift;
        shift += step;
        unsigned p = (middle + 0x80000000u / PHASES) / (0x80000000u / (PHASES / 2)) % PHASES;
        /* The two copies in turn: a piece with the last word of the one before would be cut there */
        to[n] = (tone * 2 + (n & 1)) * tone_words + start_of[tone][p];
        before = phase;
    }
    if (first)
        to[first - 1] = kept;
    return n;
}

unsigned tones_pieces(uint16_t *to, unsigned most, const frame_t *f, int offset) {
    return make(to, most, f, offset, 0);
}

unsigned tones_pieces_after(uint16_t *to, unsigned most, const frame_t *f, int offset) {
    return make(to, most, f, offset, tones_head());
}
