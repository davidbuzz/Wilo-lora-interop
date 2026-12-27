#!/usr/bin/env python3
"""Check the ESP32-S3's LoRa transmitter with a classic ESP32 as the listener.

  listen.py capture OUT.npz [--count 60] [--backoff 80] [--bw 812] [--text ...] [--silent]
  listen.py analyse OUT.npz

The classic ESP32 runs ESP-SDR and records about 1 ms at a time. The S3 sends
the same frame over and over, so captures land on different parts of it.
analyse compares each capture with the frame the firmware should have sent.
"""
import argparse
import random
import re
import sys
import time
import zlib
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "esp32s3-lora24/tests"))
S3 = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_84:F7:03:C0:88:04-if00"
CLASSIC = "/dev/serial/by-id/usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0"
LO_MHZ, OFFSET, SAMPLES, RATE_CODE, FS = 2437, 2.5e6, 16380, 6, 16e6
GAP = 8192 / 40e6  # silence the firmware leaves after each copy


class Listener:
    def __init__(self, port):
        import serial
        self.s = serial.Serial(port, 921600, timeout=2)
        time.sleep(1.5)
        nonce = str(random.randrange(1, 10**9))
        self.s.reset_input_buffer()
        self.s.write(b"\nSYNC\n")  # ends LED mode
        time.sleep(0.3)
        self.s.reset_input_buffer()
        self.s.write(f"\nSYNC {nonce}\n".encode())
        end = time.time() + 5
        while time.time() < end:
            if self.s.readline().strip() == f"SYNC {nonce}".encode():
                return
        raise SystemExit("classic ESP32 does not answer; is ESP-SDR flashed?")

    def ask(self, command):
        self.s.write(command.encode() + b"\n")
        return self.s.readline().decode(errors="replace").strip()

    def capture(self, samples=SAMPLES):
        reply = self.ask(f"CAP16 {samples} {RATE_CODE}")
        m = re.fullmatch(r"DATA (\d+) ([0-9a-fA-F]+) (\d+)", reply)
        if not m:
            raise SystemExit(f"capture failed: {reply!r}")
        data = self.s.read(int(m[1]) * 2)
        if len(data) != int(m[1]) * 2 or zlib.crc32(data) != int(m[2], 16):
            raise SystemExit("capture damaged on the serial link")
        return np.frombuffer(data, np.int8).reshape(-1, 2)


def capture(a):
    import serial
    rx = Listener(a.classic)
    for command in ("INFO", "LIMITS?", f"FREQ {LO_MHZ}", f"GAIN {a.gain}", "CAPPHASE RANDOM"):
        print(command, "=>", rx.ask(command))
    quiet = [rx.capture() for _ in range(10)]
    got = []
    if not a.silent:
        with serial.Serial(a.s3, 115200, timeout=0.15) as tx:
            def tell(line, wait=0.4):
                tx.write(line.encode() + b"\n")
                time.sleep(wait)
                return tx.read(tx.in_waiting or 1).decode(errors="replace").strip()
            tx.reset_input_buffer()
            print(tell("CHAT", 1.0))
            for line in (f"/backoff {a.backoff}", f"/bw {a.bw}", "/repeat 8"):
                status = tell(line)
            print(status)
            if f"backoff={a.backoff} " not in status:
                raise SystemExit("S3 did not accept the power setting; nothing sent")
            for _ in range(a.count):
                tx.write(a.text.encode() + b"\n")
                time.sleep(random.uniform(0.005, 0.07))
                got.append(rx.capture())
            time.sleep(0.3)
            print(tx.read(tx.in_waiting or 1).decode(errors="replace").count("TX bytes="), "transmissions confirmed")
            print(tell("/repeat 1"))
            tell("/exit")
    np.savez_compressed(a.file, quiet=np.array(quiet), got=np.array(got, np.int8), text=a.text, bw=a.bw, backoff=a.backoff)
    print("saved", a.file)


