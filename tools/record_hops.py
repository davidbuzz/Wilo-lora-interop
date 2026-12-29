#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Time and channel of the packets the Pico 2 W (lora_hop) receives, for the README's picture. No packet contents.

usage: record_hops.py out.csv [seconds]     The ESP32-S3 (s3-hop) must be sending and the Pico following it.
"""
import glob, re, sys, time
import serial

seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 4
p = serial.Serial(glob.glob("/dev/serial/by-id/usb-Raspberry*")[0], 115200, timeout=.02)
p.write(b"/packets 1\r")
rows, left, end = [], b"", time.time() + 100
# The command makes the Pico search and learn again: wait until it follows, then record
while time.time() < end and not (rows and rows[-1][0] - rows[0][0] > seconds * 1e6):
    *lines, left = (left + p.read(4096)).split(b"\n")
    for line in lines:
        m = re.match(rb"ELRS (\d+) (\d+) (\d+) \d+ -?\d+ [0-9a-f]{16}\s*$", line.strip(b"\0"))
        if m and int(m[3]) <= 3 and (rows or int(m[1]) != 41):
            rows.append((int(m[2]), int(m[1])))
p.write(b"/packets 0\r")
first = rows[0][0]
with open(sys.argv[1], "w") as f:
    f.write("seconds,channel\n")
    for at, channel in rows:
        if at - first < seconds * 1e6:
            f.write("%.4f,%d\n" % ((at - first) / 1e6, channel))
print(len(rows), "packets on", len({c for _, c in rows}), "channels")
