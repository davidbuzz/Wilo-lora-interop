#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the README's signal pictures from recordings in captures/ into docs/images/. Needs numpy and matplotlib.

waterfall-s3.png     1 ms of the ESP32-S3's LoRa, recorded by a classic ESP32 (2026-12-28, lowest-power-812-fixed-gain.npz)
waterfall-rates.png  the Pico 2 W's ExpressLRS at three rates, recorded by the ESP32-S3 (record_waterfalls.py)
hops.png             packets the Pico 2 W received from the ESP32-S3 (record_hops.py)
"""
import os
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BACK, INK, SOFT, DOT = "#0d1117", "#efefef", "#9c9c9c", "#338ced"
plt.rcParams.update({
    "figure.facecolor": BACK, "axes.facecolor": BACK, "savefig.facecolor": BACK, "font.size": 13, "text.color": INK,
    "axes.labelcolor": SOFT, "xtick.color": SOFT, "ytick.color": SOFT, "axes.edgecolor": "#30363d",
    "axes.spines.top": False, "axes.spines.right": False, "axes.titlelocation": "left", "axes.titlecolor": INK})


def load(name):
    return np.load(os.path.join(ROOT, "captures", name))


def save(fig, name):
    fig.savefig(os.path.join(ROOT, "docs", "images", name), dpi=110)
    plt.close(fig)


def spectrum(x, rate, window, step, size=1024):
    """Power in dB over the median, and the time and frequency of its edges (us, MHz)."""
    rows = np.lib.stride_tricks.sliding_window_view(x, window)[::step] * np.hanning(window)
    p = np.fft.fftshift(abs(np.fft.fft(rows, size, axis=1))**2, axes=1).T
    p = 10 * np.log10(p + 1e-3)
    return p - np.median(p), (window / 2 / rate, (len(x) - window / 2) / rate, -rate / 2, rate / 2)


def waterfall(ax, x, rate, window, step, low, high, middle):
    p, (a, b, f0, f1) = spectrum(x, rate, window, step)
    im = ax.imshow(p, origin="lower", aspect="auto", extent=(a / 1000, b / 1000, f0 - middle, f1 - middle),
                   cmap="inferno", vmin=low, vmax=high, interpolation="bilinear")
    ax.set_ylim(-.55, .55)
    ax.set_yticks([-.4, 0, .4])
    return im


def s3():
    iq = load("lowest-power-812-fixed-gain.npz")["got"][3]
    x = iq[:, 0] + 1j * iq[:, 1]
    fig, ax = plt.subplots(figsize=(12, 3.6), layout="constrained")
    waterfall(ax, x - x.mean(), 16, 512, 24, 6, 54, -2.5)
    ax.set(xlabel="Time, ms", ylabel="MHz from the middle", title="Real LoRa from an ESP32-S3's Wi-Fi radio, recorded over the air")
    save(fig, "waterfall-s3.png")


def rates():
    z = load("2026-12-29-pico-elrs-waterfalls.npz")
    fig, axes = plt.subplots(3, 1, figsize=(12, 8), layout="constrained", sharex=True)
    for ax, (rate, sf) in zip(axes, ((150, 7), (250, 6), (500, 5))):
        iq = z["rate%d" % rate][0]
        x = iq[:, 0] + 1j * iq[:, 1]
        x = x - x.mean()
        p, _ = spectrum(x, 2, 128, 64, 256)
        middle = band(p)
        waterfall(ax, x, 2, 72, 6, 2, 32, middle)
        ax.set(ylabel="MHz", title="%d packets a second (SF%d)" % (rate, sf))
        ax.set_xlim(0, 12)
        ax.set_ylim(-.42, .5)
    axes[-1].set_xlabel("Time, ms")
    save(fig, "waterfall-rates.png")


def band(p):
    """Middle of the 0.8125 MHz that hold the most power."""
    f = np.linspace(-1, 1, p.shape[0], endpoint=False)
    power = (10**(p / 10)).mean(axis=1)
    middles = np.linspace(-.59, .59, 119)
    return middles[np.argmax([power[abs(f - m) < .406].sum() for m in middles])]


def hops():
    t, channel = np.loadtxt(os.path.join(ROOT, "captures", "2026-12-29-s3-to-pico-hops.csv"), delimiter=",", skiprows=1).T
    fig, ax = plt.subplots(figsize=(12, 5), layout="constrained")
    ax.scatter(t, 2400.4 + channel, s=9, color=DOT, linewidths=0)
    ax.set(xlabel="Time, seconds", ylabel="Channel, MHz", xlim=(0, t.max()), ylim=(2399, 2481),
           title="Each dot is a packet the Pico 2 W received from the ESP32-S3")
    ax.grid(color="#21262d", linewidth=.8)
    ax.set_axisbelow(True)
    save(fig, "hops.png")


if __name__ == "__main__":
    import sys
    for name in sys.argv[1:] or ("s3", "rates", "hops"):
        globals()[name]()
