# Test 3: the ESP32-S3 follows an ExpressLRS radio's hops

Date: 2026-12-28. **Result: pass.**

An ESP32-S3 with no LoRa chip followed a RadioMaster TX16S MK3 over all 80 channels and received essentially every
packet it sent: 99.3% over a run of about a minute with the radio on, and all of them in a 15 second one.

In [Test 2](../test-2/README.md) the S3 stayed on one frequency and caught about 30% of the packets, and only that many
because it hears every fourth channel. Here it moves with the radio.

## Results

Radio at `150 2.4G`, 10 mW, telemetry 1:16, ELRS 3.6.3, no receiver bound nearby. Same S3 board as before, one USB
cable. Distance not recorded.

| Check | Result |
|---|---|
| Following, 15 s run | 93 to 94% of slots each second; 93.75% is every packet, because the radio leaves 1 slot in 16 empty |
| Following, longer run | **8333 packets received, 60 missed (99.3%)**, not counting the time the radio was off |
| Channels | All 80, evenly |
| Empty slot | Nothing was ever received in slot 0 of 16, the telemetry slot, as expected |
| Packet timing against the S3's prediction | Typically within 2 us, 99% within 17 us |
| Retune | 73 us at most; no hop late, no samples dropped |
| Hop order learned | After 4.4 s of hearing the radio, both times |
| Sticks moved | All four channels covered 1 to 1023 |
| Radio off for about 8 s | Nothing received; following stopped after 2 s |
| Radio on again | Following from the first SYNC packet heard, without learning again |
| LED, seen by the owner | Red, green, blue while following; off when the radio was off; cycling again after |

59 of the 60 missed packets fall within one 2 second stretch, 61 to 63 s in the log, on many channels. The cause is not
known. Hopping carried on through it.

### What this does not show

- It is still a listener. It sends no telemetry, has no failsafe and drives nothing. **Not for flying.**
- Range, interference from other radios, long runs and temperature changes are untested.
- Only `150 2.4G` on ELRS 3.6.3 was tried. `100 Full 2.4G` should work with `--bytes 13` but passes simulation only.
- The classic ESP32 was not used.

### One fault found on the way

The first tries heard the radio but never got to following it (`hop-first.log`). Trying all 128 hop orders in one go
held up the decoder for several milliseconds, samples were lost, and the search began again. The bench checks had
skipped that step. The S3 now tries one hop order at a time, between packets.

## How it works

It all runs on the S3; the PC only displays. The code is `elrs_link.h` (logic) and `elrs_rx.h` (radio) in
[`esp32s3-lora24/main`](../../esp32s3-lora24/main/).

1. **Search.** Wait on the sync channel, 2441.4 MHz, for a SYNC packet with a correct checksum. It gives the packet
   counter, the place in the hop order and binding-ID bytes 3 to 5.
2. **Learn.** The hop order also depends on byte 2, which is not sent. The S3 stays put, notes the hop places at which
   packets get through, and tries all 128 values that matter. The right one puts the packets on the fewest channels. No
   binding phrase is needed.
3. **Follow.** Retune after every fourth packet, in the 0.8 ms gap before the next. Each packet received corrects the
   clock. After 2 s without a packet, search again; the hop order is remembered.

The hop order is ELRS 3.6.3's: a generator seeded with binding-ID bytes 2 to 5 shuffles the 80 channels, and the sync
channel comes first in each round. ELRS 4.x is not supported.

### Fast retuning

libphy's own retune calibrates the oscillator each time. That blocked the decoder long enough to lose samples. The S3
now calibrates all 80 channels once at the start, about 0.1 s, and loads the saved values on each hop.

| Retune, following a made-up radio | Longest | Dropouts |
|---|---|---|
| libphy, frequency only | 2.3 ms | 6 in 305 hops |
| libphy, full channel change | 2.8 ms | 9 in 305 hops |
| **Saved calibration (used)** | **0.06 ms**, typically 0.04 | **0 in 915 hops** |

The saved values are for the temperature at the start. A long run with a large temperature change is untested.

### LED

- **Red, green, blue, pause, repeating:** following the radio and receiving packets.
- **Off:** searching or learning.
- **Red once a second:** not receiving; the S3 is sending its own beacon.

The owner confirmed the red, green, blue order, so `tx_led.h` now has this board's colour order right.

## Bench checks, made before the radio test

| Check | Result |
|---|---|
| Hop logic against 240 simulated radios, 0 to 50% loss, ±20 ppm, one second of silence | Right hop order in all 240; on the right channel throughout, within the simulated loss |
| Hop logic on the packets recorded from the TX16S in Test 2 | Learned the hop order in 5 s; 6786 of 6878 packets fit the timing and checksum |
| Oscillator in range after each of 400 fast retunes over 80 channels | 400 of 400 |
| Same with deliberately wrong values | 0 of 400, so the check can fail |

## Files

| | |
|---|---|
| `s3/`, `SHA256SUMS` | The exact firmware tested, also at git tag `test-3`. Flash as in Test 1 |
| `hop-first.log` | The failed first try |
| `hop-30s.log` | First success |
| `hop-long.log` | Sticks, radio off, radio on again |

The logs contain the part of the radio's binding ID that sets its hop order. Consider that before publishing them.

## Run it

With the radio on and the S3 on USB, from the project folder:

```sh
/home/buzz/venv-ardupilot/bin/python tools/elrs_rx.py --hop
```

It finds the radio, learns for about 5 seconds, then prints one line a second. `--packets` shows every packet. Stop with
Ctrl-C for a summary. To show a recorded run: `tools/elrs_rx.py --replay docs/test-3/hop-long.log`.

## Repeat the bench checks

```sh
gcc -std=gnu11 -O2 -Iesp32s3-lora24/main/common tests/elrs_link_test.c -o /tmp/elrs_link_test && /tmp/elrs_link_test
gcc -std=gnu11 -O2 -Iesp32s3-lora24/main/common tests/elrs_link_replay.c -lm -o /tmp/elrs_link_replay
/tmp/elrs_link_replay < docs/test-2/s3-150hz-long.log
```

On the S3's serial port: `ELRSLOCK`, and `ELRSTUNE 3 300`.
