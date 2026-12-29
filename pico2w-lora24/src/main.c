/* SPDX-License-Identifier: GPL-3.0-or-later
 * LoRa on a Raspberry Pi Pico 2 W by its Wi-Fi chip, without a LoRa radio. SF7, 812.5 kHz, 2.4 GHz.
 * One source, three firmwares: LORA_RX receives, LORA_TX sends, both together do either.
 *
 * Core 0: USB serial, commands, the chip. Core 1: the LoRa receiver, see lora_in.c.
 * LORA_TX alone sends a numbered text every second from power-up. The others send only when asked. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hardware/clocks.h"
#include "pico/bootrom.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "cyw/host.h"
#include "block.h"
#include "lora_codec.h"
#include "lora_in.h"
#ifdef LORA_RX
#include "elrs_codec.h"           /* these three from ../../esp32s3-lora24/main/common */
#include "elrs_link.h"
#include "elrs_out.h"
#endif
#ifdef LORA_HOP
#include "elrs_send.h"
#include "tones.h"
#include "hardware/flash.h"
#include "pico/flash.h"
#endif
#include "radio.h"              /* made from chip.c */

#if defined LORA_RX && defined LORA_TX
#define NAME "lora_trx"
#elif defined LORA_HOP            /* lora_rx that starts with /hop, for the S3's test sender */
#define NAME "lora_hop"
#elif defined LORA_RX
#define NAME "lora_rx"
#else
#define NAME "lora_tx"
#endif

#ifdef LORA_HOP
enum { GAIN = 1 };
#else
enum { GAIN = 2 };
#endif
static air_t air = {.half_mhz = 4879, .sync = 0x12, .invert = 1, .dbm = -4, .gain = GAIN};
static bool ok(const char *what, int e, int result) {
    if (!e)
        e = result < 0 ? result : 0;
    if (e)
        printf("ERROR %s: %s\n", what, cyw_strerror(e));
    return !e;
}

/* LED: a long pulse for a frame sent, a short one for a good frame received */
enum { TX_PULSE = 200, RX_PULSE = 40 };
static uint32_t led_off_at;
static bool led_on;

static void led_until(uint32_t ms) {
    led_off_at = to_ms_since_boot(get_absolute_time()) + ms;
    led_on = true;
}

static void led_check(void) {
    if (led_on && (int32_t)(to_ms_since_boot(get_absolute_time()) - led_off_at) >= 0) {
        led_on = false;
        radio_led(false);
    }
}

static void quoted(const uint8_t *p, unsigned n) {
    putchar('"');
    for (; n--; p++)
        if (*p >= 32 && *p < 127 && *p != '"' && *p != '\\')
            putchar(*p);
        else
            printf("\\x%02x", *p);
    putchar('"');
}

/* ---- receiving -------------------------------------------------------------------------------- */
#ifdef LORA_RX
enum { IN = 64, HEARD = 16 };
typedef struct {
    uint8_t data[255], length, cr, corrected;
    bool crc;
    in_info_t info;
    float level;
    uint32_t at;
    int channel;
} heard_t;
static block_t in[IN];
static heard_t heard[HEARD];
static volatile uint32_t busy_us, most_waiting;     /* core 1: time spent on samples, most blocks in the queue */
static volatile uint32_t in_w, in_r, heard_w, heard_r, unread;
static volatile bool again = true; /* the settings are new: core 1 starts over */
static volatile uint32_t level; /* mean power of the samples, slowly falling; full scale is 65025 */
static bool listening = true;
#ifdef LORA_HOP
static int elrs_channel = ELRS_SYNC_CHANNEL;
#else
static int elrs_channel = -1;
#endif
                                /* 0 to 79: ExpressLRS 150 Hz packets on 2400.4 + n MHz */
static uint32_t in_us;          /* time of the block in work, 1 MS/s, from its number */

/* ---- following an ExpressLRS transmitter's hops. Core 1 runs the link and says when to tune where;
 * core 0 passes that on; the chip does it on time, see hop_check() in chip.c. ---- */
