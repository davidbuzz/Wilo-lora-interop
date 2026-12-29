# SPDX-License-Identifier: GPL-3.0-or-later
"""ExpressLRS 2.4 GHz LoRa packets: baseband samples in, checked packets out.

All LoRa rates are 812.5 kHz wide with no LoRa header. The rates differ in
spreading factor and length: 50 Hz SF8, 150 Hz SF7, 250 Hz SF6 (8 bytes),
500 Hz SF5 (8 bytes), 100 Hz Full SF7 (13 bytes). 333 Hz Full (SF5) is not handled.

How the SX1280's "long interleaved 4/8" code lays out the bits was worked out by
the waybeam-sdr project from real 50 and 250 Hz packets. This is a separate
implementation of that description. SF7 follows the SF8 pattern; the 13-byte
length is an assumption until a real packet confirms it.
SF5 uses "long interleaved 4/6". Worked out here from raw recordings of a TX16S MK3: 4/8 without its last two
check bits. 32 of 32 packets without a wrong bit had the same ExpressLRS checksum seed. The four bits left over in
the last symbol at SF6 and SF5 repeat bits 1 to 4 of the packet, in the same recordings.
"""
import numpy as np

BW = 812500.0
FS = 2 * BW  # two samples a chip
# name: SF, bytes, leading symbols short of two bits, extra up-chirps after the down-chirps
MODES = {"50Hz": (8, 8, 8, 0), "150Hz": (7, 8, 8, 0), "250Hz": (6, 8, 0, 2), "500Hz": (5, 8, 0, 2), "100HzFull": (7, 13, 8, 0)}
WHITEN = [0xFF, 0xFE, 0xFC, 0xF8, 0xF0, 0xE1, 0xC2, 0x85, 0x0B, 0x17, 0x2F, 0x5E, 0xBC]
TYPES = {0: "RC", 1: "DATA", 2: "SYNC", 3: "type3"}


def _hamming(n):
    d0, d1, d2, d3 = n & 1, n >> 1 & 1, n >> 2 & 1, n >> 3 & 1
    return (d0 << 7 | d1 << 6 | d2 << 5 | d3 << 4
            | (d0 ^ d1 ^ d2) << 3 | (d1 ^ d2 ^ d3) << 2 | (d0 ^ d1 ^ d3) << 1 | (d0 ^ d2 ^ d3))


CODE = [_hamming(n) for n in range(16)]
DIST = np.array([[bin(w ^ c).count("1") for c in CODE] for w in range(256)])
DIST6 = np.array([[bin((w ^ c) & 0xFC).count("1") for c in CODE] for w in range(256)])


def code_bits(mode):
    return 6 if MODES[mode][0] == 5 else 8


