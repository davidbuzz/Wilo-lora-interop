#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test 7: the Pico 2 W follows a hopping ExpressLRS transmitter. The ESP32-S3 is that transmitter here (Test 6).
usage: pico_hop_test.py [seconds] [learn]
Prints what the Pico reports, then compares its count of good packets with what the S3 sent while it followed.
learn: the Pico is told nothing and works out the binding ID and hop order from the air."""
import glob, hashlib, re, sys, time
import serial
seconds = int(next((x for x in sys.argv[1:] if x.isdigit()), 20)); learn = "learn" in sys.argv
UID = hashlib.md5(b'-DMY_BINDING_PHRASE="buzz-bench-test-6"').digest()[2:6].hex(); RATE = 1e6 / 6666 * 15 / 16
def port(kind, baud):
    s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-%s*" % kind)[0]; s.baudrate = baud; s.timeout = .05
    if kind == "Silicon": s.dtr = False; s.rts = False
    s.open(); return s
s3 = port("Silicon", 2000000); time.sleep(3); pico = port("Raspberry", 115200)
def ask(p, t, wait=.5):
    p.reset_input_buffer(); p.write(t.encode() + b"\n"); time.sleep(wait); return p.read(p.in_waiting).replace(b"\0", b"").decode(errors="replace").strip()
ask(s3, "/exit", 1); ask(s3, "CHAT", 1); ask(s3, "/backoff 80", .8); ask(s3, "/exit", .8)
ask(pico, "/gain 1"); ask(pico, "/packets 0"); print(ask(pico, "/status")[-400:])
r = ask(s3, "ELRSTX %d %s 80" % (seconds + 3, UID), .8); print(r[-120:])
if "ELRSTXON" not in r: sys.exit("the S3 did not start")
pico.reset_input_buffer(); pico.write(b"/hop %s\n" % (b"learn" if learn else UID.encode())); t0 = time.time(); raw = b""; seen = 0; rows = []
while time.time() - t0 < seconds:
    raw += pico.read(pico.in_waiting or 1); lines = raw.decode(errors="replace").splitlines(True)
    for l in lines[seen:]:
        if l.endswith("\n"):
            seen += 1; print("%6.2f %s" % (time.time() - t0, l.strip()))
            m = re.match(r"HOP (\w+) (?:rate=\d+ )?iq=\d uid=(\w+) packets=(\d+) .*total=(\d+)", l)
            if m: rows.append((time.time() - t0, m[1], m[2], int(m[4])))
print(ask(pico, "/status")[-400:]); ask(pico, "/elrs -1")
time.sleep(3.5); print(s3.read(s3.in_waiting).replace(b"\0", b"").decode(errors="replace").strip()[-330:])
follow = [r for r in rows if r[1] == "follow"]
if len(follow) < 3: sys.exit("the Pico did not follow")
a, b = follow[1], follow[-1]; want = (b[0] - a[0]) * RATE
print("following from %.1f s, uid %s (%s): %d of %.0f packets in %.1f s, %.1f%%" % (follow[0][0], b[2], "right" if int(b[2], 16) & 0x7fffffff == int(UID, 16) & 0x7fffffff else "WRONG", b[3] - a[3], want, b[0] - a[0], 100 * (b[3] - a[3]) / want))