enum { GUARD_US = 100 };        /* retune this long after the end of a packet */
#ifdef LORA_HOP
static bool following = true, packets;
/* The S3's test sender, phrase "buzz-bench-test-6": known, so it needs no learning. Any other is learned */
static uint8_t hint[4] = {0x39, 0x85, 0x57, 0x9d};
#else
static bool following, packets = true;
static uint8_t hint[4];
#endif
static uint8_t uid[4];
                                /* binding-ID bytes 2 to 5; all 0 = learn them from the air */
static elrs_link_t link;
static elrs_rc_t sticks;
static int64_t now_us;          /* in_us without the wrap */
static int tuned = -1, armed = -1;
static int64_t armed_at;
static volatile uint32_t wish_number, wish_at, wish_channel;
static volatile bool follow_lit;       /* following: while the S3's LED is green, see etx_colour() in elrs_tx.h.
                                        * Learning: flickers */
/* While searching: each IQ setting of each packet rate in turn. A SYNC packet comes every 320 packets, 2.1 s at
 * 150 Hz, if both are right. A command can hold one rate. */
static const elrs_rate_t *rate = &elrs_rates[0];
static int only_rate = -1;
static void rate_set(void) {            /* after in_start() */
    in_spread(rate->sf, rate->extra);
    in_fixed(rate->symbols, -100000);
}
#define IQ_US (rate->period * 750)
static int64_t iq_at;
static bool iq_first;
static volatile uint32_t follow_good, follow_other, follow_stray;

/* ---- answering, tests 9a and 10: ExpressLRS link statistics in the slots that the telemetry ratio in the SYNC
 * packet leaves empty. Only to the bench sender's made-up ID and to the radio saved with /bind. Core 1 makes the
 * packet, core 0 the pieces, the chip sends on time: answer_now() in chip.c. ---- */
#ifdef LORA_HOP
#define SAVED_AT (PICO_FLASH_SIZE_BYTES - 2 * FLASH_SECTOR_SIZE)
typedef struct {
    uint32_t mark;
    uint8_t uid[4], model;      /* the model number the radio gave; 0xff: Model Match off */
} saved_t;
enum { SAVED_MARK = 0x31534c45 };
static const uint8_t bench[4] = {0x39, 0x85, 0x57, 0x9d};
static saved_t saved;
static elrs_msp_t msp;
static volatile int new_model = -1;
static float rssi_mean;
static uint32_t answer_us;      /* the last answer: from planned to written to the chip */
static volatile int8_t snr;
static struct {
    volatile uint32_t number;
    answer_t when;
    const elrs_rate_t *rate;
    uint8_t symbols[24];
} job;

static bool its_ours(const uint8_t *id) {
    return saved.mark == SAVED_MARK && !((id[0] ^ saved.uid[0]) & 127) && !memcmp(id + 1, saved.uid + 1, 3);
}
/* The SYNC packets are for this receiver's model number */
static bool mine(void) { return link.mask == (~(its_ours(link.uid) ? saved.model : 0xff) & 0x3f); }

static void answer_heard(const uint8_t *p, const in_info_t *info) {
    float q = info->quality < 1 ? 1 : info->quality > 999 ? 999 : info->quality;
    snr = lrintf(40 * log10f(q / (1000 - q)));
    /* RSSI_FULL: found on the bench next to the S3, so only roughly right */
    enum { RSSI_FULL = -20 };
    float dbm = 10 * log10f((level + 1) / 65025.f) + RSSI_FULL - 3 * air.gain;
    rssi_mean = rssi_mean < 0 ? rssi_mean + (dbm - rssi_mean) / 32 : dbm;
    if ((p[0] & 3) == 1 && its_ours(link.uid) && elrs_msp_packet(&msp, p)) {
        int model = elrs_msp_model(&msp);
        if (model >= 0 && model != saved.model)
            new_model = model;
    }
}

