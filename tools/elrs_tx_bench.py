#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test 6: the ESP32-S3 sends ExpressLRS packets, the Pico 2 W (lora_rx or lora_trx) listens and this checks them.
usage: elrs_tx_bench.py fixed [seconds] [channel ...]   the S3 stays on one channel
       elrs_tx_bench.py hop [channel ...]               the S3 hops; the Pico visits the channels, 6.8 s each
Every packet is compared with what the hop order, counter and sticks say it has to be."""
import argparse, glob, hashlib, pathlib, re, sys, time
import serial
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from elrs_phy import crc
a = argparse.ArgumentParser(); a.add_argument("way", choices=("fixed", "hop")); a.add_argument("numbers", nargs="*", type=int)
a.add_argument("--phrase", default="buzz-bench-test-6"); a.add_argument("--gain", type=int, default=1)
a.add_argument("--backoff", type=int, default=80); o = a.parse_args()
UID = hashlib.md5(('-DMY_BINDING_PHRASE="%s"' % o.phrase).encode()).digest()[2:6]
PERIOD, FIRST, RATIO = .006666, 3836, 4

def hop_order():
    seed = int.from_bytes(UID, "big") ^ 3; order = [41 if k % 80 == 0 else 0 if k % 80 == 41 else k % 80 for k in range(240)]
    for k in range(240):
        if k % 80:
            seed = (seed * 214013 + 2531011) & 0x7FFFFFFF; other = k // 80 * 80 + (seed >> 16) % 79 + 1
            order[k], order[other] = order[other], order[k]
    return order
ORDER = hop_order()

def packet(count):       # as elrs_send.h and etx_put() make it
    nonce, place = count & 255, count // 4 % 240
    if nonce % 16 == 0: return None
    if place % 80 == 0 and count % 4 == 1: body, head = bytes([2, place, nonce, RATIO << 1 | 7 << 4]) + UID[1:], 2
    else:
        w = (count * 3 & 1023) | (1023 - (count & 1023)) << 10 | 512 << 30
        body, head = bytes([0]) + w.to_bytes(5, "little") + b"\0", (count % 4 + 1) << 2
    c = crc(bytes([head]) + body[1:], ((UID[2] << 8 | UID[3]) ^ 3) & 0x3FFF, 14, 0x2E57)
    return bytes([body[0] | c >> 8 << 2]) + body[1:] + bytes([c & 255])
WHICH = {}
for n in range(3840 * 4):       # sticks repeat after 1024, hops after 960
    p = packet(n)
    if p: WHICH.setdefault(p, []).append(n)

def port(kind, baud):
    s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-%s*" % kind)[0]; s.baudrate = baud; s.timeout = .05
    if kind == "Silicon": s.dtr = False; s.rts = False
    s.open(); return s
s3 = port("Silicon", 2000000); time.sleep(3); pico = port("Raspberry", 115200)
def ask(p, t, wait=.4):
    p.reset_input_buffer(); p.write(t.encode() + b"\n"); time.sleep(wait); return p.read(p.in_waiting).replace(b"\0", b"").decode(errors="replace").strip()
def listen(channel, seconds):
    pico.write(b"/elrs %d\n" % channel); time.sleep(.15); pico.reset_input_buffer(); raw = b""; t0 = time.time(); marks = []
    while time.time() - t0 < seconds: raw += pico.read(pico.in_waiting or 1)
    out = []
    for l in raw.decode(errors="replace").splitlines():
        m = re.fullmatch(r"ELRS (\d+) (\d+) (\d+) (\d+) (-?\d+) ([0-9a-f]{16})", l.strip())
        if m and int(m[1]) == channel: out.append((int(m[2]), int(m[3]), int(m[4]), int(m[5]), bytes.fromhex(m[6])))
    return out
print("uid bytes 2..5:", UID.hex()); print(ask(s3, "/exit", 1)[-120:]); print(ask(s3, "CHAT", 1)[:140]); ask(s3, "/backoff %d" % o.backoff, .8); print(ask(s3, "/exit", .8)[-60:])
ask(pico, "/gain %d" % o.gain); bad = 0
def begin(seconds, channel):
    r = ask(s3, "ELRSTX %d %s %d" % (seconds, UID.hex(), channel), .8); print(r[-200:])
    if "ELRSTXON" not in r: sys.exit("the S3 did not start")
def judge(got, channel=None):
    """number right, spread of the arrival times in us. Right: the bytes are a packet of this sender, it came at the
    time its counter says, and, when hopping, the hop order puts that counter on this channel"""
    TURN = 3840 * 4; known = [(t, WHICH[p]) for t, _, _, _, p in got if p in WHICH]; best = (0, 0, {})
    for first, (t0, c0) in enumerate(known[:3]):        # one of the first three is surely right
        for start in c0:
            errs = []; others = {}
            for t, cs in known:
                slot = start + round((t - t0) / 1e6 / PERIOD); e = (t - t0) / 1e6 - (slot - start) * PERIOD
                sent = ORDER[slot // 4 % 240]
                if abs(e) > .001 or slot % TURN not in cs: others["bad time"] = others.get("bad time", 0) + 1
                elif channel is None or sent == channel: errs.append(e)
                else: others[sent - channel] = others.get(sent - channel, 0) + 1
            if len(errs) > best[0]: best = (len(errs), (max(errs) - min(errs)) * 1e6, others)
    return best
if o.way == "fixed":
    seconds = o.numbers[0] if o.numbers else 10
    for ch in o.numbers[1:] or [40]:
        begin(seconds + 3, ch); got = listen(ch, seconds); n, spread, _ = judge(got); want = seconds / PERIOD * 15 / 16
        print("channel %d, %d s: %d packets, %d right of %.0f sent (%.1f%%), arrival spread %.0f us, %d SYNC, bits put right %d, quality %s, offset %s Hz" % (ch, seconds, len(got), n, want, 100 * n / want, spread,
              sum(p[0] & 3 == 2 for *_, p in got), sum(g[1] for g in got if g[4] in WHICH), sorted(g[2] for g in got)[len(got) // 2] if got else "-", sorted(g[3] for g in got)[len(got) // 2] if got else "-"))
        time.sleep(3.5); print(s3.read(s3.in_waiting).replace(b"\0", b"").decode(errors="replace").strip()[-330:])
else:
    chans = o.numbers or list(range(80)); begin(min(600, int(len(chans) * 7) + 5), 80); total = right = 0; away = {}
    for ch in chans:
        got = listen(ch, 6.7); n, spread, others = judge(got, ch); mine = [c for c in range(FIRST, FIRST + 960) if ORDER[c // 4 % 240] == ch]
        # one full round of 960 slots, 6.4 s, holds every packet of this channel once
        want = sum(1 for c in mine if c % 16); right += min(n, want); total += want
        for k, v in others.items(): away[k] = away.get(k, 0) + v
        # the Pico's radio is read at 4 MS/s, so channels a multiple of 4 MHz away fold in
        fold = sum(v for k, v in others.items() if k != "bad time" and k % 4 == 0); rest = sum(others.values()) - fold
        print("channel %2d: %2d right of %d, spread %4.0f us, folded in from n x 4 MHz away %d, unexplained %d" % (ch, n, want, spread, fold, rest), flush=True)
    print("hopping: %d of %d packets right (%.1f%%), visited %d channels" % (right, total, 100 * right / total, len(chans)))
    print("other packets by MHz away from the channel listened to:", dict(sorted(away.items(), key=lambda x: (isinstance(x[0], str), x[0]))))
    s3.write(b"\n"); time.sleep(1.5); print(s3.read(s3.in_waiting).replace(b"\0", b"").decode(errors="replace").strip()[-330:])
ask(pico, "/elrs -1")
