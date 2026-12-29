#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test 11: one board is the ExpressLRS transmitter, the other follows and answers, at 250, 500 and 150 Hz in turn.
    Pico 2 W lora_hop_tx with ESP32-S3 s3-follow, or ESP32-S3 s3-hop with Pico 2 W lora_hop: it sees which.
Counts, for each turn, what each board received of the other.
usage: both_ways_test.py [seconds]      190 covers three whole turns
Restarts the S3 and only listens to both boards: nothing is sent to either."""
import glob, re, sys, time
import serial
seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 190
PERIOD = {150: 6666, 250: 4000, 500: 2000}
s = serial.Serial(); s.port = glob.glob("/dev/serial/by-id/usb-Silicon*")[0]; s.baudrate = 2000000; s.timeout = .02; s.dtr = False; s.rts = False; s.open()
p = serial.Serial(glob.glob("/dev/serial/by-id/usb-Raspberry*")[0], 115200, timeout=.02)
s.rts = True; time.sleep(.2); s.rts = False; begin = time.time(); left = [b"", b""]; turns = []; s3_sends = []; stops = []
def fields(line): return {k: float(v) for k, v in re.findall(r"(\w+)=([-\d.]+)", line)}
def heard(which, line, now):
    if m := re.match(r"ELRSTXON \w+ rate=(\d+)", line): s3_sends.append({"rate": int(m[1]), "at": now, "s3": [], "pico": [], "said": []})
    if m := re.match(r"ELRSTXEND status=([1-9]\d*)", line): stops.append((now, line))
    if s3_sends:
        t = s3_sends[-1]
        if line.startswith("ELRSTXLINK"): t["s3"].append((now, fields(line)))
        elif m := re.match(r"HOP follow rate=(\d+)", line):
            if int(m[1]) == t["rate"]: t["pico"].append((now, fields(line), "failsafe" in line))
        elif line.startswith("ANSWER"): t["said"].append((now, fields(line)))
        return
    if which:
        if m := re.match(r"HOPTX rate=(\d+)", line):
            f = fields(line)
            if not turns or turns[-1]["rate"] != int(m[1]): turns.append({"rate": int(m[1]), "at": now, "pico": [], "s3": [], "said": []})
            turns[-1]["pico"].append((now, f))
    elif turns:
        if m := re.match(r"ELRSFLY ([-\d ]+)$", line):
            r = list(map(int, m[1].split()))
            if len(r) == 25: turns[-1]["s3"].append((now, r))
        elif m := re.match(r"ELRSREPLY (\d+) (\d+) .*rate=(\d+)", line): turns[-1]["said"].append((now, *map(int, m.groups())))
while time.time() - begin < seconds:
    for which, port in enumerate((s, p)):
        got = port.read(4096); now = time.time() - begin
        *lines, left[which] = (left[which] + got).split(b"\n")
        for line in lines: heard(which, line.replace(b"\0", b"").decode(errors="replace").strip(), now)
for now, line in stops: print("THE S3 STOPPED at %.1f s: %s" % (now, line))
for t in s3_sends:
    first = next((x[0] for x in t["s3"] if x[1]["replies"]), None)
    print("%d Hz, the S3 sends from %.0f s:" % (t["rate"], t["at"]), end=" ")
    if first is None: print("no answer"); continue
    print("it had answers after %.0f s" % (first - t["at"]))
    s3, pico, said = [[x for x in t[k] if x[0] > first + 2][:-1] for k in ("s3", "pico", "said")]
    if min(map(len, (s3, pico, said))) < 5: print("   too short to count"); continue
    a, b = pico[0], pico[-1]; got = b[1]["total"] - a[1]["total"]; sent = (b[0] - a[0]) * 1e6 / PERIOD[t["rate"]] * 281 / 320    # 20 answers and 19 packets after one
    print("   S3 to Pico: %d of %.0f packets in %.1f s, %.1f%%; seconds without sticks %d" % (got, sent, b[0] - a[0], 100 * got / sent, sum(x[2] for x in pico)))
    a, b = s3[0], s3[-1]; d = {k: b[1][k] - a[1][k] for k in ("listened", "replies", "wrong", "mended", "lost", "late")}
    print("   Pico to S3: %d of %d answers listened for in %.1f s, %.1f%%; wrong %d, mended %d, samples lost %d, second packet not sent %d" % (
        d["replies"], d["listened"], b[0] - a[0], 100 * d["replies"] / d["listened"], d["wrong"], d["mended"], d["lost"], d["late"]))
    print("   the S3 read: quality %d%%, %d dBm, SNR %.1f dB, model match %d. It listens after %d us, sends again %d us before it must" % (
        b[1]["quality"], b[1]["rssi"], b[1]["snr"] / 4, b[1]["match"], b[1]["to_rx"], b[1]["spare"]))
for t in turns:
    said = [x for x in t["said"] if x[3] == t["rate"]]
    since = next((x[0] for x in said if x[1] > said[0][1]), None) if said else None      # its first answer at this rate
    print("%d Hz, from %.0f s:" % (t["rate"], t["at"]), end=" ")
    if since is None: print("the S3 did not answer"); continue
    print("the S3 answered after %.1f s" % (since - t["at"]))
    since += 2; fly = [x for x in t["s3"] if x[0] > since]; said = [x for x in said if x[0] > since]; pico = [x for x in t["pico"] if x[0] > since]
    if min(len(fly), len(said), len(pico)) < 5: print("   too short to count"); continue
    fly, said, pico = fly[:-1], said[:-1], pico[:-1]
    a, b = fly[0][1], fly[-1][1]; span = (b[0] - a[0]) / 1000; want = span * 1e6 / PERIOD[t["rate"]] * (15 / 16 - 1 / 320)
    print("   Pico to S3: %d of %.0f stick packets in %.1f s, %.1f%%; failsafes %d; throttle %s, arm %s" % (
        b[4] - a[4], want, span, 100 * (b[4] - a[4]) / want, b[5] - a[5], {x[1][11] for x in fly}, {x[1][13] for x in fly}))
    a, b = pico[0], pico[-1]; got = b[1]["replies"] - a[1]["replies"]; span = b[0] - a[0]; due = span * 1e6 / PERIOD[t["rate"]] / 16
    print("   S3 to Pico: %d of %.0f answers in %.1f s, %.1f%%; wrong %d; the S3 sent %d, not sent %d" % (
        got, due, span, 100 * got / due, b[1]["wrong"] - a[1]["wrong"], said[-1][1] - said[0][1], said[-1][2] - said[0][2]))
    print("   Pico: slots missed %d, retune at most %d us, tones loaded in %d us, ready %d us after listening, packet made in %d us" % (
        b[1]["missed"] - a[1]["missed"], b[1]["retune"], b[1]["load"], b[1]["back"], max(x[1]["make"] for x in pico)))