static void answer_plan(void) {         /* core 1, once per block */
    static uint32_t last;
    unsigned silent = elrs_silent(link.ratio), step = silent < 8 ? 8 : silent;
    if (link.state != ELRS_TRACK || now_us - link.good > 100000 || silent < 2 ||
        (memcmp(link.uid, bench, 4) && !its_ours(link.uid)))
        return;
    uint32_t empty = (link.count + step) & ~(step - 1);
    int64_t at = link.end + (int64_t)(int32_t)(empty - link.count) * link.period - rate->air;
    /* Making the pieces takes longest at 150 Hz: 5869 of them */
    int lead = rate->sf == 7 ? 20000 : 12000;
    if (empty == last || at - now_us > lead + 4000 || at - now_us < lead)
        return;
    last = empty;
    int dbm = lrintf(rssi_mean);
    elrs_stats_t s = {dbm > -1 ? 1 : dbm < -127 ? 127 : -dbm, elrs_rc_quality(&sticks, link.count, silent), snr, mine(), msp.confirm};
    uint8_t p[8];
    elrs_reply_packet(link.uid, &s, p);
    elrs_encode_sf(rate->sf, rate->symbols, p, 8, job.symbols);
    job.rate = rate;
    job.when.at = (uint32_t)at;
    /* The chip needs about 0.6 ms. At 500 Hz the gap is 0.49 ms, so it leaves the packet before 0.14 ms early: 4 symbols
     * that carry only the second check bits, without which the packet can still be read. */
    job.when.from = (uint32_t)at - (rate->period - rate->air) + 30 - (rate->sf == 5 ? 140 : 0);
    job.when.mhz = 2403 + link.order[elrs_place(&link, empty)];
    __dmb();
    job.number++;
}

static void take_blocks(void);
static void answer_poll(void) {         /* core 0 */
    static uint32_t passed;
    static uint16_t made[PLAN_PIECES];
    static frame_t f;
    if (job.number == passed)
        return;
    passed = job.number;
    __dmb();
    uint32_t began = time_us_32();
    answer_t a = job.when;
    f.air = (air_t){.sync = 0x12, .invert = air.invert};
    f.count = job.rate->symbols;
    memcpy(f.symbols, job.symbols, f.count);
    tones_spread(job.rate->sf, job.rate->preamble, job.rate->extra, ELRS_EXTRA);
    unsigned n = tones_pieces(made, PLAN_PIECES - 1, &f, TONES_ELRS);
    if (!n)
        return;
    made[n] = made[n - 1] ^ tone_words;
    take_blocks();
    for (unsigned k = 0; k < n + 1; k += 1024) {
        ok("answer", radio_write_pieces(k, MIN(1024, n + 1 - k), made + k), 0);
        take_blocks();
    }
    a.count = n, a.check = answer_check(&a);
    ok("answer", radio_write_answer(&a), 0);
    answer_us = time_us_32() - began;
}

static void saved_write(void *unused) {
    static uint8_t page[FLASH_PAGE_SIZE];
    memcpy(page, &saved, sizeof saved);
    flash_range_erase(SAVED_AT, FLASH_SECTOR_SIZE);
    flash_range_program(SAVED_AT, page, sizeof page);
}

static void saved_store(void) {
    int e = flash_safe_execute(saved_write, NULL, 500);
    printf(e ? "ERROR flash %d\n" : "SAVED model=%d\n", e ? e : saved.model);
}
#endif

static void on_packet(const uint8_t *, const lora7_header_t *, const in_info_t *);

static void follow_start(void) {
    elrs_link_start(&link, 8);
    link.period = rate->period;
    if (uid[0] | uid[1] | uid[2] | uid[3])
        elrs_link_bind(&link, uid);
    else if (hint[0] | hint[1] | hint[2] | hint[3]) {
        memcpy(link.uid, hint, 4);
        elrs_order(link.uid, link.order);
        link.known = true;              /* a SYNC packet from another radio undoes it */
    }
    iq_at = now_us + IQ_US, iq_first = air.invert;
    elrs_rc_start(&sticks);
    tuned = armed = -1;
    follow_good = follow_other = follow_stray = 0;
}

