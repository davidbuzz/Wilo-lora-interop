/* SPDX-License-Identifier: GPL-3.0-or-later. The code of the Pico and its chip as a library for test_host.py */
#include <string.h>
#include "tones.h"
#include "lora_in.h"
static uint32_t words[8192];
static uint16_t pieces[MAX_PIECES];
static int heard, last_cfo, last_quality;
static uint8_t text[4096];
unsigned host_tx(const uint8_t *data, unsigned n, unsigned cr, unsigned half_mhz, unsigned sync, unsigned invert, int16_t *iq) {
    static frame_t f;
    f.air = (air_t){half_mhz, sync, invert, 0, 0};
    f.count = lora7_encode(data, n, cr, true, f.symbols, sizeof f.symbols);
    tones_make(words, tones_offset(half_mhz), 950);
    unsigned count = tones_pieces(pieces, MAX_PIECES, &f);
    for (unsigned k = 0; k < count; k++) {
        if (k && pieces[k] <= pieces[k - 1] + PIECE - 1 && pieces[k - 1] + PIECE - 1 <= pieces[k] + PIECE - 1)
            return 0;   /* the player would cut it */
        for (unsigned i = 0; i < PIECE; i++) {
            uint32_t w = words[pieces[k] + i];
            *iq++ = (int16_t)(w >> 16), *iq++ = (int16_t)w;
        }
    }
    return count;
}
static void got(const uint8_t *d, const lora7_header_t *h, const in_info_t *i) {
    text[0] = h->length, memcpy(text + 1, d, h->length), heard++, last_cfo = i->cfo, last_quality = i->quality;
}
int host_rx(const uint8_t *iq, unsigned n, unsigned sync, unsigned invert, uint8_t *out, int *info) {
    heard = 0;
    in_start(got, sync, invert);
    in_samples(iq, n);
    memcpy(out, text, 256), info[0] = last_cfo, info[1] = last_quality;
    return heard;
}
