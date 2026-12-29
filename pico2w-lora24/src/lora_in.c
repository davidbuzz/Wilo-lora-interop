/* SPDX-License-Identifier: GPL-3.0-or-later
 * Streaming SF7, SF6 and SF5 receiver for one Cortex-M33 core. The packet logic (preamble, symbol alignment,
 * sync word, offset tracking) is from ../../esp32s3-lora24/main/common/lora_rx.c; the resampler and
 * the FFT are new. */
#include "lora_in.h"
#include "lora_air.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef PICO_ON_DEVICE
#include <arm_acle.h>
#include "pico.h"
#define HOT(f) __not_in_flash_func(f)
#define smuad __smuad
#define smusd __smusd
#define smlad __smlad
#define smuadx __smuadx
#define smusdx __smusdx
#define shadd16 __shadd16
#define shsub16 __shsub16
#define shasx __shasx
#define shsax __shsax
/* The high half of hi, and bits 15 to 30 of lo below it */
static inline __attribute__((always_inline)) uint32_t join(uint32_t hi, uint32_t lo) {
    uint32_t r;
    __asm__("pkhtb %0, %1, %2, asr #15" : "=r"(r) : "r"(hi), "r"(lo));
    return r;
}
#else   /* the same instructions for tests on a PC */
#define HOT(f) f
#define LO(x) ((int32_t)(int16_t)(x))
#define HI(x) ((int32_t)(int16_t)((uint32_t)(x) >> 16))
static uint32_t two(int32_t lo, int32_t hi) { return (uint16_t)lo | (uint32_t)hi << 16; }
static int32_t smuad(uint32_t a, uint32_t b) { return LO(a) * LO(b) + HI(a) * HI(b); }
static int32_t smlad(uint32_t a, uint32_t b, int32_t c) { return c + smuad(a, b); }
static int32_t smusdx(uint32_t a, uint32_t b) { return LO(a) * HI(b) - HI(a) * LO(b); }
static uint32_t shadd16(uint32_t a, uint32_t b) { return two((LO(a) + LO(b)) >> 1, (HI(a) + HI(b)) >> 1); }
static uint32_t shsub16(uint32_t a, uint32_t b) { return two((LO(a) - LO(b)) >> 1, (HI(a) - HI(b)) >> 1); }
static uint32_t shasx(uint32_t a, uint32_t b) { return two((LO(a) - HI(b)) >> 1, (HI(a) + LO(b)) >> 1); }    /* a + jb */
static uint32_t shsax(uint32_t a, uint32_t b) { return two((LO(a) + HI(b)) >> 1, (HI(a) - LO(b)) >> 1); }    /* a - jb */
static uint32_t join(uint32_t hi, uint32_t lo) { return (hi & 0xffff0000u) | (lo >> 15 & 0xffff); }
#endif

enum { MOST = AIR_N, SYNC_QUALITY = 50 };
enum { SEARCH, PREAMBLE, SYNC2, DOWN, PAYLOAD };
/* Resampler: 1 MS/s to 812.5 kS/s. Time in 1/416 us, so a chip is 512. */
enum { TAPS = 12, PHASES = 32, PER_SAMPLE = 416, PER_CHIP = 512, BLOCK = 256, NEED = 32 };

static int SF, N, MASK;        /* spreading factor, chips in a symbol */
static unsigned extra_symbols;  /* up-chirps between the down-chirps and the payload */
static int16_t cosine[1024];
static uint32_t up[MOST], down[MOST], shifted[MOST], twiddle[MOST / 2];     /* I in the low half, Q in the high */
static uint8_t reversed[MOST];
static int16_t taps[PHASES][TAPS];
static bool ready;
in_stats_t in_stats;
int in_place;

static struct {
    uint32_t ring[MOST];
    int16_t i[TAPS + 4 + BLOCK], q[TAPS + 4 + BLOCK];
    int index, fraction;        /* of the next chip */
    uint32_t end, next_fft, sync2_start;
    int need;                   /* asked by tick(): next chip later, in 1/32 chip */
    unsigned state, hits, last, wait, count, expected;
    int32_t offset, applied, drift, drifted;                    /* offset, applied: bins, Q8 */
    unsigned averaged;
    uint32_t quality_sum;
    bool invert;
    uint8_t sync1, sync2;
    uint8_t symbols[LORA7_MAX_SYMBOLS], payload[255];
    lora7_header_t header;
    in_packet_fn emit;
} rx;

static inline uint32_t turn(uint32_t p, bool conjugate) {       /* e^jp or e^-jp */
    int32_t c = cosine[(p + (1u << 21)) >> 22], s = cosine[(uint32_t)(p - 0x40000000u + (1u << 21)) >> 22];
    if (conjugate)
        s = -s;
    return (uint16_t)c | (uint32_t)s << 16;
}