static void follow_arm(int channel, int64_t at) {
    armed = channel, armed_at = at;
    wish_at = (uint32_t)at, wish_channel = channel;
    __dmb();
    wish_number++;
}

static void follow_block(void) {        /* once per block of 256 us */
    int64_t change;
    elrs_link_check(&link, now_us);
    elrs_learn_step(&link);
    elrs_rc_check(&sticks, now_us);
    if (armed >= 0 && now_us >= armed_at)
        tuned = armed, armed = -1;
    int64_t since = now_us - link.end;
    uint32_t slot = link.count + (uint32_t)(since > 0 ? (since + (int)link.period - 1) / (int)link.period : 0);
    follow_lit = link.state == ELRS_TRACK  ? now_us - link.good < 300000 && elrs_place(&link, slot) / 16 % 3 == 1
                 : link.state == ELRS_LEARN ? now_us - link.good < 1000000 && (now_us >> 16 & 1)
                                            : false;
    if (link.state != ELRS_SEARCH)
        iq_at = now_us + IQ_US;
    else if (!link.bound && now_us >= iq_at) {  /* nobody: the ID decides on the IQ, so try the other */
        air.invert = !air.invert;
        if (air.invert == iq_first && only_rate < 0)
            rate = rate + 1 == elrs_rates + ELRS_RATES ? elrs_rates : rate + 1;
        link.period = rate->period;
        iq_at = now_us + IQ_US;
        in_start(on_packet, air.sync, air.invert);
        rate_set();
    }
    int here = elrs_link_channel(&link, now_us, GUARD_US, &change);
    if (here != tuned) {
        /* a packet's small correction of the clock, just after the retune, must not take us back */
        bool settled = tuned < 0 || link.state != ELRS_TRACK || now_us - armed_at > 1000;
        if (armed != here && settled)
            follow_arm(here, now_us);
        return;
    }
    if (link.state != ELRS_TRACK)
        return;
    int64_t after;
    int next = elrs_link_channel(&link, change + 1000, GUARD_US, &after);
    int64_t moved = change - armed_at;
    if (next != here && (armed != next || moved > 200 || moved < -200))
        follow_arm(next, change);
}

static void follow_packet(const uint8_t *symbols, const in_info_t *info) {
    uint8_t p[8];
    /* At 500 Hz the end of the packet before an answer is not received, see answer_plan(): then wrong bits in the last
     * check are expected, up to one in each of 16 words. The packet's own checksum decides. */
    unsigned most = rate->sf == 5 && link.state == ELRS_TRACK && link.ratio ? 16 : 3;
    if (elrs_decode_sf(rate->sf, rate->symbols, symbols, 8, p) > most) {
        follow_stray++;
        return;
    }
    int64_t at = now_us + in_place;
    if (!elrs_link_packet(&link, p, at)) {
        follow_other++;
        return;
    }
    follow_good++;
    if (link.state != ELRS_TRACK)
        return;
    elrs_rc_slot(&sticks, link.count);
#ifdef LORA_HOP
    answer_heard(p, info);
    if (its_ours(link.uid) && !mine())
        return;                         /* its sticks are for another model */
#endif
    if ((p[0] & 3) == 0)
        elrs_rc_packet(&sticks, p, link.count, link.wide, link.ratio, at);
}

static void on_packet(const uint8_t *data, const lora7_header_t *h, const in_info_t *info) {
    if (following) {
        follow_packet(data, info);
        if (!packets)
            return;
    }
    if (heard_w - heard_r == HEARD) {
        unread++;
        return;
    }
    heard_t *t = &heard[heard_w % HEARD];
    memcpy(t->data, data, h->length);
    t->length = h->length, t->cr = h->cr, t->crc = h->crc, t->corrected = h->corrected;
    t->info = *info, t->level = level, t->at = in_us + in_place;
    t->channel = following ? tuned : elrs_channel;
    __dmb();
    heard_w++;
}

