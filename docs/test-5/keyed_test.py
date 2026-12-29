#!/usr/bin/env python3
"""S3 sends SF7/812.5 kHz LoRa at 2439.5 MHz, lowest power, at known times; the Pico 2 W records 250 kS/s.
Seconds 0-2 silent, 2-6 one message per second, 6-8 silent. usage: keyed_test.py OUT.npy [pico gain 0-7]"""
import glob, os, sys, time, threading
import numpy as np, serial
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../external/cyw43-fun/examples/sdr"))
from rtl_tcp import Radio, RATE
gain = sys.argv[2] if len(sys.argv) > 2 else "2"
s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-Silicon*")[0]; s.baudrate = 2000000; s.timeout = .3
s.dtr = False; s.rts = False; s.open(); time.sleep(2.5); s.reset_input_buffer()
def cmd(t, w=.35):
    s.write(t.encode() + b"\n"); time.sleep(w); a = s.read(s.in_waiting).replace(b"\0", b"").decode(errors="replace"); print(">", t, "|", a.strip()[:230]); return a
cmd("INFO"); cmd("CHAT", 1); cmd("/backoff 80", .6); cmd("/repeat 8", .6)
r = Radio(glob.glob("/dev/serial/by-id/usb-Raspberry_Pi_Pico*")[0]); time.sleep(.3)
r.send("G " + gain); r.send("F 2439500000"); r.read(50000)
sent = []
def key(t0):
    for k in range(4):
        time.sleep(max(0, t0 + 2 + k - time.time())); sent.append(time.time() - t0); s.write(b"PICO2W TEST %d 2439.5 MHZ SF7 BW812 LORA\n" % k)
t0 = time.time(); th = threading.Thread(target=key, args=(t0,)); th.start()
x = r.read(8 * RATE); th.join(); g = r.gaps; print(r.ask("?")); r.send("S")
print("S3:", s.read(s.in_waiting).replace(b"\0", b"")[:300]); cmd("/exit")
x = x - x.mean(); np.save(sys.argv[1], x.astype(np.complex64)); print("gaps", g, "keyed at", np.round(sent, 2))
SL = 812500.0**2 / 128; n = 12; t = (np.arange(n) - 5.5) / RATE; p = abs(x)**2
e = np.convolve(p, np.ones(n), "same") * n + 1e-9
for name, sg in (("up", 1), ("down", -1)):
    c = abs(np.convolve(x, np.conj(np.exp(1j * np.pi * sg * SL * t * t))[::-1], "same"))**2 / e
    hit = (c > .8) & (e > n * n * 4 * np.median(p)); on = np.flatnonzero(np.diff(hit.astype(int)) == 1) / RATE
    print("%-4s slices per 0.5 s:" % name, np.histogram(on, np.arange(0, 8.5, .5))[0])
    if name == "up" and len(on) > 20:
        d = np.diff(on) * 1e6; d = d[(d > 100) & (d < 220)]; print("spacing us: median %.1f of %d (SF7 at 812.5 kHz: 157.5)" % (np.median(d), len(d)))
print("0.1 s power dB:", np.round(10 * np.log10(p[: len(p) // 25000 * 25000].reshape(-1, 25000).mean(1))).astype(int))
