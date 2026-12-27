#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Show ExpressLRS 2.4 GHz packets received by the ESP32-S3.

  elrs_rx.py [--freq 2439] [--bytes 8|13] [--invert 0|1|2] [--log FILE] [--seconds 0]
  elrs_rx.py --hop [--packets] [--bytes 8|13] [--log FILE] [--seconds 0]
  elrs_rx.py --replay FILE

For a radio set to "150 2.4G" (8 bytes) or "100 Full 2.4G" (13 bytes). The S3
listens on one channel, 2.5 MHz above --freq. 2439 is next to 2441.4 MHz, where
ELRS 3.x also sends SYNC packets; for 4.x use 2438. A nearby radio is
also heard on every fourth channel, because the S3 folds signals 4 MHz apart
onto each other. After this program ends the S3
goes back to its own beacon.

--hop makes the S3 find the radio, work out its hop order and follow it. One line
a second shows the share of packets received; --packets shows each packet too.

Checksum column: "ok" means it matches the binding ID learned from a SYNC packet
(or from most packets so far, until a SYNC arrives).
"""
import argparse
import collections
import random
import time

import elrs_phy

S3 = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_84:F7:03:C0:88:04-if00"


class Decoder:
    def __init__(self):
        self.seed = self.version = None
        self.votes = collections.Counter()
        self.count = collections.Counter()

    def checked(self, packet):
        candidates = elrs_phy.seeds(packet)
        found = elrs_phy.sync_seed(packet)
        if found:
            self.seed, self.version = found
        self.votes.update(set(candidates))
        if self.version == 4 and packet[0] & 3 != 2:
            return candidates[0] >> 8 == self.seed >> 8
        if self.seed is not None:
            return self.seed in candidates
        best, votes = self.votes.most_common(1)[0]
        return votes >= 3 and best in candidates

    def line(self, text):
        """One ELRSRX line to readable text. None for noise."""
        _, ms, invert, cfo, quality, wrong, data, _ = text.split()
        self.count["frames"] += 1
        if int(wrong) > 3:
            self.count["noise"] += 1
            return None
        packet = bytes.fromhex(data)
        ok = self.checked(packet)
        kind = elrs_phy.TYPES[packet[0] & 3]
        self.count["packets"] += 1
        self.count["checksum ok"] += ok
        self.count[kind] += 1
        out = (f"{int(ms) / 1000:9.3f}s {kind:5} {packet.hex(' ')}  checksum {'ok' if ok else '--'}  fixed bits {wrong}"
               f"  {'inverted' if int(invert) else 'normal'} iq  offset {int(cfo) / 1e3:+.0f} kHz  quality {int(quality) / 10:.0f}%")
        if kind == "RC":
            out += "  sticks " + " ".join(f"{v:4d}" for v in elrs_phy.sticks(packet))
        if kind == "SYNC":
            out += f"  hop {packet[1]} counter {packet[2]}" + (f" ELRS {self.version}.x" if self.version else "")
        return out

    def summary(self):
        return ", ".join(f"{k} {v}" for k, v in self.count.items()) or "nothing received"


class Hopper:
    """Readable text from the S3's ELRSHOP lines."""
    STATES = ("searching", "learning the hop order", "following")

    def __init__(self, packets):
        self.packets, self.last, self.channels, self.cfo = packets, None, set(), []
        self.sent = self.got = self.lost = self.gaps = 0
        self.errors, self.retune, self.late = [], 0, 0
        self.per_channel = collections.Counter()

    def line(self, text):
        f = text.split()
        if f[0] == "ELRSLOST":
            self.lost += 1
            return "lost the radio, searching again"
        if f[0] == "ELRSGAP":
            self.gaps += 1
            return "the S3 dropped samples, searching again"
        if f[0] == "ELRSHOPRX" and len(f) == 10:
            state, counter, mhz, cfo, quality, wrong, error, data = f[2:]
            packet = bytes.fromhex(data)
            kind = elrs_phy.TYPES[packet[0] & 3]
            if kind == "RC":
                self.last = elrs_phy.sticks(packet)
            if state == "2":
                self.channels.add(mhz)
                self.per_channel[mhz] += 1
                self.errors.append(abs(int(error)))
            if self.packets:
                return (f"{int(f[1]) / 1000:9.3f}s {kind:5} {packet.hex(' ')}  {mhz} MHz  counter {counter:>3}  timing {int(error):+4d} us"
                        f"  offset {int(cfo) / 1e3:+.0f} kHz  quality {int(quality) / 10:.0f}%  fixed bits {wrong}")
            return None
        if f[0] == "ELRSLINK" and len(f) == 10:
            state, uid, sent, got, best, second, retune, late = int(f[2]), f[3], *map(int, f[4:])
            out = f"{int(f[1]) / 1000:8.1f}s {self.STATES[state]}"
            if state == 2 and sent:
                self.sent += sent
                self.got += got
                self.retune, self.late = max(self.retune, retune), max(self.late, late)
                out += f"  received {got:3d} of {sent} ({100 * got / sent:3.0f}%)  channels {len(self.channels):2d}  retune up to {retune} us"
                if self.last:
                    out += "  sticks " + " ".join(f"{v:4d}" for v in self.last)
            elif state == 1:
                out += f"  {got} packets heard"
            self.channels = set()
            return out
        return None

    def summary(self):
        if not self.sent:
            return "never followed the radio"
        late = sorted(self.errors)
        return (f"while following: {self.got} of {self.sent} packet slots received ({100 * self.got / self.sent:.1f}%), "
                f"{len(self.per_channel)} of 80 channels, lost the radio {self.lost} times, dropped samples {self.gaps} times\n"
                f"timing error median {late[len(late) // 2]} us, 99% within {late[len(late) * 99 // 100]} us; "
                f"longest retune {self.retune} us, latest {self.late} us")