static void __not_in_flash_func(receiver)(void) {       /* core 1 */
    uint32_t last = 0;
#ifdef LORA_HOP
    flash_safe_execute_core_init();
#endif
    in_start(on_packet, air.sync, air.invert);
    while (true) {
        if (again) {
            if (only_rate >= 0)
                rate = &elrs_rates[only_rate];
            in_start(on_packet, air.sync, air.invert);
            if (elrs_channel >= 0)
                rate_set();
            if (following)
                follow_start();
            __dmb();
            again = false;
        }
        if (in_r == in_w)
            continue;
        __dmb();
        const block_t *b = &in[in_r % IN];
        if (b->number != last + 1)
            in_gap();
        last = b->number;
        uint32_t power = 0;
        for (int k = 0; k < 2 * SAMPLES; k += 16) {
            int i = 2 * b->iq[k] - 255, q = 2 * b->iq[k + 1] - 255;
            power += i * i + q * q;
        }
        power /= SAMPLES / 8;
        level = power > level ? power : level - (level >> 5);
        uint32_t began = time_us_32(), waits = in_w - in_r;
        if (waits > most_waiting)
            most_waiting = waits;
        in_us = b->number * SAMPLES;
        now_us += (int32_t)(in_us - (uint32_t)now_us);
        in_samples(b->iq, SAMPLES);
        if (following)
            follow_block();
#ifdef LORA_HOP
        if (following)
            answer_plan();
#endif
        busy_us += time_us_32() - began;
        __dmb();
        in_r++;
    }
}

static void listen(void) {
    int result = 0, e;
    if (listening) {
        /* 100 kHz above an ExpressLRS channel: tuning goes in steps of 0.5 MHz */
        e = radio_listen(elrs_channel >= 0 ? 4801 + 2 * elrs_channel : air.half_mhz, air.gain, &result);
        listening = ok("listen", e, result);
    } else
        ok("stop", radio_stop(), 0);
}

static void take_blocks(void) {
    uint32_t w = in_w, room = IN - (w - in_r), most = MIN(MIN(room, IN - w % IN), 8);
    int k = most && listening ? radio_pop_blocks(&in[w % IN], most) : 0;
    __dmb();
    if (k > 0)
        in_w = w + k;
    else if (k < 0)
        listening = ok("receive", k, 0);
}

static void follow_poll(void) { /* core 0 */
    static uint32_t passed, report_at, last_good;
    static bool lit;
    if (lit != (following && follow_lit))
        radio_led(lit = !lit);
    if (!following)
        return;
    if (wish_number != passed) {
        passed = wish_number;
        __dmb();
        hop_t h = {.at = wish_at, .half_mhz = 4801 + 2 * wish_channel};
        h.check = h.at ^ h.half_mhz ^ HOP_CHECK;
        if (!ok("hop", radio_write_hop(&h), 0))
            following = false;
    }
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    if ((int32_t)(ms - report_at) < 0)
        return;
    report_at = ms + 1000;
    uint32_t good = follow_good;
    unsigned silent = elrs_silent(link.ratio), count = link.count + (uint32_t)((now_us - link.end) / link.period);
    static const char *const names[] = {"search", "learn", "follow"};
    printf("HOP %s rate=%u iq=%d uid=%02x%02x%02x%02x packets=%lu quality=%u%% total=%lu other=%lu damaged=%lu sticks=%u,%u,%u,%u arm=%u %s%s\n",
           names[link.state], rate->hz, air.invert, link.uid[0], link.uid[1], link.uid[2], link.uid[3], good - last_good,
           link.state == ELRS_TRACK ? elrs_rc_quality(&sticks, count, silent) : 0, good, follow_other, follow_stray,
           sticks.channel[0], sticks.channel[1], sticks.channel[2], sticks.channel[3], sticks.channel[4],
           sticks.live ? "live" : "failsafe",
           link.state == ELRS_SEARCH || link.matched ? "" : " model-match-on");
#ifdef LORA_HOP
    static uint32_t last_busy;
    health_t h = {0};
    radio_read_health(&h);
    printf("ANSWER sent=%lu late=%lu spare=%ldus load=%luus pieces_late=%lu rssi=%.0f snr=%.1f model=%u match=%u behind=%lu lost=%lu took=%luus busy=%lu%% waiting=%lu\n", h.answers,
           h.no_answer, h.spare, h.load, h.tx_late, rssi_mean, snr / 4.f, saved.model, mine(), h.behind, h.lost, answer_us,
           (busy_us - last_busy) / 10000, most_waiting);
    last_busy = busy_us, most_waiting = 0;
    if (new_model >= 0) {
        saved.model = new_model, new_model = -1;
        saved_store();
    }
#endif
    last_good = good;
}

