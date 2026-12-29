/* SPDX-License-Identifier: GPL-3.0-or-later. The code of the Pico and its chip as a library for test_host.py */
#include <string.h>
#include "tones.h"
#include "lora_in.h"
#include "elrs_codec.h"
#include "elrs_link.h"
#include "elrs_send.h"
static uint32_t words[8192];
static uint16_t pieces[MAX_PIECES];
static int heard, last_cfo, last_quality;
static uint8_t text[4096];
static unsigned play(unsigned count, int16_t *iq) {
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
/* An ExpressLRS packet, carrier 2.6 MHz above the channel. head: the pieces that must not depend on p */
unsigned host_elrs_tx(const uint8_t *p, unsigned invert, int16_t *iq, uint16_t *head) {
    static frame_t f;
    f.air = (air_t){0, 0x12, invert, 0, 0};
    f.count = elrs_symbols(8);
    elrs_encode(p, 8, f.symbols);
    tones_make(words, TONES_ELRS, 950);
    unsigned count = tones_pieces(pieces, MAX_PIECES, &f, TONES_ELRS);
    memcpy(head, pieces, 2 * TONES_HEAD);
    static uint16_t after[MAX_PIECES];
    memcpy(after, pieces, 2 * TONES_HEAD);
    if (tones_pieces_after(after, MAX_PIECES, &f, TONES_ELRS) != count || memcmp(after, pieces, 2 * count))
        return 0;
    return play(count, iq);
}
unsigned host_tx(const uint8_t *data, unsigned n, unsigned cr, unsigned half_mhz, unsigned sync, unsigned invert, int16_t *iq) {
    static frame_t f;
    f.air = (air_t){half_mhz, sync, invert, 0, 0};
    f.count = lora7_encode(data, n, cr, true, f.symbols, sizeof f.symbols);
    tones_make(words, tones_offset(half_mhz), 950);
    unsigned count = tones_pieces(pieces, MAX_PIECES, &f, tones_offset(half_mhz));
    return play(count, iq);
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
static void got_elrs(const uint8_t *d, const lora7_header_t *h, const in_info_t *i) {
    (void)h, elrs_decode(d, 8, text), heard++, last_cfo = i->cfo, last_quality = i->quality;
}
int host_elrs_rx(const uint8_t *iq, unsigned n, unsigned invert, uint8_t *out, int *info) {
    heard = 0;
    in_start(got_elrs, 0x12, invert);
    in_fixed(elrs_symbols(8), 0);
    in_samples(iq, n);
    memcpy(out, text, 8), info[0] = last_cfo, info[1] = last_quality;
    return heard;
}