def connect(port):
    import serial
    s = serial.Serial(port, 115200, timeout=0.5)
    nonce = f"SYNC {random.randrange(1, 10**9)}"
    for _ in range(5):
        s.reset_input_buffer()
        s.write(f"\n{nonce}\n".encode())
        end = time.time() + 1.5
        while time.time() < end:
            if s.readline().decode(errors="replace").strip() == nonce:
                return s
    raise SystemExit("the S3 does not answer")


def ask(s, command, start):
    s.write(command.encode() + b"\n")
    end = time.time() + 3
    while time.time() < end:
        line = s.readline().decode(errors="replace").strip()
        if line.startswith((start, "ERR")):
            return line
    return "no answer"


def live(a):
    s = connect(a.port)
    if a.gain is not None:
        print("gain:", ask(s, f"GAIN MANUAL {a.gain}", "OK"))
    if a.hop:
        ask(s, f"ELRSSET {a.method} {a.guard}", "OK")
    reply = ask(s, f"ELRSHOP {a.invert} {a.bytes}" if a.hop else f"ELRSON {a.freq} {a.invert} {a.bytes}", "OK")
    if reply != "OK":
        raise SystemExit("the S3 refused: " + reply)
    print("looking for the radio on 2441.4 MHz" if a.hop else f"listening on {a.freq + 2.5} MHz", flush=True)
    decoder, start = Hopper(a.packets) if a.hop else Decoder(), time.time()
    log = open(a.log, "a") if a.log else None
    try:
        while not a.seconds or time.time() - start < a.seconds:
            text = s.readline().decode(errors="replace").strip()
            if not text.startswith("ELRS") or (text.startswith("ELRSRX") and len(text.split()) != 8):
                continue
            if log:
                log.write(text + "\n")
                log.flush()
            shown = decoder.line(text)
            if shown:
                print(shown, flush=True)
    except KeyboardInterrupt:
        pass
    print(f"{time.time() - start:.0f} s: {decoder.summary()}")
    print(ask(s, "LORASTATS", "LORASTATS"))
    ask(s, "MODEMOFF", "OK")


def replay(a):
    lines = [line for line in open(a.replay) if line.startswith("ELRS")]
    decoder = Decoder() if lines and lines[0].startswith("ELRSRX") else Hopper(a.packets)
    for text in lines:
        shown = decoder.line(text)
        if shown:
            print(shown)
    print(decoder.summary())


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--port", default=S3)
p.add_argument("--freq", type=int, default=2439)
p.add_argument("--bytes", type=int, choices=(8, 13), default=8)
p.add_argument("--invert", type=int, choices=(0, 1, 2), default=2, help="inverted I/Q; 2 finds out by itself")
p.add_argument("--hop", action="store_true", help="follow the radio's hops")
p.add_argument("--method", type=int, choices=(0, 1, 2), default=2, help="with --hop, how to retune: 2 saved calibration (fast), 1 and 0 calibrate each time (slow)")
p.add_argument("--guard", type=int, default=40, help="with --hop, microseconds from the end of a packet to the retune")
p.add_argument("--packets", action="store_true", help="with --hop, show every packet")
p.add_argument("--gain", type=int, help="fixed receive gain index instead of the current setting")
p.add_argument("--seconds", type=float, default=0, help="0 runs until stopped")
p.add_argument("--log", help="append the raw lines to this file")
p.add_argument("--replay")
a = p.parse_args()
replay(a) if a.replay else live(a)
