#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Work out which channel each logged ELRS 3.x packet was sent on.

  elrs_channels.py LOG [--freq 2439]

A SYNC packet tells the radio's place in its hop order. The order comes from
binding-ID bytes 2 to 5; SYNC gives 3 to 5, and byte 2 is found by trying all
values and keeping the one that puts the packets on the fewest channels.
"""
import argparse
import bisect
import collections

import numpy as np

import elrs_phy

COUNT, SYNC, PERIOD, HOP = 80, 41, 6.6666, 4


def order(seed):
    seq = []
    for i in range(240):
        k = i % COUNT
        seq.append(SYNC if k == 0 else 0 if k == SYNC else k)
    for i in range(240):
        if i % COUNT:
            seed = (214013 * seed + 2531011) % 2**31
            j = i // COUNT * COUNT + (seed >> 16) % (COUNT - 1) + 1
            seq[i], seq[j] = seq[j], seq[i]
    return seq


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("log")
p.add_argument("--freq", type=int, default=2439)
a = p.parse_args()
rows = []
for line in open(a.log):
    _, ms, inv, cfo, quality, wrong, data, _ = line.split()
    if int(wrong) <= 3:
        rows.append((int(ms), int(cfo), int(quality) / 10, bytes.fromhex(data)))
syncs = [(t, b) for t, _, _, b in rows if elrs_phy.sync_seed(b)]
if not syncs:
    raise SystemExit("no SYNC packet in this log")
times = [t for t, _ in syncs]
uid = syncs[0][1][4:7]
place = []
for t, cfo, quality, b in rows:
    k = bisect.bisect(times, t)
    near = min(syncs[max(0, k - 1): k + 1], key=lambda s: abs(s[0] - t))
    nonce = near[1][2] + round((t - near[0]) / PERIOD)
    place.append((near[1][1] + nonce // HOP - near[1][2] // HOP) % 240)
best = None
for uid2 in range(128):  # its top bit has no effect
    seq = order((uid2 << 24 | uid[0] << 16 | uid[1] << 8 | (uid[2] ^ 3)))
    hist = collections.Counter(seq[i] for i in place)
    score = sum(v * v for v in hist.values())
    if best is None or score > best[0]:
        best, second = (score, seq, hist), best
    elif second is None or score > second[0]:
        second = (score,)
_, seq, hist = best
print(f"{len(rows)} packets, {len(syncs)} SYNC; fit {best[0]} against {second[0]} for the next best hop order")
print(f"S3 frequency {a.freq} MHz, listening at {a.freq + 2.5} MHz")
print("channel   MHz     from S3 frequency  packets  offset kHz  quality")
for ch, n in sorted(hist.items()):
    if n < max(3, len(rows) / 200):
        continue
    these = [r for r, i in zip(rows, place) if seq[i] == ch]
    print(f"{ch:5d}   {2400.4 + ch:.1f}   {2400.4 + ch - a.freq:+6.1f} MHz        {n:5d}    {np.median([r[1] for r in these]) / 1e3:+6.0f}      {np.median([r[2] for r in these]):3.0f}%")
