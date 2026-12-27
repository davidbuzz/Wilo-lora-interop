#!/usr/bin/env python3
"""Make the ESP32-S3 send a LoRa message about once a second: send_loop.py [--seconds N]"""
import argparse
import signal
import sys
import time

import serial

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--port", default="/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_84:F7:03:C0:88:04-if00")
p.add_argument("--seconds", type=float, default=1e9)
p.add_argument("--backoff", type=int, default=80, help="quarter-dB steps below full power")
p.add_argument("--text", default="LED TEST 0123456789 LED TEST 0123456789")
a = p.parse_args()
signal.signal(signal.SIGTERM, lambda *_: sys.exit())
with serial.Serial(a.port, 115200, timeout=0.1) as s:
    def tell(line, wait=0.5):
        s.write(line.encode() + b"\n")
        time.sleep(wait)
        return s.read(4000).decode(errors="replace")
    tell("SYNC 1")  # leaves CHAT if it was on, so the next line is not sent as text
    tell("CHAT", 1)
    tell(f"/backoff {a.backoff}")
    status = tell("/repeat 8")
    print(status.strip(), flush=True)
    if f"backoff={a.backoff} " not in status:
        raise SystemExit("S3 did not accept the power setting; nothing sent")
    end = time.time() + a.seconds
    try:
        while time.time() < end:
            tell(a.text, 1.0)
    finally:
        tell("/repeat 1")
        tell("/exit")
