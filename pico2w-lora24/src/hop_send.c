/* SPDX-License-Identifier: GPL-3.0-or-later
 * Tests 9, 9a and 11: the Pico 2 W is an ExpressLRS 3.x transmitter, hopping over 80 channels, from power-up:
 * at 250, 500 and 150 Hz in turn, a minute each.
 * Bench use only: throttle down, disarmed, lowest power, made-up binding phrase "buzz-bench-test-6".
 * The Pico makes each packet's pieces up to three slots ahead; the Wi-Fi chip plays them on time.
 * One slot in 16 stays empty for the receiver's answer (9a). Core 1 decodes it: ExpressLRS link statistics. */
#include <stdio.h>
#include <string.h>
#include "hardware/clocks.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "cyw/host.h"
#include "block.h"
#include "lora_in.h"
#include "tones.h"
#include "elrs_codec.h"         /* these three from ../../esp32s3-lora24/main/common */
#include "elrs_link.h"
#include "elrs_send.h"
#include "radio.h"              /* made from chip.c */

static const uint8_t uid[4] = {0x39, 0x85, 0x57, 0x9d};
enum { FIRST = ELRS_PER_HOP * (4 * ELRS_PLACES - 1), DBM = -4, GAIN = 1 };        /* one hop before the sync channel */
static elrs_send_t sender;
static uint16_t made[PLAN_PIECES];
static const elrs_rate_t *volatile rate;
static uint32_t count_of;       /* pieces in a packet */
static bool head[PLAN_SLOTS];

/* ---- the answers. Core 0 takes the blocks from the chip, core 1 decodes them. ---- */
enum { IN = 64 };
static block_t in[IN];
static volatile uint32_t in_w, in_r, replies, reply_at, wrong, mended;
static volatile uint8_t reply[8];

static bool good(const uint8_t *p) { return (p[0] & 3) == 3 && elrs_checksum(p, 8, (uid[2] << 8 | uid[3]) ^ ELRS_VERSION, 0); }

static void on_reply(const uint8_t *symbols, const lora7_header_t *h, const in_info_t *info) {
    uint8_t p[8];
    /* At 500 Hz the end of an answer is often damaged, as there is no time to listen a little longer. It holds only
     * check bits: 6-bit words of 4/6 coding tell of a wrong bit but not which. So then the data as they are. */
    if (elrs_decode_sf(rate->sf, rate->symbols, symbols, 8, p) > 3 || !good(p)) {
        if (rate->sf == 5)
            elrs_decode_plain(rate->sf, rate->symbols, symbols, 8, p);
        if (rate->sf != 5 || !good(p)) {
            wrong++;
            return;
        }
        mended++;
    }
    for (int k = 0; k < 8; k++)
        reply[k] = p[k];
    reply_at = time_us_32();
    replies++;
}

static void __not_in_flash_func(receiver)(void) {
    in_start(on_reply, 0x12, ELRS_INVERT(uid));
    const elrs_rate_t *now = NULL;
    uint32_t number = 0;
    while (true) {
        if (now != rate) {
            now = rate;
            in_spread(now->sf, now->extra);
            in_fixed(now->symbols, -100000);
        }
        if (in_w == in_r) {
            tight_loop_contents();
            continue;
        }
        __dmb();
        const block_t *b = &in[in_r % IN];
        if (b->number != ++number)
            in_gap(), number = b->number;
        in_samples(b->iq, SAMPLES);
        __dmb();
        in_r++;
    }
}

static void take_blocks(void) {
    while (in_w - in_r < IN) {
        int k = radio_pop_blocks(&in[in_w % IN], 1);
        if (k <= 0)
            break;
        __dmb();
        in_w++;
    }
}

static bool answered(void) { return replies && time_us_32() - reply_at < 500000; }

