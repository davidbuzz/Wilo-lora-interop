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
#include "elrs_codec.h"           /* from ../../esp32s3-lora24/main/common */
#endif
#include "radio.h"              /* made from chip.c */

#if defined LORA_RX && defined LORA_TX
#define NAME "lora_trx"
#elif defined LORA_RX
#define NAME "lora_rx"
#else
#define NAME "lora_tx"
#endif

static air_t air = {.half_mhz = 4879, .sync = 0x12, .invert = 1, .dbm = -4, .gain = 2};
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
static volatile uint32_t in_w, in_r, heard_w, heard_r, unread;
static volatile bool again;     /* the settings are new: core 1 starts over */
static volatile uint32_t level; /* mean power of the samples, slowly falling; full scale is 65025 */
static bool listening = true;
static int elrs_channel = -1;   /* 0 to 79: ExpressLRS 150 Hz packets on 2400.4 + n MHz */
static uint32_t in_us;          /* time of the block in work, 1 MS/s, from its number */

static void on_packet(const uint8_t *data, const lora7_header_t *h, const in_info_t *info) {
    if (heard_w - heard_r == HEARD) {
        unread++;
        return;
    }
    heard_t *t = &heard[heard_w % HEARD];
    memcpy(t->data, data, h->length);
    t->length = h->length, t->cr = h->cr, t->crc = h->crc, t->corrected = h->corrected;
    t->info = *info, t->level = level, t->at = in_us + in_place;
    t->channel = elrs_channel;
    __dmb();
    heard_w++;
}

static void __not_in_flash_func(receiver)(void) {       /* core 1 */
    uint32_t last = 0;
    in_start(on_packet, air.sync, air.invert);
    while (true) {
        if (again) {
            in_start(on_packet, air.sync, air.invert);
            if (elrs_channel >= 0)
                in_fixed(elrs_symbols(8), -100000);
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
        in_us = b->number * SAMPLES;
        in_samples(b->iq, SAMPLES);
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

static void print_packets(void) {
    while (heard_r != heard_w) {
        __dmb();
        const heard_t *t = &heard[heard_r % HEARD];
        radio_led(true);
        led_until(RX_PULSE);
        if (elrs_channel >= 0) {
            uint8_t p[8];
            unsigned wrong = elrs_decode(t->data, 8, p);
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
           "late=%lu lost=%lu behind=%lu waiting=%lu unread=%lu",
           listening ? "on" : "off", air.gain, 10 * log10f((level + 1) / 65025.f), in_stats.packets, in_stats.syncs,
           in_stats.headers, in_stats.header_fail, in_stats.crc_fail, in_stats.gaps, h.late, h.lost, h.behind,
           in_w - in_r, unread);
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
           "  /elrs CH         hear ExpressLRS 150 Hz packets on channel 0 to 79, -1 = LoRa again\n"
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