static void HOT(reference)(uint32_t *out, int32_t q8, bool negative) {
    for (uint32_t k = 0; k < (uint32_t)N; k++)
        out[k] = turn(k * k * (1u << (31 - SF)) - (k << 31) + (uint32_t)(q8 * (int32_t)k) * (1u << (24 - SF)), negative);
}

static void spread(int sf) {
    if (SF == sf)
        return;
    SF = sf, N = 1 << sf, MASK = N - 1;
    reference(up, 0, false);
    reference(down, 0, true);
    for (unsigned k = 0; k < (unsigned)N; k++) {
        unsigned r = 0;
        for (unsigned j = 0; j < (unsigned)SF; j++)
            r = r << 1 | (k >> j & 1);
        reversed[k] = r;
    }
    for (unsigned k = 0; k < (unsigned)N / 2; k++)
        twiddle[k] = turn(k << (32 - SF), false);
}

static void init(void) {
    if (ready)
        return;
    lora7_init();
    for (int k = 0; k < 1024; k++)
        cosine[k] = lroundf(32767 * cosf(k * 6.28318531f / 1024));
    /* Low pass to 0.45 MHz that also undoes the droop of the chip's sum of four */
    for (int p = 0; p < PHASES; p++) {
        float h[TAPS], sum = 0;
        for (int k = 0; k < TAPS; k++) {
            float t = k - (TAPS / 2 - 1) - p / (float)PHASES, v = 0;
            for (int j = 0; j < 64; j++) {
                float f = (j + .5f) * (.45f / 64), x = 3.14159265f * f / 4;
                v += cosf(6.28318531f * f * t) * 4 * sinf(x) / sinf(4 * x);
            }
            float u = t / (TAPS / 2 + .5f);
            h[k] = v * (.54f + .46f * cosf(3.14159265f * u));
            sum += h[k];
        }
        for (int k = 0; k < TAPS; k++)
            taps[p][k] = lroundf(h[k] / sum * 16384);
    }
    ready = true;
}

static inline int signed_bin(unsigned b) { return (int)((b + N / 2) & MASK) - N / 2; }
static inline int32_t wrap_q8(int32_t v) { return (int32_t)((uint32_t)(v + N * 128) & (N * 256 - 1)) - N * 128; }
static inline bool near(unsigned a, unsigned b, int limit) { return abs(signed_bin(a - b)) <= limit; }

/* v * conj(w), Q15 */
static inline uint32_t turned_back(uint32_t v, uint32_t w) {
    return join((uint32_t)smusdx(w, v) << 1, smuad(v, w));
}

/* Dechirps the newest symbol. *residual: the peak's distance from the middle of its bin, Q8. */
static unsigned HOT(detect)(const uint32_t *chirp, uint16_t *quality, int32_t *residual) {
    uint32_t v[MOST], seen = 0;
    const unsigned N = 1u << SF, MASK = N - 1;
    for (unsigned k = 0; k < N; k++) {
        uint32_t w = rx.ring[k], sign = w >> 15 & 0x00010001u;
        seen |= w ^ ((sign << 16) - sign);
    }
    seen = (seen | seen >> 16) & 0x7fff;
    unsigned gain = 0;          /* the FFT halves in every stage: weak input is made larger */
    while (seen && gain < 14 && (seen << (gain + 1)) < 16384)
        gain++;
    for (unsigned k = 0; k < N; k++) {
        uint32_t w = rx.ring[(rx.end + k) & MASK];
        w = ((w << gain) & 0xffff) | (w & 0xffff0000u) << gain;
        v[reversed[k]] = turned_back(w, chirp[k]);
    }
    for (unsigned a = 0; a < N; a += 4) {       /* the first two stages: only turns by 0 and 90 degrees */
        uint32_t x = v[a], y = v[a + 1], z = v[a + 2], w = v[a + 3];
        uint32_t c = shadd16(x, y), d = shsub16(x, y), e = shadd16(z, w), f = shsub16(z, w);
        v[a] = shadd16(c, e), v[a + 2] = shsub16(c, e);
        v[a + 1] = shsax(d, f), v[a + 3] = shasx(d, f);
    }
    for (unsigned half = 4, stride = N / 8; half < N; half *= 2, stride /= 2)
        for (unsigned j = 0; j < half; j++) {
            uint32_t w = twiddle[j * stride];
            for (unsigned a = j; a < N; a += 2 * half) {
                uint32_t x = v[a], y = turned_back(v[a + half], w);
                v[a] = shadd16(x, y), v[a + half] = shsub16(x, y);
            }
        }
    unsigned best = 0;
    uint32_t total = 0, peak = 0;
    for (unsigned k = 0; k < N; k++) {
        uint32_t power = smuad(v[k], v[k]);
        total += power;
        if (power > peak)
            peak = power, best = k;
    }
    *quality = total ? (uint16_t)(1000.f * peak / total) : 0;
#define RE(k) ((int16_t)v[(k) & MASK])
#define IM(k) ((int16_t)(v[(k) & MASK] >> 16))
    float ni = RE(best - 1) - RE(best + 1), nq = IM(best - 1) - IM(best + 1);
    float di = 2 * RE(best) - RE(best - 1) - RE(best + 1), dq = 2 * IM(best) - IM(best - 1) - IM(best + 1);
    float power = di * di + dq * dq, delta = power > 0 ? (ni * di + nq * dq) / power : 0;
    delta = delta > .6f ? .6f : delta < -.6f ? -.6f : delta;
    *residual = (int32_t)(delta * 256);
    return best;
}