static void print_packets(void) {
    while (heard_r != heard_w) {
        __dmb();
        const heard_t *t = &heard[heard_r % HEARD];
        if (!following) {
            radio_led(true);
            led_until(RX_PULSE);
        }
        if (elrs_channel >= 0) {
            uint8_t p[8];
            unsigned wrong = elrs_decode_sf(rate->sf, rate->symbols, t->data, 8, p);
            printf("ELRS %d %lu %u %u %ld ", t->channel, t->at, wrong, t->info.quality, t->info.cfo);
            for (int k = 0; k < 8; k++)
                printf("%02x", p[k]);
            printf("\n");
            heard_r++;
            continue;
        }
        printf("RX ");
        quoted(t->data, t->length);
        printf(" bytes=%u cr=4/%u crc=%s fixed=%u offset=%ldHz quality=%u level=%.0fdBFS\n", t->length, 4 + t->cr,
               t->crc ? "ok" : "none", t->corrected, t->info.cfo, t->info.quality,
               10 * log10f((t->level + 1) / 65025));
        __dmb();
        heard_r++;
    }
}
#endif

/* ---- sending ---------------------------------------------------------------------------------- */
#ifdef LORA_TX
static unsigned repeat = 1, cr = 1;
#ifdef LORA_RX
static uint32_t beacon_ms;       /* silent until asked */
#else
static uint32_t beacon_ms = 1000; /* lora_tx sends from power-up */
#endif
static uint32_t beacon_at, beacon_number;

static void send(const uint8_t *data, unsigned n) {
    static frame_t f;
    f.air = air;
    f.count = lora7_encode(data, n, cr, true, f.symbols, sizeof f.symbols);
    if (!f.count) {
        printf("ERROR 2 to 255 bytes\n");
        return;
    }
    for (unsigned k = 0; k < repeat; k++) {
        int us = 0, e = radio_send(&f, &us);
        led_until(TX_PULSE);
        if (!ok("send", e, us))
            break;
        printf("TX ");
        quoted(data, n);
        printf(" bytes=%u symbols=%u air=%d.%02dms power=%ddBm\n", n, f.count, us / 1000, us % 1000 / 10, air.dbm);
        if (k + 1 < repeat)
            sleep_ms(20);
    }
#ifdef LORA_RX
    listen();                   /* the frame took the sample memory */
#endif
}
#endif

/* ---- commands --------------------------------------------------------------------------------- */
static void status(void) {
    health_t h = {0};
    ok("status", radio_read_health(&h), 0);
    printf(NAME ": %u.%u MHz SF7 812.5 kHz sync=0x%02x iq=%s", air.half_mhz / 2, air.half_mhz % 2 * 5, air.sync,
           air.invert ? "inverted" : "normal");
#ifdef LORA_RX
    printf("; rx %s gain=%u level=%.0fdBFS packets=%lu syncs=%lu headers=%lu bad_header=%lu bad_crc=%lu gaps=%lu "
           "late=%lu lost=%lu behind=%lu waiting=%lu unread=%lu hops=%lu hop_worst=%luus hop_errors=%lu",
           listening ? "on" : "off", air.gain, 10 * log10f((level + 1) / 65025.f), in_stats.packets, in_stats.syncs,
           in_stats.headers, in_stats.header_fail, in_stats.crc_fail, in_stats.gaps, h.late, h.lost, h.behind,
           in_w - in_r, unread, h.hops, h.hop_worst, h.hop_errors);
#endif
#ifdef LORA_TX
    printf("; tx power=%ddBm cr=4/%u repeat=%u beacon=%lums frames=%lu pieces=%lu late=%lu worst=%lucycles", air.dbm,
           4 + cr, repeat, beacon_ms, h.frames, h.pieces, h.tx_late, h.tx_worst);
#endif
    printf("\n");
}

