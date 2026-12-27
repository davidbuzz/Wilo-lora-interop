#!/usr/bin/env python3
"""Checks on a listen.py recording: stitch.py OUT.npz

1. Fine frequency error, from the phase slope against the expected frame.
2. Control: how well the captures match a different message.
3. Rebuild one whole frame from the slices and run the firmware's receiver code on it.
   The expected frame is used only to find each slice's place, phase and frequency.
"""
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
path = sys.argv[1]
sys.argv = ["listen.py", "analyse", path]
source = (ROOT / "tools/listen.py").read_text().split("\np = argparse")[0]
exec(compile(source.replace("__file__", repr(str(ROOT / "tools/listen.py"))), "listen.py", "exec"))
from channel import HOST, BW as BW_HZ

d = np.load(path)
bw, text = int(d["bw"]), str(d["text"])
ref = reference(bw, text)
wrong = reference(bw, "".join(chr(ord(c) ^ 5) for c in text))
period = len(ref)
frame = period - round(GAP * 2e6)
clean = [r for r in d["got"] if np.abs(r.astype(int)).max() < 120]
print(f"{len(clean)} of {len(d['got'])} captures are free of clipping")

total, weight, fine, right_score, wrong_score = np.zeros(period, complex), np.zeros(period), [], [], []
for raw in clean:
    c = baseband(raw)
    score, k, cfo = match(c, ref)
    whole_k = int(round(k))
    c = shift(c, whole_k - k)[4:-4]  # onto the frame's sample grid
    where = (whole_k + 4 + np.arange(len(c))) % period
    t = np.arange(len(c)) / 2e6
    c = c * np.exp(-2j * np.pi * cfo * t)
    if k > 16.25 * 128 / BW_HZ[bw] * 2e6 and k + len(c) < frame:  # wholly inside header and payload
        right_score.append(score)
        wrong_score.append(match(baseband(raw), wrong)[0])
    if abs(cfo) > 3000:  # a preamble slice matched one chirp away; its place is ambiguous
        continue
    z = c * np.conj(ref[where])
    parts = np.array([p.sum() for p in np.array_split(z, 8)])
    slope = np.angle(np.sum(parts[1:] * np.conj(parts[:-1]))) / (2 * np.pi * len(c) / 8 / 2e6)
    fine.append(cfo + slope)
    c = c * np.exp(-2j * np.pi * slope * t)
    gain = np.sum(c * np.conj(ref[where])) / np.sum(np.abs(ref[where]) ** 2)
    np.add.at(total, where, c / gain)
    np.add.at(weight, where, 1)

print(f"fine frequency error: median {np.median(fine):+.0f} Hz, spread {np.std(fine):.0f} Hz")
if right_score:
    print(f"payload slices: {100 * np.median(right_score):.1f}% match the sent text, {100 * np.median(wrong_score):.1f}% a different text ({len(right_score)} slices)")
print(f"frame covered: {100 * np.mean(weight[:frame] > 0):.1f}%, {np.mean(weight[:frame]):.1f} slices deep on average")

whole = np.where(weight > 0, total / np.maximum(weight, 1), 0)
whole = np.concatenate([np.zeros(800), whole, np.zeros(800)])
spectrum, m = np.fft.fft(whole), len(whole)
wide = np.zeros(m * 8, complex)
wide[: m // 2], wide[-(m - m // 2):] = spectrum[: m // 2], spectrum[-(m - m // 2):]
x = np.fft.ifft(wide) * 8
x = np.conj(x * np.exp(2j * np.pi * np.arange(len(x)) * OFFSET / FS)) * 100
x = x + np.random.default_rng(0).normal(size=(len(x), 2)) @ [1, 1j]
i, q = (np.clip(np.rint(v), -512, 511).astype(np.int32) & 1023 for v in (x.real, x.imag))
out = subprocess.run([HOST, "rx", str(bw), "0"], input=(i | q << 10).astype("<u4").tobytes(), capture_output=True, check=True).stdout.decode()
print(out.strip())
for line in out.splitlines():
    if line.startswith("PACKET"):
        print("decoded:", bytes.fromhex(line.split("hex=")[1]))
