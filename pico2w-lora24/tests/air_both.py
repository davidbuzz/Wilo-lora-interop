#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""lora_trx on the Pico 2 W against the ESP32-S3, taking turns. usage: air_both.py [rounds]"""
import glob, os, re, sys, time
import serial
def port(kind, baud):
    s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-%s*" % kind)[0]; s.baudrate = baud; s.timeout = .02
    if kind == "Silicon": s.dtr = False; s.rts = False
    s.open(); return s
s3 = port("Silicon", 2000000); time.sleep(2.5); pico = port("Raspberry", 115200); time.sleep(.5); buf = {s3: "", pico: ""}
def pump(seconds, until=None, where=None):
    end = time.time() + seconds
    while time.time() < end:
        for p in buf: buf[p] += p.read(p.in_waiting or 1).replace(b"\0", b"").decode(errors="replace")
        if until and until in buf[where]: pump(.02); return True
    return not until
def cmd(p, t, wait=.4):
    buf[p] = ""; p.write(t.encode() + b"\n"); pump(wait); return buf[p].strip()
def run(name, n, size):
    good = {"S3 to Pico": 0, "Pico to S3": 0}
    for k in range(n):
        for a, b, way in (s3, pico, "S3 to Pico"), (pico, s3, "Pico to S3"):
            t = "%s%04X %s" % ("P" if a is pico else "S", int.from_bytes(os.urandom(2), "big"), "x" * 300); t = t[:size]
            buf[b] = ""; a.write(t.encode() + b"\n"); ok = pump(1.2, t, b)
            line = next((l for l in buf[b].splitlines() if t in l), ""); good[way] += ok and "crc=ok" in line
            if not k: print("   ", line[:150])
    print("%s, %d bytes: %s" % (name, size, ", ".join("%s %d of %d" % (w, g, n) for w, g in good.items())), flush=True)
n = int(sys.argv[1]) if len(sys.argv) > 1 else 100
cmd(s3, "CHAT", 1); cmd(s3, "/backoff 80", .6); cmd(s3, "/repeat 1", .6); cmd(pico, "/gain 1")
run("inverted iq, 2439.5 MHz", n, 32); run("inverted iq, 2439.5 MHz", n // 5, 250)
cmd(s3, "/iq 0", .8); cmd(pico, "/iq 0"); run("normal iq, 2439.5 MHz", n // 5, 32)
print("   ", cmd(s3, "/chan 12", .8)[-250:]); cmd(pico, "/freq 2469.5"); run("normal iq, channel 12", n // 5, 32)
cmd(s3, "/chan 6", .8); cmd(s3, "/iq 1", .8); print(cmd(pico, "/status")); print(cmd(s3, "/status", .8)[-500:]); cmd(s3, "/exit")
