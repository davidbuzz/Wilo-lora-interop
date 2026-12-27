# Two-way 2.4 GHz LoRa on a bare ESP32-S3

Sends and receives LoRa with the ESP32-S3's own Wi-Fi radio. No LoRa chip is needed.
The frame format is the one the Semtech SX1280 uses at SF7.

**Status: not yet tried on the air.** The signal code passes simulation and runs correctly on an emulated
ESP32-S3. The radio control comes from [LORA32](https://github.com/lozaning/LORA32), whose author reports two-way
messages between two ESP32-S3 boards. Nobody has tested this version with real boards or with an SX1280.

## Settings

| | |
|---|---|
| Spreading factor | 7 only |
| Bandwidth | 812.5 kHz (default) or 1625 kHz for the SX1280; 1250 kHz as in LORA32 |
| Carrier | 2409.5 + 5 x channel MHz, channel 1 to 13. Default is channel 6: 2439.5 MHz |
| Frame | explicit header, CRC on, coding rate 4/5, preamble 12, sync word 0x12, standard IQ |
| Payload | 2 to 255 bytes |

The radio is half duplex: a board cannot hear while it transmits.

## Flash both boards

Use the board's native USB port. This erases whatever program is on the board.

```sh
pip install esptool pyserial
python -m esptool --chip esp32s3 -p PORT write-flash 0x0 firmware/s3-lora24/merged-flash-at-0x0.bin
python -m serial.tools.miniterm PORT 115200 --echo --eol LF
```

`PORT` is `COM5`, `/dev/ttyACM0` or similar. A board with only a USB-to-serial chip on GPIO43/44 needs
2000000 baud. That route has not been tested.

## Bench steps

1. **Speed check, one board.** Type `LORATXBENCH`, then `LORABENCH`. In both answers `cycles` must be below `budget`.
2. **ESP32 to ESP32.** Put the boards 1 to 3 m apart. Type `CHAT` on both, then type a message on one.
   The other prints `RX bytes=... crc=ok snr=... cfo=...`. Repeat in the other direction.
3. **If nothing arrives,** type `/status` on the receiver. `adc_overruns`, `bb_overruns` and `status` should be 0.
   Then try `/gain 50`, `/gain 75`, `/backoff 40` and `/repeat 4`.
4. **SX1280.** Load `examples/sx1280_radiolib` (needs RadioLib 8.0.0 or later) after setting its pins. It is checked against the RadioLib 8.0.0 headers but has not run on hardware. It uses the same defaults.
   If the ESP32 pair works but the SX1280 does not, try `/iq 1` first.
5. **Then `/bw 1625`** on both ends.

`/help` lists every command. `/framed` switches to LORA32's own protocol with sender IDs. An SX1280 will show
those extra bytes as part of the message.

## What was tested

| Test | Result |
|---|---|
| Against gr-lora_sdr, an independent LoRa implementation, 2 to 255 bytes, up to 20 ppm clock error, 10 dB SNR | 16 of 16 frames each way |
| Simulated channel, 812.5 kHz, 20 bytes, one transmission | 60/60 at 0 dB SNR, 59/60 at -5 dB, 34/60 at -7 dB |
| Same at 1625 kHz | 59/60 at 0 dB, 56/60 at -5 dB, 26/60 at -7 dB |
| 255 bytes at 0 dB | 20/20 at 812.5 kHz, 18/20 at 1625 kHz |
| Transmit and receive code on an emulated ESP32-S3 (QEMU) | transmit samples match the host model exactly, test frame decoded at both bandwidths |

QEMU counts instructions, not real cycles. Receive uses about 51% of its budget at 812.5 kHz and about 74% at
1625 kHz. Transmit rendering uses about 82%. Pipeline stalls add to these, so step 1 above matters.

```sh
python tests/run_host.py              # gcc and numpy
python tests/gr_lora_interop.py       # after run_host.py; needs gnuradio-lora_sdr from conda channel tapparelj
python tests/target/make_vectors.py   # then build tests/target with ESP-IDF and run it in QEMU
```

## Changes from LORA32

- SX1280 bandwidths. Symbols there are not a whole number of samples, so the transmitter works from exact time.
- Each frame is sent once instead of being repeated for 100 ms. LORA32's receiver decoded 26 of 60 single frames
  at 20 dB SNR in this simulation, at its own bandwidth. This one decodes 60 of 60.
- The receiver aligns to the preamble, corrects fractions of a chip, and follows clock drift.
- Plain LoRa frames by default, plus settings for channel, bandwidth, sync word, IQ, gain and power.

Main files: `main/common/lora_wave.c` (transmit), `main/common/lora_rx.c` (receive),
`main/diagnostics/terminal_chat.h` (terminal). `docs/upstream/` holds LORA32's original documents.
They describe the old bandwidth and timing.

## Build

Use ESP-IDF commit `25fe69f946311abdaf9ad56591f25fedbc20ac98`. The radio code depends on private functions in that version.

```sh
. /path/to/esp-idf/export.sh
python tools/firmware.py build
```

## Limits

- SF7 only. Other spreading factors would extend range but need more work.
- Transmit power, spectrum and range are unmeasured. The raw transmit path bypasses the normal Wi-Fi limits, so
  check your local 2.4 GHz rules and use `/backoff` to reduce power.
- Wi-Fi and Bluetooth cannot run at the same time as this.

## Licence

GPL-3.0-or-later, from LORA32 and ESPARGOS esp-sdr. See `LICENSE` and `THIRD_PARTY_NOTICES.md`.
