#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Set up the ESP32-S3 as a drone receiver, and watch it work.

  elrs_fly.py bind            follow the radio that is on now, then bind to it
  elrs_fly.py bind HEX INV    bind without hearing it: ID bytes 2..5, and I/Q 0|1
  elrs_fly.py out crsf|sbus|none
  elrs_fly.py show [--seconds N] [--log FILE]
  elrs_fly.py pin             check the output pin by reading it back
  elrs_fly.py forget

Once bound the S3 needs no PC: it starts receiving at power-on. After a command
from here it goes back to that by itself, at most ten seconds later.
"""
import argparse
import random
import time

import serial

S3 = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_84:F7:03:C0:88:04-if00"
STATES = ("searching", "learning", "following")


def connect(port):
    s = serial.Serial(port, 115200, timeout=0.3)
    nonce = f"SYNC {random.randrange(1, 10**9)}"
    for _ in range(6):
        s.reset_input_buffer()
        s.write(f"\n{nonce}\n".encode())
        end = time.time() + 1
        while time.time() < end:
            if s.readline().decode(errors="replace").strip() == nonce:
                return s
    raise SystemExit("the S3 does not answer")


def ask(s, command, start="OK", seconds=4, lines=1):
    s.write(command.encode() + b"\n")
    end, got = time.time() + seconds, []
    while time.time() < end and len(got) < lines:
        line = s.readline().decode(errors="replace").strip()
        if line.startswith((start, "ERR")):
            got.append(line)
    return "\n".join(got) or "no answer"


def bind(s, given):
    if given:
        print(ask(s, f"ELRSBIND {given[0]} {given[1]}", "ELRSBOUND"))
        return
    print("looking for the radio:", ask(s, "ELRSHOP 2 8"), flush=True)
    end, got = time.time() + 90, 0
    while time.time() < end and got < 400:
        f = s.readline().decode(errors="replace").split()
        if len(f) == 10 and f[0] == "ELRSLINK":
            got = got + int(f[5]) if f[2] == "2" else 0
            print(STATES[int(f[2])], got, flush=True)
    print(ask(s, "ELRSBIND", "ELRSBOUND") if got >= 400 else "not bound: no steady link to a radio")


def show(s, seconds, path):
    start = asked = 0
    log = open(path, "a") if path else None
    start = time.time()
    try:
        while not seconds or time.time() - start < seconds:
            if time.time() - asked > 4:
                asked = time.time()
                s.write(b"ELRSSHOW 1\n")
            line = s.readline().decode(errors="replace").strip()
            f = line.split()
            if not f or f[0] != "ELRSFLY" or len(f) != 26:
                continue
            if log:
                log.write(line + "\n")
                log.flush()
            v = [int(x) for x in f[1:]]
            print(f"{v[0] / 1000:8.1f}s {STATES[v[1]]:9} {'OUTPUT ON ' if v[2] else 'FAILSAFE  '} quality {v[3]:3d}%  frames {v[4]}  failsafes {v[5]}"
                  f"  gaps {v[6]} restarts {v[7]} corrections {v[8]}  ch " + " ".join(f"{c:4d}" for c in v[9:21]), flush=True)
    except KeyboardInterrupt:
        pass
    s.write(b"ELRSSHOW 0\n")


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--port", default=S3)
p.add_argument("--seconds", type=float, default=0)
p.add_argument("--log")
p.add_argument("action", choices=("bind", "out", "show", "pin", "forget"))
p.add_argument("value", nargs="*")
a = p.parse_args()
s = connect(a.port)
if a.action == "bind":
    bind(s, a.value)
elif a.action == "out":
    print(ask(s, f"ELRSOUT {('none', 'crsf', 'sbus').index(a.value[0])}"))
elif a.action == "show":
    show(s, a.seconds, a.log)
elif a.action == "pin":
    print(ask(s, "ELRSPIN", "ELRSPIN", 12, 2))
else:
    print(ask(s, "ELRSFORGET"))
