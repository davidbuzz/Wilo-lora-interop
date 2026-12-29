#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Runs the C code of the transmitter and the receiver on a PC, with a simulated radio in between."""
import ctypes, pathlib, subprocess, sys, tempfile
import numpy as np
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools")); import elrs_phy
here = pathlib.Path(__file__).resolve().parent; src = here.parent / "src"
s3 = here.parents[1] / "esp32s3-lora24/main/common"; tmp = pathlib.Path(tempfile.mkdtemp())
def lib(name, files, inc, *defs):
    out = tmp / name
    subprocess.run(["gcc", "-O2", "-Wall", "-shared", "-fPIC", *defs, *[f"-I{i}" for i in inc], *map(str, files), "-lm", "-o", str(out)], check=True)
    return ctypes.CDLL(str(out))
pico = lib("pico.so", [here/"host.c", src/"tones.c", src/"lora_in.c", src/"lora_codec.c"], [src, s3], "-Wno-unused-function")
esp = lib("s3.so", [here/"s3.c", s3/"lora_wave.c", s3/"lora_rx.c", s3/"lora_codec.c"], [s3], "-DLORA_HOST_TEST", "-Wno-unused-function")
rng = np.random.default_rng(5); FS = 40e6; fails = 0
def ptr(a): return a.ctypes.data_as(ctypes.c_void_p)
def pico_tx(data, half, inv, cr=1, sync=0x12):
    iq = np.zeros(2*40*70000, np.int16)
    n = pico.host_tx(data, len(data), cr, half, sync, inv, ptr(iq)); assert n, "a piece would be cut"
    x = iq[:80*n].astype(float); return (x[::2]+1j*x[1::2])/950, (3.5 if half & 1 else 3)*1e6
def s3_tx(data, inv, cr=1):
    w = np.zeros(40*70000, np.uint32); n = esp.s3_tx(data, len(data), cr, inv, ptr(w)); w = w[:n].astype(np.int64)
    s = lambda v: (v & 1023) - 1024*((v & 1023) > 511)
    return (s(w)+1j*s(w >> 10))/180, 2.5e6
def channel(x, carrier, to, ppm=0., snr=None):
    """carrier: the signal's middle in x. Moves it to `to` + the offset. snr: dB in 812.5 kHz."""
    x = np.concatenate([np.zeros(30011), x, np.zeros(40000)]); n = np.arange(len(x))
    if ppm:
        at = n*(1+ppm*1e-6); x = x*np.exp(-2j*np.pi*carrier/FS*n)
        x = np.interp(at, n, x.real)+1j*np.interp(at, n, x.imag); carrier_now = 0.
    else: carrier_now = carrier
    x = x*np.exp(2j*np.pi*(to-carrier_now+2440*ppm)/FS*n)
    if snr is not None:
        s = np.sqrt(10**(-snr/10)*FS/812500/2); x = x+s*(rng.normal(size=len(x))+1j*rng.normal(size=len(x)))
    k = np.sinc(np.arange(-60, 61)*2*2.2e6/FS)*np.hamming(121)      # about the narrow receive filter
    return np.convolve(x, k/k.sum(), "same")
