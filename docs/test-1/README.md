# Test 1: ESP32-S3 transmits LoRa, classic ESP32 receives it

Date: 2026-12-28. **Result: pass.**

An ESP32-S3 sent LoRa at 2.4 GHz with its own Wi-Fi radio, and a classic ESP32 heard it with its own Wi-Fi radio.
Neither board has a LoRa chip.

## What this verifies

- **The S3 can transmit.** The signal on the air is the SF7, 812.5 kHz LoRa signal the firmware should produce.
- **The classic ESP32 can receive.** It captures the raw signal and recognises LoRa on its own, without a PC.

## What this does not verify

- **The classic does not read messages.** It captures about 0.26 ms at a time and detects that LoRa is present.
  No complete message has been decoded.
- S3 receive has not been tested on the air.
- Compatibility with an SX1280, LR1121 or any other LoRa chip has not been tested.
- Range and transmit power were not measured. The distance between the boards was not recorded.

## Hardware

| | Sender | Listener |
|---|---|---|
| Board | Espressif ESP32-S3-DevKitM-1 v1.0 | Classic ESP32 development board, make not recorded |
| Chip | ESP32-S3 rev v0.1, 8 MB flash | ESP32-D0WDQ6 rev v1.0, 4 MB flash |
| MAC | `84:f7:03:c0:88:04` | `3c:61:05:11:c4:30` |
| LED | RGB on GPIO 48, lit while sending (see the colour note) | Blue on GPIO 2, on while LoRa is heard |
| Connection | One cable, the port labelled USB | One cable, CP2102 USB chip |

No wiring joins the boards apart from USB power.

## Radio settings

| | |
|---|---|
| Carrier | 2439.5 MHz (channel 6) |
| Modulation | LoRa SF7, 812.5 kHz, coding rate 4/5 |
| Frame | 12-symbol preamble, sync word 0x12, explicit header, CRC on, standard IQ |
| Message | `ESP32-S3 LORA BEACON 2439.5 MHZ SF7 BW812` |
| Timing | 8 copies back to back, once a second |
| Power | Lowest setting (`backoff` 80, nominally 20 dB below full) |
| Listener | Tuned to 2437 MHz, 16 MS/s, 4096 samples per capture, manual gain 40 |
| Detection | LED on when over 50% of the energy fits an SF7 chirp; off after 4 captures without one |

## Firmware

The exact images are in [`s3/`](s3/) and [`classic/`](classic/), with checksums in [`SHA256SUMS`](SHA256SUMS).
All six were compared with the flash of the two boards and matched.

| | ESP32-S3 | Classic ESP32 |
|---|---|---|
| Source | [`esp32s3-lora24/`](../../esp32s3-lora24/) | [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) `18edfec1d3ca0477a99aaf9c7a4158bb55ee7b0b` plus [`classic-listener/`](../../classic-listener/) |
| Built with | ESP-IDF `25fe69f946311abdaf9ad56591f25fedbc20ac98` | the same |
| Repository state | git tag `test-1` | git tag `test-1` |

## Results

| Check | Result |
|---|---|
| Classic listening by itself, S3 sending by itself, final setup | **20 LED flashes in 19.9 s**, 550 of 4973 captures with LoRa, 0 errors |
| Same, earlier run with both S3 cables connected | 10 flashes in 10.8 s, 0 errors |
| LEDs, seen by the owner | The two LEDs light together |
| Signal shape at 812.5 kHz, 1 ms slices analysed on a PC | 99 of 100 match the expected frame, typically 99.7% |
| Same, with the transmit LED added | 25 of 25 match, typically 99.8% |
| Nothing sending | Best chance match 0.9%; detector 0 of 90 |
| A different message | 32% match, against 91% for the one sent |

The first two rows and the LED row used the PC only for USB power and to read the counter afterwards. The LED
observation was made on the previous build, when a PC program still triggered the S3 each second. The signal shape
rows also used earlier builds, with the same transmit code and a different message. Those recordings are in
[`captures/`](../../captures/).

Colour note: the firmware is meant to show red, but the owner has seen this image's S3 LED pulse **green** (reported
during Test 2, with the same LED code). An earlier version of this page said red had been seen; it had not been confirmed.

Not yet done: running both boards from a plain power supply with no PC attached at all.

## Repeat the test

From this folder, with `S3PORT` and `CLASSICPORT` set to the two boards. This replaces what is on them.

```sh
sha256sum -c SHA256SUMS
esptool --chip esp32s3 -p $S3PORT write-flash --flash-mode dio --flash-size 2MB --flash-freq 80m \
  0x0 s3/bootloader.bin 0x8000 s3/partition-table.bin 0x10000 s3/esp_sdr.bin
esptool --chip esp32 -p $CLASSICPORT -b 230400 write-flash --flash-mode dio --flash-size 2MB --flash-freq 40m \
  0x1000 classic/bootloader.bin 0x8000 classic/partition-table.bin 0x10000 classic/esp_sdr.bin
```

1. Power both boards, in any order.
2. The S3's LED flashes once a second. The classic's blue LED flashes with it.
3. Switch the S3 off. The blue LED should stop.
4. To read the count, open the classic's port at 921600 baud, send `SYNC`, then `LORALED?`.

Step 3 has not been recorded as a separate check.
