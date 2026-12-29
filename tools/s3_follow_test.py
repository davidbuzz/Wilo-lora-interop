#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests 9 and 9a: counts what the ESP32-S3 (s3-follow) receives of the Pico 2 W's hopping sender (lora_hop_tx), and
its answers. The S3 gives up 1 packet in 15 to answer, so 93% is all of them.
usage: s3_follow_test.py [seconds]
Restarts the S3 and only listens to both boards: nothing is sent to either."""
import glob, re, sys, time
import serial
seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30
s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-Silicon*")[0]; s.baudrate = 2000000; s.timeout = .02; s.dtr = False; s.rts = False; s.open()
p = serial.Serial(glob.glob("/dev/serial/by-id/usb-Raspberry*")[0], 115200, timeout=.02)
s.rts = True; time.sleep(.2); s.rts = False; t = time.time(); a = b = b""
while time.time() - t < seconds: a += s.read(4096); b += p.read(4096)
rows = [list(map(int, m[1].split())) for m in re.finditer(r"ELRSFLY ([-\d ]+)\r?\n", a.replace(b"\0", b"").decode(errors="replace"))]
live = [r for r in rows if len(r) == 25 and r[2]]
if len(live) < 10: sys.exit("the S3 did not follow\n" + a.decode(errors="replace")[-600:])
x, y = live[2], live[-1]; span = (y[0] - x[0]) / 1000
want = span * 1e6 / 6666 * (15 / 16 - 1 / 320)      # without the empty slot and the SYNC packets, which hold no sticks
print("following from %.1f s after the restart; %d of %.0f stick packets in %.1f s, %.1f%%; quality %d to %d%%; failsafes %d" % (
    live[0][0] / 1000, y[4] - x[4], want, span, 100 * (y[4] - x[4]) / want, min(r[3] for r in live[5:]), max(r[3] for r in live), y[5] - x[5]))
print("dropped samples %d, receiver restarts %d, oscillator corrections %d; throttle %s, arm %s" % (*y[6:9], {r[11] for r in live}, {r[13] for r in live}))
answers = [m[1].split() for m in re.finditer(r"ELRSREPLY ([-\d ]+)\r?\n", a.replace(b"\0", b"").decode(errors="replace"))]
if answers: print("answers sent %s, not sent %s" % (answers[-1][0], answers[-1][1]))
n = [int(k) for k in re.findall(rb"replies=(\d+) ", b)]
if n: print("answers received by the Pico in that time: %d" % (n[-1] - n[0]))
print("\n".join(b.decode(errors="replace").splitlines()[-2:]))