static void HOT(search)(void) {
    rx.state = SEARCH;
    rx.hits = rx.count = rx.expected = 0;
    rx.next_fft = rx.end + N;
}

static unsigned fixed_symbols;
static int32_t fixed_offset;

void in_fixed(unsigned symbols, int32_t offset) {
    fixed_symbols = symbols, fixed_offset = offset;
}

void in_spread(int sf, unsigned extra) {
    spread(sf), extra_symbols = extra;
    in_gap();
}

static void finish(void) {
    if (fixed_symbols) {
        in_stats.packets++;
        lora7_header_t h = {.length = rx.count};
        in_info_t info = {rx.quality_sum / rx.count, in_stats.cfo};
        rx.emit(rx.symbols, &h, &info);
        search();
        return;
    }
    if (lora7_decode(rx.symbols, rx.count, rx.payload, sizeof rx.payload, &rx.header)) {
        in_stats.packets++;
        in_info_t info = {rx.quality_sum / rx.count, in_stats.cfo};
        rx.emit(rx.payload, &rx.header, &info);
    } else
        in_stats.crc_fail++;
    search();
}

static void HOT(payload_symbol)(void) {
    uint16_t quality;
    int32_t residual;
    int whole = (rx.offset + 128) >> 8;         /* taken off the bin; the rest is in shifted[] */
    int32_t fraction = rx.offset - whole * 256;
    if (abs(fraction - rx.applied) >= 16)
        reference(shifted, fraction, false), rx.applied = fraction;
    unsigned bin = detect(shifted, &quality, &residual);
    rx.offset += (whole * 256 + rx.applied + residual - rx.offset) / 8;
    rx.drifted += rx.drift;
    int units = (rx.drifted + 32768) >> 16;
    rx.drifted -= units * 65536;
    rx.need -= units;
    rx.quality_sum += quality;
    rx.symbols[rx.count++] = (bin - (unsigned)whole) & MASK;
    rx.next_fft = rx.end + N;
    if (fixed_symbols)
        rx.expected = fixed_symbols;
    else if (rx.count == 8) {
        for (unsigned j = 0; j < 8; j++)        /* the header uses every fourth bin only */
            rx.symbols[j] = (((rx.symbols[j] + 1) & MASK) / 4 * 4 + 1) & MASK;
        if (!lora7_header(rx.symbols, 8, &rx.header)) {
            in_stats.header_fail++;
            search();
            return;
        }
        in_stats.headers++;
        rx.expected = 8 + (2 * rx.header.length + (rx.header.crc ? 4 : 0) + 6) / 7 * (4 + rx.header.cr);
    }
    if (rx.expected && rx.count == rx.expected)
        finish();
}

