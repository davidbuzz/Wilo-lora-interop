# Test 2: both boards receive a real ExpressLRS transmitter

Date: 2026-12-28. **Result: pass.**

A RadioMaster TX16S MK3 sent ExpressLRS (ELRS) on 2.4 GHz with no receiver bound to it nearby. The ESP32-S3 read its
packets, including the stick positions. The classic ESP32 detected it and flashed its LED. Neither board has a LoRa chip.

## What this verifies

- **The S3 can receive** on the air, continuously, and decode packets from a real Semtech LoRa chip (LR1121).
- **The packets are genuine.** Their checksums match the binding ID the radio itself sends in SYNC packets, and the
  values followed the sticks.
- **The classic can detect** the same transmitter by itself.

## What this does not verify

- **The classic does not read packets.** It captures about 0.26 ms at a time and a packet lasts about 6 ms.
- Nothing was sent to the radio. The S3 does not hop with it, and is not an ELRS receiver.
- Only `150 2.4G` was received. `100 Full 2.4G` passes simulation only. SF5, SF6, SF8 and FSK rates are not supported
  by the S3 firmware.
- Range was not measured and the distance was not recorded.
- Our ordinary LoRa messages, with a header and the normal interleaver, are still untested against a LoRa chip.

## Transmitter

| | |
|---|---|
| Radio | RadioMaster TX16S MK3, internal dual-band ELRS module (LR1121) |
| ELRS version | 3.6.3 |
| Packet rate | `150 2.4G`: SF7, 812.5 kHz, 8 bytes, 4 packets per hop |
| Telemetry ratio, link mode, power | 1:16, Normal, 10 mW |

It was first set to `100 Full Low Band`. That is the 900 MHz band, which these boards cannot receive.

## Boards and firmware

Same two boards as [Test 1](../test-1/README.md), each on one USB cable. Exact images are in [`s3/`](s3/) and
[`classic/`](classic/), checksums in [`SHA256SUMS`](SHA256SUMS). Only `esp_sdr.bin` differs from Test 1; esptool
verified it after writing on both boards. Repository state: git tag `test-2`.

- **S3:** new command `ELRSON`. Tuned to 2439 MHz, listening 2.5 MHz higher at 2441.5 MHz, beside the ELRS 3.x sync
  channel (2441.4 MHz). It decodes on the chip; the PC prints the packets and checks their checksums.
- **Classic:** the Test 1 LED firmware, now checking both chirp directions. Listening at 2439.5 MHz.

The S3's own beacon is off while it receives, so it cannot have lit the classic's LED in these checks.

## Results

| Check | Result |
|---|---|
| S3, first 13 s run | 320 packets decoded, 317 with a correct checksum |
| S3, 17 s run | 520 decoded, 514 correct |
| S3, 188 s run, including radio off | 6878 decoded, 6854 correct, 102 of them SYNC; no samples lost |
| Sticks at rest | 512, 512, 1 or 2, 512 |
| Sticks moved | All four channels covered 1 to 1023 |
| Radio switched off, S3 | Nothing at all for 20.9 s, then packets again |
| Classic, radio on | 102 flashes in 11.4 s, 717 of 2847 captures, 0 errors |
| Classic, radio off | **0 flashes in 9.4 s**, 0 of 2346 captures |
| LED, seen by the owner | Flickers with the radio on, goes off with it off |

In the 188 s run another 4344 frames started like a packet but had too many bit errors to use. Until the first SYNC
packet arrives, a checksum counts as correct only if it agrees with several earlier packets, so a few early packets
are counted as wrong.

## What we learned

**The S3 hears about 20 of the 80 channels at once.** `tools/elrs_channels.py` works out which channel each packet was
sent on. Nearly all were on channels 1, 5, 9 ... 77: every 4 MHz, from 2401.4 to 2477.4 MHz. The likely reason is that
the receiver works at 4 million samples a second without enough filtering first, so signals 4 MHz apart fold onto each
other. That helps here, but it also lets in interference from the rest of the band.

**Our I/Q direction may be named backwards.** This radio's binding ID ends in an even byte, so ELRS sets the LR1121 to
*standard* I/Q. The S3 only decodes it as *inverted*. The frequency offsets show the S3's spectrum is not mirrored. So
what our firmware calls standard is probably inverted for an LR1121, and perhaps for an SX1280. When testing against
either chip, try `/iq 1` first.

## Files

| | |
|---|---|
| `s3-150hz.log` | First run |
| `s3-150hz-with-classic.log` | 17 s run |
| `s3-150hz-long.log` | Rest, sticks moving, radio off, radio on again |

The logs contain part of the radio's binding ID, and the rest of what its hop order needs can be worked out from them.
Consider that before publishing them.

## Repeat the test

Flash as in Test 1, using the images in this folder. Then:

```sh
python tools/elrs_rx.py                                        # live, needs pyserial and numpy
python tools/elrs_rx.py --replay docs/test-2/s3-150hz-long.log # the recorded run
python tools/elrs_channels.py docs/test-2/s3-150hz-long.log    # which channels were heard
python tests/test_elrs_s3.py                                   # the S3's decoder on simulated packets, needs gcc
```

The bit layout of the SX1280 long interleaver came from the notes in
[waybeam-sdr](https://github.com/snokvist/waybeam-sdr); the code here is our own.