static void help(void) {
    printf(NAME ": LoRa by the Wi-Fi chip. Commands:\n"
#ifdef LORA_TX
           "  any text         send it (2 to 255 bytes)\n"
           "  /beacon MS       send a numbered text every MS milliseconds, 0 = off\n"
           "  /power DBM       -4 to 10\n"
           "  /repeat N        send each text N times, 1 to 50\n"
           "  /cr N            1 to 4 for 4/5 to 4/8\n"
#endif
#ifdef LORA_RX
           "  /gain N          0 to 7, 3 dB each\n"
           "  /rx 0|1          stop or start receiving\n"
           "  /elrs CH         hear ExpressLRS packets on channel 0 to 79, -1 = LoRa again\n"
           "  /hop ID          follow an ExpressLRS transmitter: binding-ID bytes 2 to 5 in hex, or learn\n"
           "  /rate HZ         ExpressLRS packet rate: 150, 250 or 500, 0 = search all\n"
#ifdef LORA_HOP
           "  /bind            answer the radio followed now, and remember it\n"
#endif
           "  /packets 0|1     print every ExpressLRS packet\n"
#endif
           "  /freq MHZ        middle of the channel, in steps of 0.5\n"
           "  /iq 0|1          1 = inverted\n"
           "  /sync HEX        12 private, 34 public\n"
           "  /status  /help  /bootsel (to flash)\n");
}

static bool number(const char *s, double low, double high, double *v) {
    char *end;
    *v = strtod(s, &end);
    if (end != s && !*end && *v >= low && *v <= high)
        return true;
    printf("ERROR a number from %g to %g\n", low, high);
    return false;
}

static void command(char *line) {
    double v;
    char *arg = strchr(line, ' ');
    if (arg)
        *arg++ = 0;
    else
        arg = "";
    if (!strcmp(line, "/help")) {
        help();
        return;
    } else if (!strcmp(line, "/bootsel")) {
        printf("BOOTSEL\n");
        sleep_ms(100);
        reset_usb_boot(0, 0);
    } else if (!strcmp(line, "/freq")) {        /* the whole channel, and the carrier below it, in the band */
        if (!number(arg, 2404, 2482.5, &v))
            return;
        air.half_mhz = lround(2 * v);
    } else if (!strcmp(line, "/iq")) {
        if (!number(arg, 0, 1, &v))
            return;
        air.invert = v;
    } else if (!strcmp(line, "/sync")) {
        char *end;
        unsigned long s = strtoul(arg, &end, 16);
        if (end == arg || *end || s > 255) {
            printf("ERROR two hex digits\n");
            return;
        }
        air.sync = s;
#ifdef LORA_TX
    } else if (!strcmp(line, "/power")) {
        if (!number(arg, -4, 10, &v))
            return;
        air.dbm = v;
    } else if (!strcmp(line, "/repeat")) {
        if (!number(arg, 1, 50, &v))
            return;
        repeat = v;
    } else if (!strcmp(line, "/cr")) {
        if (!number(arg, 1, 4, &v))
            return;
        cr = v;
    } else if (!strcmp(line, "/beacon")) {
        if (!number(arg, 0, 3600000, &v))
            return;
        beacon_ms = v && v < 100 ? 100 : v;
        beacon_at = to_ms_since_boot(get_absolute_time());
#endif
#ifdef LORA_RX
    } else if (!strcmp(line, "/gain")) {
        if (!number(arg, 0, 7, &v))
            return;
        air.gain = v;
    } else if (!strcmp(line, "/elrs")) {
        if (!number(arg, -1, 79, &v))
            return;
        elrs_channel = v;
        following = false;
    } else if (!strcmp(line, "/hop")) {
        char *end;
        unsigned long id = strtoul(arg, &end, 16);
        if (!strcmp(arg, "learn"))
            id = 0, memset(hint, 0, sizeof hint);
        else if (end - arg != 8 || *end) {
            printf("ERROR /hop learn, or /hop and binding-ID bytes 2 to 5 as 8 hex digits\n");
            return;
        }
        for (int k = 0; k < 4; k++)
            uid[k] = id >> (24 - 8 * k);
        if (id)
            air.invert = !(uid[3] & 1);     /* see ELRS_INVERT in elrs_send.h */
        elrs_channel = ELRS_SYNC_CHANNEL;
        following = true;
    } else if (!strcmp(line, "/rate")) {
        int found = -1;
        if (!number(arg, 0, 1000, &v))
            return;
        for (unsigned k = 0; k < ELRS_RATES; k++)
            if (elrs_rates[k].hz == v)
                found = k;
        if (v && found < 0) {
            printf("ERROR 0, 150, 250 or 500\n");
            return;
        }
        only_rate = found;
#ifdef LORA_HOP
    } else if (!strcmp(line, "/bind")) {        /* answer the radio we follow now, also after a power cycle */
        if (link.state != ELRS_TRACK || now_us - link.good > 100000) {
            printf("ERROR follow a radio first\n");
            return;
        }
        saved = (saved_t){.mark = SAVED_MARK, .model = 0xff};
        memcpy(saved.uid, link.uid, 4);
        saved_store();
        return;
#endif
    } else if (!strcmp(line, "/packets")) {
        if (!number(arg, 0, 1, &v))
            return;
        packets = v;
    } else if (!strcmp(line, "/rx")) {
        if (!number(arg, 0, 1, &v))
            return;
        listening = v;
#endif
    } else if (strcmp(line, "/status")) {
        printf("ERROR unknown, see /help\n");
        return;
    }
#ifdef LORA_RX
    if (strcmp(line, "/status")) {
        again = true;
        listen();
    }
#endif
    status();
}