static void HOT(tick)(void) {
    if (rx.state == PAYLOAD) {
        payload_symbol();
        return;
    }
    uint16_t quality;
    int32_t residual;
    unsigned bin = detect(rx.state == DOWN ? down : up, &quality, &residual);
    uint32_t start = rx.end - N;
    rx.next_fft = rx.end + N;
    if (rx.state == SEARCH) {
        if (quality < (SF == 5 ? 200 : 70)) {      /* noise has higher peaks at SF5 */
            rx.hits = 0;
            return;
        }
        rx.hits = rx.hits && near(bin, rx.last, 1) ? rx.hits + 1 : 1;
        rx.last = bin;
        if (rx.hits >= 3) {     /* moves the window so that it matches the symbols */
            unsigned slide = (N - bin) & MASK;
            if (slide < N / 8)
                slide += N;
            rx.next_fft = rx.end + slide;
            rx.state = PREAMBLE;
            rx.averaged = 0, rx.offset = 0, rx.wait = 0;
        }
        return;
    }
    if (quality < SYNC_QUALITY) {
        search();
        return;
    }
    int base = (rx.offset + 128) >> 8;
    if (rx.state == PREAMBLE) {
        if (near(bin, rx.averaged ? (unsigned)base : 0u, 2)) {
            int32_t exact = signed_bin(bin) * 256 + residual;
            rx.averaged++;
            rx.offset += (exact - rx.offset) / (int32_t)(rx.averaged < 8 ? rx.averaged : 8);
            if (++rx.wait > 200)
                search();
        } else if (rx.averaged && near(bin, (unsigned)base + rx.sync1, 2))
            rx.state = SYNC2;
        else
            search();
        return;
    }
    if (rx.state == SYNC2) {
        if (near(bin, (unsigned)base + rx.sync2, 2))
            rx.state = DOWN, rx.sync2_start = start;
        else
            search();
        return;
    }
    /* Bin of an up-chirp = offset + timing, of a down-chirp = offset - timing */
    int32_t timing = wrap_q8(rx.offset - (signed_bin(bin) * 256 + residual)) / 2, cfo = wrap_q8(rx.offset - timing);
    in_stats.syncs++;
    int32_t hertz = (int64_t)cfo * AIR_BW / (N * 256);
    in_stats.cfo = rx.invert ? -hertz : hertz;
    int32_t later = -timing, whole = later >> 8;
    rx.need += ((later - whole * 256) * NEED) >> 8;
    rx.offset = cfo;
    /* One crystal makes the carrier and the symbol rate, so the offset also tells the clock error */
    rx.drift = (int64_t)(in_stats.cfo - fixed_offset) * (N * NEED) * 65536 / 2440000000ll;
    rx.drifted = 0;
    rx.next_fft = rx.sync2_start + (unsigned)whole + 13 * N / 4 + extra_symbols * N + N;
    rx.quality_sum = 0;
    rx.count = rx.expected = 0;
    rx.applied = 100000;
    rx.state = PAYLOAD;
}

void in_gap(void) {
    memset(rx.i, 0, sizeof rx.i);
    memset(rx.q, 0, sizeof rx.q);
    rx.index = 2, rx.fraction = 0, rx.need = 0;
    in_stats.gaps++;
    search();
}

void in_start(in_packet_fn emit, uint8_t sync, bool invert) {
    init();
    spread(7), extra_symbols = 0;
    rx.emit = emit;
    rx.sync1 = (sync >> 4) * 8, rx.sync2 = (sync & 15) * 8;
    rx.invert = invert;
    in_fixed(0, 0);
    in_gap();
}

/* One chip, 16 times the input. I and Q together, so that the taps are read once */
static inline __attribute__((always_inline)) uint32_t filter(const int16_t *i, const int16_t *q, const int16_t *h) {
    int32_t x = 1 << 9, y = 1 << 9;
#pragma GCC unroll 6
    for (int k = 0; k < TAPS; k += 2) {
        uint32_t a, b, c;
        memcpy(&a, i + k, 4);
        memcpy(&b, q + k, 4);
        memcpy(&c, h + k, 4);
        x = smlad(a, c, x), y = smlad(b, c, y);
    }
    return (uint16_t)(x >> 10) | (uint32_t)(y >> 10) << 16;
}

void HOT(in_samples)(const uint8_t *iq, unsigned count) {
    enum { HELD = TAPS + 4 };
    const int flip = rx.invert ? -1 : 1;
    while (count) {
        int n = count > BLOCK ? BLOCK : count;
        for (int k = 0; k < n; k++) {
            rx.i[HELD + k] = 2 * iq[2 * k] - 255;
            rx.q[HELD + k] = (2 * iq[2 * k + 1] - 255) * flip;
        }
        iq += 2 * n, count -= n;
        int at = rx.index, part = rx.fraction;
        uint32_t end = rx.end, next = rx.next_fft, first = end;
        const unsigned mask = MASK;
        while (at + TAPS <= HELD + n) {
            rx.ring[end & mask] = filter(rx.i + at, rx.q + at, taps[part / 13]);
            part += PER_CHIP;
            if (++end == next) {
                rx.end = end;
                rx.need = 0;
                in_place = at + TAPS / 2 - HELD;
                tick();
                part += rx.need * (PER_CHIP / NEED);
                next = rx.next_fft;
            }
            while (part >= PER_SAMPLE)
                part -= PER_SAMPLE, at++;
        }
        rx.end = end, in_stats.chips += end - first;
        rx.index = at - n, rx.fraction = part;
        memmove(rx.i, rx.i + n, HELD * sizeof *rx.i);
        memmove(rx.q, rx.q + n, HELD * sizeof *rx.q);
    }
}
