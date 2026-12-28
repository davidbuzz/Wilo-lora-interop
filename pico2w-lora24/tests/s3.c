/* SPDX-License-Identifier: GPL-3.0-or-later. The ESP32-S3's own transmitter and receiver, to compare with */
#include <stdlib.h>
#include <string.h>
#include "lora_rx.h"
#include "lora_wave.h"
static uint8_t text[256];
static int heard;
unsigned s3_tx(const uint8_t *data, unsigned n, unsigned cr, unsigned invert, uint32_t *to) {
    static uint8_t s[LORA7_MAX_SYMBOLS];
    static uint8_t mem[LORA_WAVE_BYTES] __attribute__((aligned(16)));
    lora_phy_bandwidth(812), lora_phy.sync = 0x12, lora_phy.invert = invert, lora_trig_init();
    size_t c = lora7_encode(data, n, cr, true, s, sizeof s);
    uint32_t total = lora_wave_build(mem, s, c);
    lora_wave_render(to, 0, total & ~7u);
    return total & ~7u;
}
static void got(const uint8_t *d, const lora7_header_t *h, const lora_rx_info_t *i) {
    (void)i, text[0] = h->length, memcpy(text + 1, d, h->length), heard++;
}
int s3_rx(const int16_t *iq, unsigned n, unsigned invert, uint8_t *out) {      /* 4 MS/s, channel at +500 kHz */
    heard = 0;
    lora_phy_bandwidth(812), lora_phy.sync = 0x12, lora_phy.invert = invert;
    lora_rx_start(got);
    for (; n >= 32; n -= 32, iq += 64) lora_rx_block((const modem_iq_t *)iq, 32);
    memcpy(out, text, 256);
    return heard;
}