int main(void) {
    set_sys_clock_khz(200000, true);
    stdio_init_all();
    lora7_init();
    int result = 0;
    cyw_check(cyw_wifi_set_mhz(160));
    cyw_check(cyw_run(&radio));
    cyw_check(radio_start(&result));
    cyw_check(result);
#ifdef LORA_HOP
    memcpy(&saved, (const void *)(XIP_BASE + SAVED_AT), sizeof saved);
    if (saved.mark == SAVED_MARK)
        memcpy(hint, saved.uid, 4);
    elrs_msp_start(&msp);
    static uint32_t words[8192];
    tone_words = TONES_SHORT;
    tones_make(words, TONES_ELRS, 1);   /* for the table of starts */
    cyw_check(radio_answers_on());
#endif
#ifdef LORA_RX
    multicore_launch_core1(receiver);
    listen();
#endif
    static char line[300];
    unsigned n = 0;
    bool was = false;
    while (true) {
        bool now = stdio_usb_connected();
        if (now && !was)
            help(), status();
        was = now;
        led_check();
        int c = getchar_timeout_us(0);
        if (c == '\n' || c == '\r') {
            line[n] = 0;
            if (n && line[0] == '/')
                command(line);
            else if (n) {
#ifdef LORA_TX
                send((const uint8_t *)line, MIN(n, 256));
#else
                printf("ERROR this firmware only receives, see /help\n");
#endif
            }
            n = 0;
        } else if (c >= 0 && n < sizeof line - 1)
            line[n++] = c;
#ifdef LORA_RX
        take_blocks();
        follow_poll();
        take_blocks();
#ifdef LORA_HOP
        answer_poll();
#endif
        print_packets();
#endif
#ifdef LORA_TX
        uint32_t ms = to_ms_since_boot(get_absolute_time());
        if (beacon_ms && (int32_t)(ms - beacon_at) >= 0) {
            char t[40];
            beacon_at = ms + beacon_ms;
            send((const uint8_t *)t, snprintf(t, sizeof t, "Pico 2 W LoRa beacon %lu", ++beacon_number));
        }
#endif
    }
}