def layout(mode):
    sf, size, short, extra = MODES[mode]
    left = 2 * code_bits(mode) * size - short * (sf - 2)
    return sf, size, short, extra, short + -(-left // sf)


def crc(data, seed, bits, poly):
    """ExpressLRS Crc2Byte."""
    top, mask = 1 << (bits - 1), (1 << bits) - 1
    for byte in data:
        seed ^= byte << (bits - 8)
        for _ in range(8):
            seed = (seed << 1) ^ (poly if seed & top else 0)
        seed &= mask
    return seed


def _undo(length, bits, poly):
    return {crc(bytes(length), seed, bits, poly): seed for seed in range(1 << bits)}


_TABLES = {}


def seeds(packet):
    """Checksum seeds that would make this packet valid, most likely first.

    The seed is binding-ID bytes 4 and 5, mixed with the ELRS version number:
    3.x puts it in the low byte, 4.x in the high byte. In 3.x with "Wide"
    switches, stick packets also count 1..hop interval in the checksum.
    4.x mixes a packet counter into the low byte, except for SYNC.
    """
    if len(packet) == 13:
        bits, poly, body, sent = 16, 0x3D65, packet[:11], packet[11] | packet[12] << 8
        heads = [body[0]]
    else:
        bits, poly, body, sent = 14, 0x2E57, packet[:7], (packet[0] >> 2) << 8 | packet[7]
        heads = [body[0] & 3] + ([k << 2 for k in range(1, 5)] if body[0] & 3 == 0 else [])
    if bits not in _TABLES:
        _TABLES[bits] = _undo(len(body), bits, poly)
    return [_TABLES[bits][crc(bytes([h, *body[1:]]), 0, bits, poly) ^ sent] for h in heads]


def sync_seed(packet):
    """(seed, version) if this is a SYNC packet whose checksum fits the binding-ID bytes inside it, else None."""
    if packet[0] & 3 != 2:
        return None
    seed = seeds(packet)[0]
    mask = 0xFFFF if len(packet) == 13 else 0x3FFF
    for version, mix in ((3, 3), (4, 4 << 8)):
        if ((packet[5] << 8 | packet[6]) ^ mix) & mask == seed:
            return seed, version
    return None


def sticks(packet):
    """The first four channels, 0..1023, of an RC packet."""
    w = int.from_bytes(packet[1:6], "little")
    return [w >> 10 * c & 1023 for c in range(4)]


def to_symbols(data, mode):
    sf, size, short, _, count = layout(mode)
    words = []
    for byte, white in zip(data, WHITEN):
        words += [CODE[(byte ^ white) & 15], CODE[(byte ^ white) >> 4]]
    bits = [w >> (7 - b) & 1 for b in range(code_bits(mode)) for w in words]
    bits += bits[1:5] if sf < 7 else [0] * (sf * count)
    out = []
    for k in range(count):
        n = sf - 2 if k < short else sf
        gray = sum(bits.pop(0) << j for j in range(n))
        v = gray
        for j in range(1, n):
            v ^= gray >> j
        out.append(((v << 2 if k < short else v) + 1) % (1 << sf))
    return out


def to_bytes(symbols, mode):
    """(bytes, number of wrong bits put right). A lot of wrong bits means it was not a packet."""
    sf, size, short, _, _ = layout(mode)
    bits = []
    for k, s in enumerate(symbols):
        v, n = (s - 1) % (1 << sf), sf
        if k < short:
            v, n = (s + 1) % (1 << sf) >> 2, sf - 2  # nearest multiple of four
        g = v ^ v >> 1
        bits += [g >> j & 1 for j in range(n)]
    words = [sum(bits[2 * size * b + c] << (7 - b) for b in range(code_bits(mode))) for c in range(2 * size)]
    dist = DIST6 if code_bits(mode) == 6 else DIST
    nibbles = [int(np.argmin(dist[w])) for w in words]
    wrong = int(sum(dist[w].min() for w in words))
    return bytes((nibbles[2 * i] | nibbles[2 * i + 1] << 4) ^ WHITEN[i] for i in range(size)), wrong


def chirp(sf):
    n = 1 << sf
    k = np.arange(2 * n)
    return np.exp(1j * np.pi * (k * k / (4 * n) - k / 2))


def resample(x, fs_in, fs_out=FS):
    n = len(x)
    m = int(round(n * fs_out / fs_in))
    s, k = np.fft.fft(x), min(n, m) // 2
    out = np.zeros(m, complex)
    out[:k], out[-k:] = s[:k], s[-k:]
    return np.fft.ifft(out) * m / n


def modulate(data, mode, preamble=12):
    """A packet at FS, for tests."""
    sf, _, _, extra, _ = layout(mode)
    up, n = chirp(sf), 1 << sf
    def sym(v):
        k = (np.arange(2 * n) + 2 * v) % (2 * n)
        return up[k]
    parts = [sym(0)] * preamble + [sym(8), sym(16)] + [np.conj(up)] * 2 + [np.conj(up)[: n // 2]]
    return np.concatenate(parts + [sym(1)] * extra + [sym(v) for v in to_symbols(data, mode)])


def _tones(x, ref):
    """Tone position in chips and sharpness for each row of 2N samples."""
    n = x.shape[-1] // 2
    f = np.abs(np.fft.fft(x * ref, 8 * n))
    f = f[..., : 4 * n] + f[..., 4 * n:]  # 1/4-chip steps, one chip rate wide
    b = np.argmax(f, -1)
    return b / 4, np.take_along_axis(f, b[..., None], -1)[..., 0] / np.median(f, -1)


def _wrap(v, n):
    return (v + n / 2) % n - n / 2


def preambles(y, sf, run=5, sharp=4.0):
    """(start sample, chirp position) wherever `run` equal up-chirps follow each other."""
    n, w = 1 << sf, 2 << sf
    count = len(y) // w
    if count < run + 4:
        return []
    pos, q = _tones(y[: count * w].reshape(count, w), np.conj(chirp(sf)))
    out, k = [], 0
    while k + run <= count:
        same = np.abs(_wrap(pos[k: k + run] - pos[k], n)) < 1
        if same.all() and (q[k: k + run] > sharp).all():
            out.append((k * w, float(pos[k])))
            while k < count and abs(_wrap(pos[k] - out[-1][1], n)) < 1:
                k += 1
        else:
            k += 1
    return out


def _payload(y, start, up_pos, mode):
    sf, size, _, extra, count = layout(mode)
    n, w = 1 << sf, 2 << sf
    down_ref, up_ref = np.conj(chirp(sf)), chirp(sf)
    grid = [start + k * w for k in range(5, 24) if start + (k + 1) * w <= len(y)]
    if not grid:
        return None
    windows = np.array([y[g: g + w] for g in grid])
    dpos, dq = _tones(windows, up_ref)
    uq = _tones(windows, down_ref)[1]
    k = int(np.argmax(dq - uq))
    if dq[k] < uq[k]:
        return None
    # An up-chirp seen late by t chips reads cfo+t, a down-chirp cfo-t. The two
    # solutions are half a symbol apart; the real frequency error is small.
    total = _wrap(up_pos + dpos[k], n) / 2
    late = _wrap(up_pos - total, n)
    if abs(total) > n / 4:
        return None
    edge = grid[k] - int(round(2 * late))
    best = None
    for symbol in (-2, -1, 0, 1, 2):  # which down-chirp that was
        for fine in (0, -1, 1, -2, 2):
            sfd = edge + symbol * w + fine
            sync = sfd - 2 * w
            first = sfd + 2 * w + n // 2 + extra * w
            if sync < 0 or first + count * w > len(y):
                continue
            rows = np.array([y[a: a + w] for a in [sync, sync + w] + [first + j * w for j in range(count)]])
            pos, q = _tones(rows, down_ref)
            base = total + fine / 2
            if abs(_wrap(pos[0] - base - 8, n)) > 1.5 or abs(_wrap(pos[1] - base - 16, n)) > 1.5:
                continue
            base = base + (_wrap(pos[0] - base - 8, n) + _wrap(pos[1] - base - 16, n)) / 2
            data, wrong = to_bytes([int(round(v - base)) % n for v in pos[2:]], mode)
            if best is None or wrong < best["wrong"]:
                best = dict(mode=mode, data=data, wrong=wrong, sample=int(sync), cfo=total / n * BW,
                            quality=float(np.median(q[2:])))
    return best


def decode(x, fs=2e6, modes=MODES, max_wrong=3):
    """(packets, preambles seen) in complex baseband x centred near the channel."""
    y = resample(np.asarray(x, complex) - np.mean(x), fs)
    packets, seen = [], []
    for inverted in (False, True):
        z = np.conj(y) if inverted else y
        for sf in sorted({MODES[m][0] for m in modes}):
            for start, pos in preambles(z, sf):
                seen.append((sf, inverted, start / FS))
                tries = [_payload(z, start, pos, m) for m in modes if MODES[m][0] == sf]
                tries = [t for t in tries if t]
                if not tries:
                    continue
                t = min(tries, key=lambda t: t["wrong"] / len(t["data"]))
                if t["wrong"] <= max_wrong:
                    t.update(inverted=inverted, time=t.pop("sample") / FS)
                    packets.append(t)
    return sorted(packets, key=lambda p: p["time"]), seen
