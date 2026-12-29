#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Raw recordings for the README's pictures: the Pico 2 W (lora_hop_tx) as heard by the ESP32-S3 (FOLLOW firmware).

usage: record_waterfalls.py out.npz [seconds]     Transmits nothing itself; keep other radios off.
Each recording is 12 ms of one channel at 2 MS/s. The Pico is there about once in 40; the best of each rate are kept.
"""
import glob, re, sys, time, zlib
import numpy as np
import serial

N, KEEP = 24576, 4
SF = {5: 500, 6: 250, 7: 150}


def rate_of(x):
    """Packet rate and strength: the chirp slope that gathers the power into the fewest frequencies."""
    best = (0, 0)
    for sf in SF:
        n = round(2e6 * 2**sf / 812500)
        t = np.arange(n) / 2e6
        for sign in (1, -1):
            chirp = np.exp(sign * 1j * np.pi * 812500**2 / 2**sf * t**2)
            peaks = []
            for a in range(0, len(x) - n, n):
                p = abs(np.fft.fft(x[a:a + n] * chirp))**2
                peaks.append(p.max() / (p.sum() + 1e-9))
            best = max(best, (np.mean(np.sort(peaks)[-len(peaks) // 4:]), sf))
    return best


def main():
    out, seconds = sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 200
    s = serial.Serial()
    s.port, s.baudrate, s.timeout, s.dtr, s.rts = glob.glob("/dev/serial/by-id/usb-Silicon*")[0], 2000000, 1, False, False
    s.open()
    s.rts = True
    time.sleep(.2)
    s.rts = False
    time.sleep(1.5)
    s.write(b"\nMODEMOFF\n")
    time.sleep(.5)
    s.read_all()
    kept, tried, start = {r: [] for r in SF.values()}, 0, time.time()
    while time.time() - start < seconds:
        channel = 41
        s.write(b"ELRSCAP %d %d\n" % (channel, N))
        end = time.time() + 2
        while time.time() < end:
            m = re.search(rb"BBDATA (\d+) 2000000 ([0-9a-f]+)\s*$", s.readline())
            if not m:
                continue
            d = s.read(2 * N)
            tried += 1
            if len(d) == 2 * N and zlib.crc32(d) == int(m[2], 16):
                iq = np.frombuffer(d, np.int8).reshape(-1, 2)
                x = iq[:, 0] + 1j * iq[:, 1]
                q, sf = rate_of(x - x.mean())
                if q > .3:
                    row = kept[SF[sf]]
                    row.append((q, iq))
                    row.sort(key=lambda r: -r[0])
                    del row[KEEP:]
                    print("%.0f s: %d Hz, %.2f" % (time.time() - start, SF[sf], q), flush=True)
            break
    print(tried, "recordings;", {k: len(v) for k, v in kept.items()}, "kept")
    np.savez_compressed(out, **{"rate%d" % k: np.array([iq for _, iq in v]) for k, v in kept.items() if v})


main()