/* ---- sending ---- */
static void make(uint32_t slot) {
    static frame_t f = {.air = {.sync = 0x12}};
    uint32_t count = FIRST + slot, at = slot % PLAN_SLOTS;
    uint8_t p[8];
    sender.stick[0] = count * 3 & 1023, sender.stick[1] = 1023 - (count & 1023);       /* ramps, to be checked */
    bool send = elrs_send_packet(&sender, count, p);
    plan_t plan = {.slot = slot, .what = send ? PLAN_SEND : PLAN_RECEIVE};
    plan.mhz = (send ? 2403 : 2400) + elrs_send_channel(&sender, count);
    /* Answered: on while the receiver's LED is green. Not answered: flickers */
    plan.led = answered() ? elrs_send_place(count) / 16 % 3 == 1 : slot >> 3 & 1;
    if (send) {
        f.air.invert = ELRS_INVERT(uid), f.count = rate->symbols;
        elrs_encode_sf(rate->sf, rate->symbols, p, 8, f.symbols);
        unsigned from = head[at] ? tones_head() : 0;
        unsigned n = (from ? tones_pieces_after : tones_pieces)(made, PLAN_PIECES - 1, &f, TONES_ELRS);
        hard_assert(n == count_of);
        made[n] = made[n - 1] ^ tone_words;
        cyw_check(radio_write_pieces(at * PLAN_PIECES + from, n + 1 - from, made + from));
        head[at] = true;        /* preamble and sync word are the same in every packet */
    }
    plan.check = plan_check(&plan);
    cyw_check(radio_write_plan(at, 1, &plan));
}

/* The hopping starts anew, as when the rate is changed on a real radio */
static void start(const elrs_rate_t *r) {
    static frame_t f = {.air = {.sync = 0x12}};
    int result = 0;
    rate = r;
    tones_spread(r->sf, r->preamble, r->extra, ELRS_EXTRA);
    f.count = r->symbols;
    count_of = tones_pieces(made, PLAN_PIECES - 1, &f, TONES_ELRS);
    memset(head, 0, sizeof head);
    elrs_send_start(&sender, uid, 4);
    sender.rate = r->index;
    cyw_check(radio_plan_start(DBM, GAIN, r->period, count_of, &result));
    cyw_check(result);
}

int main(void) {
    static uint32_t words[8192];
    set_sys_clock_khz(200000, true);
    stdio_init_all();
    tone_words = TONES_SHORT;   /* little time from the end of an answer to the next packet */
    tones_make(words, TONES_ELRS, 1);   /* for the table of starts */
    lora7_init();
    int result = 0;
    cyw_check(cyw_wifi_set_mhz(160));
    cyw_check(cyw_run(&radio));
    cyw_check(radio_start(&result));
    cyw_check(result);
    cyw_check(radio_answers_on());      /* the short tones there too */
    unsigned turn = 1;
    start(&elrs_rates[turn]);
    uint32_t turn_at = to_ms_since_boot(get_absolute_time()) + 60000;
    multicore_launch_core1(receiver);
    uint32_t next = 0, worst = 0, report_at = 0, replies_before = 0;
    while (true) {
        take_blocks();
        if ((int32_t)(to_ms_since_boot(get_absolute_time()) - turn_at) >= 0) {
            turn_at += 60000, turn = (turn + 1) % ELRS_RATES, next = 0;
            start(&elrs_rates[turn]);
        }
        uint32_t playing;
        cyw_check(radio_read_playing(&playing));
        if ((int32_t)(next - playing) <= 0)
            next = playing + 1;         /* fell behind; the chip counts it */
        if (next - playing < PLAN_SLOTS) {
            uint32_t t = time_us_32();
            make(next++);
            t = time_us_32() - t;
            worst = MAX(worst, t);
        } else if ((int32_t)(to_ms_since_boot(get_absolute_time()) - report_at) >= 0) {
            health_t h;
            report_at = to_ms_since_boot(get_absolute_time()) + 1000;
            cyw_check(radio_read_health(&h));
            printf("HOPTX rate=%u slot=%lu packets=%lu missed=%lu late_pieces=%lu worst=%lucycles hops=%lu retune=%luus "
                   "errors=%lu make=%luus | replies=%lu (+%lu) wrong=%lu mended=%lu syncs=%lu listened=%lu load=%luus back=%luus quality=%u%% snr=%.1f rssi=-%u match=%u\n",
                   rate->hz, playing, h.frames, h.missed, h.tx_late, h.tx_worst, h.hops, h.hop_worst, h.hop_errors, worst, replies,
                   replies - replies_before, wrong, mended, in_stats.syncs, h.received, h.load, h.back, reply[4] & 127, (int8_t)reply[5] / 4., reply[2] & 127, reply[3] >> 7);
            worst = 0, replies_before = replies;
        }
    }
}
