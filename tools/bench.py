#!/usr/bin/env python3
"""Run the no-transmit checks on one board: bench.py [PORT]"""
import re
import sys
import time

import serial

port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
failed = False

with serial.Serial(port, 115200, timeout=0.2) as s:
    time.sleep(1)
    s.reset_input_buffer()

    def ask(command, prefix, wait=6):
        s.write(command.encode() + b"\n")
        text, end = "", time.time() + wait
        while time.time() < end:
            text += s.read(4096).decode(errors="replace")
            for line in text.split("\n")[:-1]:
                if line.startswith((prefix, "ERR")):
                    return line.strip()
        return f"NO REPLY to {command}: {text!r}"

    for command, prefix in (("INFO", "S3SDR"), ("LORAKAT", "LORAKAT"), ("LORAMEM", "LORAMEM")):
        reply = ask(command, prefix)
        failed |= not reply.startswith(prefix)
        print(reply)
    for command in ("LORATXBENCH", "LORABENCH"):
        for _ in range(3):
            reply = ask(command, command)
            m = re.search(r"cycles=(\d+) budget=(\d+)", reply)
            ok = bool(m) and int(m[1]) < int(m[2])
            failed |= not ok
            share = f"{100 * int(m[1]) / int(m[2]):.1f}% of budget " if m else ""
            print(f"{reply}  -> {share}{'PASS' if ok else 'FAIL'}")

sys.exit(failed)
