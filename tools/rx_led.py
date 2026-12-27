#!/usr/bin/env python3
"""Light an LED on the classic ESP32 when it hears LoRa.

  rx_led.py [--seconds 90] [--pin 2] [--send]    live; --send makes the S3 transmit about once a second
  rx_led.py --test RECORDING.npz                 try the detector on a listen.py recording

The classic ESP32 records 0.26 ms at a time. This program looks for SF7 chirps
in each recording and switches the LED through ESP-SDR's GPIO command. It
detects LoRa of the chosen bandwidth from any sender; it does not read messages.
"""
import argparse
import re
import sys
import threading
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "tools/listen.py").read_text().split("\np = argparse")[0]
exec(compile(source.replace("__file__", repr(str(ROOT / "tools/listen.py"))), "listen.py", "exec"))
SHORT = 4096
WIDTH = {812: 812500.0, 1625: 1625000.0, 1250: 1250000.0}
THRESHOLD = 0.5


def chirp_share(raw, bw):
    """Share of the energy that lands in a few frequencies once an SF7 up-chirp is removed."""
    c = baseband(raw)
    t = np.arange(len(c)) / 2e6
    s = np.abs(np.fft.fft(c * np.exp(-1j * np.pi * WIDTH[bw] ** 2 / 128 * t * t))) ** 2
    return float(np.sort(s)[-16:].sum() / max(s.sum(), 1e-9))


def test(path):
    d = np.load(path)
    bw = int(d["bw"])
    for name in ("quiet", "got"):
        shares = [chirp_share(r[k: k + SHORT], bw) for r in d[name] for k in range(0, 16380 - SHORT, SHORT)]
        print(f"{name}: {np.mean(np.array(shares) > THRESHOLD) * 100:.1f}% of {len(shares)} pieces detected, "
              f"share min {min(shares):.2f} median {np.median(shares):.2f} max {max(shares):.2f}")


def sender(a, stop, ready):
    import serial
    with serial.Serial(a.s3, 115200, timeout=0.1) as s:
        def tell(line, wait=0.5):
            s.write(line.encode() + b"\n")
            time.sleep(wait)
            return s.read(4000).decode(errors="replace")
        tell("CHAT", 1)
        tell(f"/bw {a.bw}")
        tell(f"/backoff {a.backoff}")
        if f"backoff={a.backoff} " not in tell("/repeat 8"):
            print("S3 did not accept the power setting; not sending")
            stop.set()
        ready.set()
        while not stop.is_set():
            tell("LED TEST 0123456789 LED TEST 0123456789", 1.0)
            a.sent += 1
        tell("/repeat 1")
        tell("/exit")


def live(a):
    rx = Listener(a.classic)
    pins = rx.ask("GPIO?")
    print(pins)
    if not re.search(rf"\b{a.pin}:", pins):
        raise SystemExit(f"GPIO {a.pin} is not available on this board")
    on, off = ("0", "1") if a.active_low else ("1", "0")
    for command in (f"FREQ {LO_MHZ}", f"GAIN {a.gain}", "CAPPHASE RANDOM", f"GPIO {a.pin} {off}"):
        print(command, "=>", rx.ask(command))
    stop, ready, thread = threading.Event(), threading.Event(), None
    a.sent = count = heard = events = 0
    if a.send:
        thread = threading.Thread(target=sender, args=(a, stop, ready))
        thread.start()
        ready.wait(15)
    print("LED demo from", time.strftime("%H:%M:%S"), flush=True)
    lit = False
    last, end = 0, time.time() + a.seconds
    try:
        while time.time() < end and not stop.is_set():
            hit = chirp_share(rx.capture(SHORT), a.bw) > THRESHOLD
            now = time.time()
            count += 1
            heard += hit
            if hit:
                last = now
            if hit and not lit:
                rx.ask(f"GPIO {a.pin} {on}")
                lit = True
                events += 1
            elif lit and now - last > 0.15:
                rx.ask(f"GPIO {a.pin} {off}")
                lit = False
    finally:
        stop.set()
        if thread:
            thread.join()
        rx.ask(f"GPIO {a.pin} Z")
    print("stopped", time.strftime("%H:%M:%S"))
    print(f"{count} recordings, {heard} with LoRa, LED lit {events} times" + (f", S3 sent {a.sent} bursts" if a.send else ""))


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--test", metavar="NPZ")
p.add_argument("--seconds", type=float, default=90)
p.add_argument("--pin", type=int, default=2)
p.add_argument("--active-low", action="store_true")
p.add_argument("--send", action="store_true")
p.add_argument("--bw", type=int, default=812, choices=tuple(WIDTH))
p.add_argument("--backoff", type=int, default=80)
p.add_argument("--gain", default="MANUAL 40")
p.add_argument("--s3", default=S3)
p.add_argument("--classic", default=CLASSIC)
args = p.parse_args()
if args.test:
    test(args.test)
else:
    live(args)
