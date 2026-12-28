#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Pico 2 W against the ESP32-S3 (firmware esp32s3-lora24, on USB), both on 2439.5 MHz.
usage: air_test.py rx|tx [frames] [pico commands such as "/gain 3" ...]
rx: the S3 sends numbered texts at its lowest power, the Pico must print them with a good CRC.
tx: the Pico sends numbered texts, at -4 dBm unless told otherwise, the S3 must print them."""
import glob, re, sys, time
import serial
way, count = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 20
def port(kind, baud):
    s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-%s*" % kind)[0]; s.baudrate = baud; s.timeout = .05
    if kind == "Silicon": s.dtr = False; s.rts = False
    s.open(); return s
def ask(s, t, wait=.4):
    s.write(t.encode() + b"\n"); time.sleep(wait); a = s.read(s.in_waiting or 1).replace(b"\0", b"").decode(errors="replace"); print("  >", t, "|", a.strip()[-420:]); return a
s3 = port("Silicon", 2000000); time.sleep(2.5); s3.reset_input_buffer()
pico = port("Raspberry", 115200); time.sleep(.5); print(pico.read(pico.in_waiting or 1).decode(errors="replace"))
ask(s3, "INFO"); ask(s3, "CHAT", 1); ask(s3, "/backoff 80", .6); ask(s3, "/repeat 1", .6); ask(s3, "/status", .6)
for c in sys.argv[3:]: ask(pico, c)
a, b = (s3, pico) if way == "rx" else (pico, s3)
got, sent, raw, tag = set(), [], b"", "T%04X" % (int(time.time()) & 0xffff)
def collect(seconds):
    global raw
    end = time.time() + seconds
    while time.time() < end: raw += b.read(b.in_waiting or 1); a.read(a.in_waiting) if a.in_waiting else None
for k in range(count):
    a.write(("%s frame %03d Pico 2 W and S3\n" % (tag, k)).encode()); collect(.35)
collect(1.5); text = raw.replace(b"\0", b"").decode(errors="replace")
lines = [l for l in text.splitlines() if tag in l]
for l in lines[:4]: print("   ", l[:200])
got = {int(m) for m in re.findall(tag + r" frame (\d{3}) Pico 2 W and S3", text)}
if not lines: print("   what came:", text[:600])
print("%s: %d of %d texts arrived whole" % (way, len(got), count))
ask(pico, "/status"); ask(s3, "/status", .6); ask(s3, "/exit", .5)