def chip(x, half, level=200., dc=20):
    """as chip.c: every 10th sample, turned back, fours added, 8 bits"""
    off = 1 if half & 1 else 2; y = np.round((x[::10]*level).real+dc)+1j*np.round((x[::10]*level).imag-dc)
    y = y[:len(y)//4*4]*np.exp(-2j*np.pi*off/8*np.arange(len(y)//4*4)); y = y.reshape(-1, 4).sum(1)/8
    o = np.empty(2*len(y), np.uint8); o[::2] = np.clip(np.floor(y.real), -128, 127)+128; o[1::2] = np.clip(np.floor(y.imag), -128, 127)+128
    return o
def pico_rx(o, inv, sync=0x12):
    out = np.zeros(256, np.uint8); info = np.zeros(2, np.int32)
    n = pico.host_rx(ptr(o), len(o)//2, sync, inv, ptr(out), ptr(info)); return n, bytes(out[1:1+int(out[0])]), info
def s3_rx(x, inv):
    y = x[::10]*2000; o = np.empty(2*len(y), np.int16); o[::2] = y.real; o[1::2] = y.imag
    out = np.zeros(256, np.uint8); n = esp.s3_rx(ptr(o), len(y), inv, ptr(out)); return n, bytes(out[1:1+int(out[0])])
def check(name, ok, more=""):
    global fails; fails += not ok; print("ok  " if ok else "FAIL", name, more)
msg = b"Pico 2 W LoRa test 5"
for inv in 0, 1:
    for half in 4879, 4880:
        x, c = pico_tx(msg, half, inv); lo = .5e6 if half & 1 else 1e6
        n, t, i = pico_rx(chip(channel(x, c, lo), half), inv); check(f"pico -> pico iq={inv} {half/2} MHz", n == 1 and t == msg, f"quality {i[1]}")
    x, c = s3_tx(msg, inv); n, t, i = pico_rx(chip(channel(x, c, .5e6), 4879), inv); check(f"S3 -> pico iq={inv}", n == 1 and t == msg, f"quality {i[1]}")
    x, c = pico_tx(msg, 4879, inv); n, t = s3_rx(channel(x, c, .5e6), inv); check(f"pico -> S3 iq={inv}", n == 1 and t == msg)
heads = {0: set(), 1: set()}
for k in range(10):
    p = bytes(rng.integers(0, 256, 8, dtype=np.uint8)); iq = np.zeros(2*40*5900, np.int16); h = np.zeros(2560, np.uint16); inv = k & 1
    n = pico.host_elrs_tx(p, inv, ptr(iq), ptr(h)); heads[inv].add(h.tobytes()); y = iq[:80*n].astype(float); y = (y[::2]+1j*y[1::2])/950
    o = chip(channel(y, -2.6e6, .5e6), 4879); out = np.zeros(8, np.uint8); info = np.zeros(2, np.int32)
    good = pico.host_elrs_rx(ptr(o), len(o)//2, inv, ptr(out), ptr(info), 0); check(f"ExpressLRS packet iq={inv}", n == 5869 and good == 1 and bytes(out) == p, f"quality {info[1]}, offset {info[0]} Hz")
for which, mode, preamble in (0, "150Hz", 12), (1, "250Hz", 14), (2, "500Hz", 12):
    for snr in None, 5, 0, -3:
        good, bad = 0, 0
        for k in range(20):
            p = bytes(rng.integers(0, 256, 8, dtype=np.uint8)); y = elrs_phy.resample(np.pad(elrs_phy.modulate(p, mode, preamble), 200), elrs_phy.FS, FS)
            if k & 1: y = np.conj(y)
            o = chip(channel(y, 0, .5e6, rng.uniform(-10, 10), snr), 4879, 60); out = np.zeros(8, np.uint8); info = np.zeros(2, np.int32)
            n = pico.host_elrs_rx(ptr(o), len(o)//2, k & 1, ptr(out), ptr(info), which); good += n == 1 and bytes(out) == p
        print(f"     {mode} at SNR {snr}: {good} of 20, quality {info[1]}, offset {info[0]}"); fails += snr in (None, 5) and good < 19
for which, mode, preamble, air in (0, "150Hz", 12, 5869), (1, "250Hz", 14, 3328), (2, "500Hz", 12, 1507):
    for k in range(10):          # the answer, against the reference's own waveform and decoder
        p = bytes(rng.integers(0, 256, 8, dtype=np.uint8)); iq = np.zeros(2*40*5900, np.int16); inv = k & 1
        n = pico.host_elrs_answer(p, inv, ptr(iq), which); y = iq[:80*n].astype(float); y = (y[::2]+1j*y[1::2])/950
        y = y*np.exp(2j*np.pi*2.6e6/FS*np.arange(len(y))); ref = elrs_phy.resample(np.pad(elrs_phy.modulate(p, mode, preamble), 200), elrs_phy.FS, FS)
        if inv: ref = np.conj(ref)
        # place it by the preamble; then symbol by symbol, in quarters, as LoRa leaves the phase between symbols open
        q = round(FS*(1 << (7-which))/812500/4); w = 40*q; lead = round(200*FS/elrs_phy.FS)-240      # the padding, 200 samples
        c = np.correlate(ref[lead:lead+w+480:8], y[:w:8]); at = lead+8*int(np.abs(c).argmax()); parts = []
        for j in range(at, at+(air-1)*40-q, q):
            u, v = ref[j:j+q], y[j-at:j-at+q]; parts.append(abs(np.vdot(u, v))/np.sqrt((abs(u)**2).sum()*(abs(v)**2).sum()+1e-9))
        like = np.mean(parts)
        o = chip(channel(y, 0, .5e6), 4879); out = np.zeros(8, np.uint8); info = np.zeros(2, np.int32)
        good = pico.host_elrs_rx(ptr(o), len(o)//2, inv, ptr(out), ptr(info), which)
        check(f"answer {mode} iq={inv}", n == air and good == 1 and bytes(out) == p and like > .95, f"pieces {n}, decoded {good == 1 and bytes(out) == p}, like the reference {like:.3f}")
check("ExpressLRS preamble is the same in every packet", all(len(v) == 1 for v in heads.values()))
x, _ = pico_tx(msg, 4879, 1); check("wrong iq hears nothing", pico_rx(chip(channel(x, 3.5e6, .5e6), 4879), 0)[0] == 0)
for cr in 2, 3, 4:
    x, c = pico_tx(msg, 4879, 1, cr); n, t, i = pico_rx(chip(channel(x, c, .5e6), 4879), 1); check(f"CR 4/{4+cr}", n == 1 and t == msg)
for ppm in -30, -10, 10, 30:
    long = bytes(rng.integers(0, 256, 255, dtype=np.uint8))
    x, c = pico_tx(long, 4879, 1); n, t, i = pico_rx(chip(channel(x, c, .5e6, ppm), 4879), 1); check(f"255 bytes, {ppm} ppm", n == 1 and t == long, f"offset {i[0]} Hz, expected {2440*ppm}, quality {i[1]}")
for who in "pico", "S3":
    for snr in 0, -4, -6, -8:
        good = 0
        for k in range(20):
            x, c = pico_tx(msg, 4879, 1) if who == "pico" else s3_tx(msg, 1); lvl = 60/np.sqrt(1+10**(-snr/10)*3)*3
            n, t, _ = pico_rx(chip(channel(x, c, .5e6, rng.uniform(-10, 10), snr), 4879, lvl), 1); good += n == 1 and t == msg
        print(f"     {who} -> pico at SNR {snr} dB: {good} of 20"); fails += snr == 0 and good < 19
x, c = pico_tx(msg, 4879, 0); p = np.abs(np.fft.fft(x*np.hanning(len(x))))**2; f = np.fft.fftfreq(len(x), 1/FS)-c
band = lambda a, b: p[(np.abs(f) >= a) & (np.abs(f) < b)].sum(); tot = band(0, .5e6)
print(f"     spectrum: {10*np.log10(band(.5e6, 1.5e6)/tot):.1f} dBc at 0.5 to 1.5 MHz, {10*np.log10(band(1.5e6, 20e6)/tot):.1f} dBc beyond")
print("FAILED" if fails else "all passed"); sys.exit(bool(fails))