def baseband(raw, fs_out=2e6):
    """Captured (I, -Q) bytes to complex samples centred on the LoRa carrier."""
    x = raw[:, 0].astype(float) - 1j * raw[:, 1]
    x -= x.mean()
    n = len(x) // 8 * 8
    x = x[:n] * np.exp(-2j * np.pi * np.arange(n) * OFFSET / FS)
    s = np.fft.fft(x)
    m = n // 8
    return np.fft.ifft(np.concatenate([s[: m // 2], s[-(m - m // 2):]])) / 8


def reference(bw, text, conj=False):
    from channel import esp_tx
    x = esp_tx(bw, text.encode())
    s = np.fft.fft(x[: len(x) // 5 * 5])
    m = len(s) // 5
    x = np.fft.ifft(np.concatenate([s[: m // 2], s[-(m - m // 2):]])) / 5
    level = np.abs(x) > 0.3 * np.abs(x).max()
    x = x[: np.nonzero(level)[0][-1] + 1]
    x = np.concatenate([x, np.zeros(round(GAP * 2e6))])
    return np.conj(x) if conj else x


def shift(x, samples):
    """Advance x by a fraction of a sample."""
    return np.fft.ifft(np.fft.fft(x) * np.exp(2j * np.pi * np.fft.fftfreq(len(x)) * samples))


def match(c, ref):
    """Best share of the capture's energy explained by the frame, with place and frequency error."""
    period, n = len(ref), len(c)
    long = np.concatenate([ref, ref, ref])[: period + n]
    size = 1 << int(np.ceil(np.log2(len(long) + n)))
    spectrum = np.fft.fft(long, size)
    energy = np.concatenate([[0], np.cumsum(np.abs(long) ** 2)])
    energy = np.maximum(energy[n: n + period] - energy[:period], 0.2 * n * np.abs(ref).max() ** 2)
    total = np.sum(np.abs(c) ** 2)
    best = (0, 0, 0)
    t = np.arange(n) / 2e6
    for cfo in np.arange(-200e3, 200e3, 400):
        shifted = np.fft.fft(c * np.exp(-2j * np.pi * cfo * t), size)
        r = np.abs(np.fft.ifft(spectrum * np.conj(shifted))[:period]) ** 2 / (energy * total)
        k = int(np.argmax(r))
        if r[k] > best[0]:
            best = (float(r[k]), k, float(cfo))
    # The grid above is 0.5 us and 400 Hz. Refine both.
    _, k, coarse = best
    where = (k + np.arange(n)) % period
    for part in np.arange(-0.6, 0.61, 0.1):
        z = c * np.conj(shift(ref, part)[where])
        for cfo in coarse + np.arange(-400, 401, 50):
            r = np.abs(np.sum(z * np.exp(-2j * np.pi * cfo * t))) ** 2 / (energy[k] * total)
            if r > best[0]:
                best = (float(r), k + float(part), float(cfo))
    return best


def analyse(a):
    d = np.load(a.file)
    bw, text = int(d["bw"]), str(d["text"])
    ref, mirror = reference(bw, text), reference(bw, text, True)
    print(f"frame {len(ref) / 2e3 - GAP * 1e3:.2f} ms, text {text!r}, bw {bw}, backoff {int(d['backoff'])}")
    def power(x):
        return 10 * np.log10(np.mean(np.abs(baseband(x)) ** 2) + 1e-9)
    print(f"power near carrier: quiet median {np.median([power(q) for q in d['quiet']]):.1f} dB", end="")
    if len(d["got"]):
        print(f", sending median {np.median([power(q) for q in d['got']]):.1f} dB", end="")
    print()
    floor = max(match(baseband(q), ref)[0] for q in d["quiet"])
    print(f"best chance match with nothing sent: {100 * floor:.1f}%")
    rows = []
    for k, raw in enumerate(d["got"]):
        c = baseband(raw)
        r, place, cfo = match(c, ref)
        rm = match(c, mirror)[0] if k < 6 else 0
        rows.append((r, place, cfo))
        print(f"{k:3d} match {100 * r:5.1f}%  at {place / 2e3:6.2f} ms  cfo {cfo / 1e3:+7.1f} kHz  peak {np.abs(raw.astype(int)).max():3d}"
              + (f"  mirrored {100 * rm:4.1f}%" if k < 6 else ""))
    if rows:
        good = [r for r in rows if r[0] > max(0.25, 2 * floor)]
        print(f"{len(good)} of {len(rows)} captures match the expected frame")
        if good:
            print(f"median match {100 * np.median([g[0] for g in good]):.1f}%, cfo {np.median([g[2] for g in good]) / 1e3:+.1f} kHz")


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("action", choices=("capture", "analyse"))
p.add_argument("file")
p.add_argument("--count", type=int, default=60)
p.add_argument("--backoff", type=int, default=80, help="quarter-dB steps below full power")
p.add_argument("--bw", type=int, default=812, choices=(812, 1625, 1250))
p.add_argument("--text", default="HELLO SX1280 LORA 01")
p.add_argument("--gain", default="HARDWARE", help='"HARDWARE" or "MANUAL <index>"')
p.add_argument("--silent", action="store_true", help="only record; do not transmit")
p.add_argument("--s3", default=S3)
p.add_argument("--classic", default=CLASSIC)
args = p.parse_args()
{"capture": capture, "analyse": analyse}[args.action](args)
