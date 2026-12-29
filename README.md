# Wilo-lora-interop: 2.4 GHz LoRa on ordinary Wi-Fi chips

Two-way LoRa and ExpressLRS at 2.4 GHz in software, using a Wi-Fi chip's raw radio path instead of a LoRa chip. One project, three parts:

1. **ESP32-S3** ([esp32s3-lora24](esp32s3-lora24/)): sends and receives on its own Wi-Fi radio.
2. **Raspberry Pi Pico 2 W** ([pico2w-lora24](pico2w-lora24/)): the same on its CYW43439 Wi-Fi chip.
3. **Interop**: the two boards work with each other, and with other makers' equipment that has real LoRa chips. The aim is
   100% compatibility with the published standards. Two of our own boards agreeing with each other does not prove that.

| ESP32-S3-DevKitM-1 | Raspberry Pi Pico 2 W (RP2350) | RadioMaster TX16S MK3 |
|:---:|:---:|:---:|
| <img src="docs/images/esp32-s3-devkitm-1.png" alt="ESP32-S3-DevKitM-1 development board" height="240"> | <img src="docs/images/pico-2-w.png" alt="Raspberry Pi Pico 2 W board" height="240"> | <img src="docs/images/tx16s-mk3.jpg" alt="RadioMaster TX16S MK3 radio transmitter" height="240"> |
| Our firmware, no LoRa chip | Our firmware, no LoRa chip | Unmodified ExpressLRS 3.6.3, real LoRa chip (LR1121) |

<sub>The pictures belong to their makers and show the models used here, not our own units:
[Espressif](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitm-1/user_guide.html),
[Raspberry Pi](https://github.com/raspberrypi/documentation/tree/master/documentation/asciidoc/microcontrollers/pico-series/images) (cropped from its pinout drawing),
[RadioMaster](https://radiomasterrc.com/products/tx16s-mk3-radio-controller). They are not under this project's licence.</sub>

## Interop: what works with what

As of 2026-12-29. "Pass" means tested on the air **[here]**. ✅ marks what passed; no tick means not proven yet.

| | Works | LoRa, SF7 812.5 kHz | ExpressLRS 150 Hz | ExpressLRS 250 Hz | ExpressLRS 500 Hz |
|---|---|---|---|---|---|
| S3 to Pico 2 W | ✅ LoRa ✅ 150 | Pass (Test 5) | Pass (Test 7) | Not tested | Not written |
| Pico 2 W to S3 | ✅ LoRa ✅ 150 | Pass (Test 5) | Pass (Test 9) | Not tested | Not written |
| RadioMaster TX16S MK3 to S3 | ✅ 150 ✅ 250 | - | Pass (Test 10) | Pass (Test 10) | Not written |
| S3 answers the TX16S | ✅ 150 | - | Pass (Test 10) | Sent, not confirmed on the radio | Not written |
| TX16S to Pico 2 W | ✅ 150 ✅ 250 | - | Pass (Tests 8, 10) | Pass (Test 10) | Not written |
| Pico 2 W answers the TX16S | | - | Written, not tested | **Not working yet**: 0.16 ms too late | Not written |
| Our boards as transmitter, to a genuine ExpressLRS receiver | | - | Not tested | Not written | Not written |

A Semtech SX1280 has not been tried.

## What is where

| Folder | |
|---|---|
| `esp32s3-lora24/` | ESP32-S3 firmware, its tests and ready-made images |
| `pico2w-lora24/` | Pico 2 W firmware, its tests and ready-made images |
| `docs/` | One page per test, with its logs |
| `tests/`, `tools/` | Tests and tools that are not for one board, and the ExpressLRS reference decoder |
| `captures/` | Radio recordings |
| `stampfly/`, `ardupilot/` (submodule) | The Stamp Fly receiver and ArduPilot |
| `classic-listener/`, `firmware-esp-sdr-classic/` | Classic ESP32 as an independent listener |
| `external/` (submodules) | Pico SDK 2.3.1 and cyw43-fun `50e9d8e` |
| `out/` | Everything that is built. Not in git |

## Building

```sh
git submodule update --init external/pico-sdk external/cyw43-fun
git -C external/pico-sdk submodule update --init --depth 1
pico2w-lora24/build.sh                       # Pico 2 W
WHAT=FOLLOW esp32s3-lora24/build-listen.sh   # ESP32-S3, the ExpressLRS receiver
```

Needed from outside this repository:

- **Pico 2 W:** CMake, Ninja and the ARM compiler `arm-none-eabi-gcc` (system packages).
- **ESP32-S3:** ESP-IDF at commit `25fe69f946311abdaf9ad56591f25fedbc20ac98` exactly, expected in `~/esp/esp-idf-25fe69f`
  with its tools in `~/esp/espressif-tools`. `IDF_PATH` and `IDF_TOOLS_PATH` change that.

## About the claims below

- **[here]** seen on this machine
- **[source]** read in the linked project's own documents, not reproduced here
- **[reported]** from earlier research notes, not re-checked
- **[calc]** worked out from the other numbers

## Tests

- [Test 1](docs/test-1/README.md), 2026-12-28, **pass**: the ESP32-S3 transmits LoRa and a classic ESP32 receives (detects) it.
- [Test 2](docs/test-2/README.md), 2026-12-28, **pass**: the ESP32-S3 reads ExpressLRS packets from a RadioMaster TX16S MK3, and the classic ESP32 detects them.
- [Test 3](docs/test-3/README.md), 2026-12-28, **pass**: the ESP32-S3 follows the radio's hops over all 80 channels and receives 99% of its packets.
- [Test 5](docs/test-5/README.md), 2026-12-29, **pass**: LoRa both ways on a Pico 2 W's own Wi-Fi chip, against the ESP32-S3. Source and firmware in [pico2w-lora24](pico2w-lora24/README.md). Known issue: the first frame sent after a start is lost.
- [Test 6](docs/test-6/README.md), 2026-12-29, **steps 1 to 3 of 4 pass**: the ESP32-S3 sends as an ExpressLRS transmitter at 150 Hz, hopping over 80 channels, by itself from power-up. Not yet tried with a real ExpressLRS receiver.
- [Test 7](docs/test-7/README.md), 2026-12-29, **pass against the ESP32-S3**: the Pico 2 W follows a hopping ExpressLRS signal over all 80 channels, with the binding ID given or learned from the air, by itself from power-up. With a real radio: Test 8.
- [Test 8](docs/test-8/README.md), 2026-12-29, **pass**: the Pico 2 W finds a real RadioMaster TX16S MK3 by itself from power-up, follows it over all 80 channels, receives over 99.9% of its packets and reads its sticks.
- [Test 9](docs/test-9/README.md), 2026-12-29, the Pico 2 W sends as a hopping ExpressLRS transmitter from power-up: **pass**. The ESP32-S3 received 100% of it, but only with the Pico's ID built in: **failed** as a receiver for any transmitter.
- [Test 9a](docs/test-9a/README.md), 2026-12-29, **pass between our own boards, not yet compatible with real ExpressLRS equipment**: full bi-directional LoRa + ELRS + hopping between Pico 2 W and ESP32-S3. The S3 answers in ExpressLRS's empty slot, 9 to 10 times a second, and the Pico 2 W confirms every answer.
- [Test 10](docs/test-10/README.md), started 2026-12-29, **in progress**: interop with the TX16S. At 150 Hz both boards follow the real radio and it accepts the S3's answers. At 250 Hz both follow it; answers and 500 Hz are not finished.

## Running on power alone

Both boards work with only power connected, in any order. **[here]**

- **ESP32-S3:** sends a LoRa burst every second at 2439.5 MHz, SF7, 812.5 kHz, lowest power. Its LED lights while sending.
  This is `main/diagnostics/beacon.h`; turn it off with `ESP_SDR_BEACON=n`. A serial command pauses it for 10 seconds,
  and `CHAT` holds it off until `/exit`.
- **Classic ESP32:** listens and lights its blue LED while it hears LoRa. Sending `SYNC` over serial switches it to the
  normal ESP-SDR protocol; 10 seconds without a command restarts it into LED mode. `LORALED?` reports what it heard.

Measured with no PC program: 10 flashes for 10.8 seconds of listening, 0 errors.

## ESP32-S3

### Origin

- [LORA32](https://github.com/lozaning/LORA32) (GPL-3.0-or-later) uses the ESP32-S3 Wi-Fi radio as a raw I/Q radio.
  Its README reports two boards passing two-way message tests. **[source]**
- It is SF7 at 1.25 MHz only, which does not suit the SX1280. Its README also lists USB disconnects and an
  intermittent delivery failure as unresolved, and says it is untested against Semtech chips. **[source]**
- WiLo is earlier research that sent LoRa one way, transmit only, from regular Wi-Fi hardware.
  It is a possible fallback for transmit. **[reported]**

### Our firmware (`esp32s3-lora24`)

Source, tests and prebuilt images are in [`esp32s3-lora24/`](esp32s3-lora24/). Its [README](esp32s3-lora24/README.md) has the
full command list. It is GPL-3.0-or-later; see its `LICENSE` and `THIRD_PARTY_NOTICES.md`.

| | |
|---|---|
| Spreading factor | 7 only |
| Bandwidth | 812.5 kHz (default) or 1625 kHz for the SX1280; 1250 kHz as in LORA32 |
| Carrier | 2409.5 + 5 x channel MHz, channel 1 to 13. Default is channel 6, 2439.5 MHz |
| Frame | explicit header, CRC on, coding rate 4/5, preamble 12, sync word 0x12, standard IQ |
| Payload | 2 to 255 bytes, half duplex |
| Build | ESP-IDF commit `25fe69f946311abdaf9ad56591f25fedbc20ac98` exactly; it uses private functions |

Simulation results from the firmware's README **[source]**:

- 16 of 16 frames each way against gr-lora_sdr, an independent LoRa implementation, at 10 dB SNR.
- At 812.5 kHz, 20-byte frames: 60/60 at 0 dB SNR, 59/60 at -5 dB, 34/60 at -7 dB.
- Estimated load, from instruction counts in QEMU: receive 51% (812.5 kHz) or 74% (1625 kHz), transmit 82%.
  Real cycles will be higher, so the speed check on a board matters.

### Flashing and the speed check

`esp32s3-lora24/firmware/s3-lora24/merged-flash-at-0x0.bin` is 783456 bytes. Its bootloader header is a valid ESP32-S3 image. **[here]**
SHA-256: `37a82c975dc810005db6002437162324728db8c93ec3fd7d3c5a1251ef300d59`

Back up first, because flashing replaces what is on the board:

```sh
esptool -p /dev/ttyUSB0 -b 921600 read-flash 0 0x800000 backups/original.bin    # 8 MB board
esptool --chip esp32s3 -p /dev/ttyUSB0 -b 921600 write-flash 0x0 esp32s3-lora24/firmware/s3-lora24/merged-flash-at-0x0.bin
python tools/bench.py /dev/ttyACM0      # does not transmit
```

`cycles` must be below `budget` for both `LORATXBENCH` and `LORABENCH`.

Results on board `84:f7:03:c0:88:04`, 2026-12-28 **[here]**:

| Bandwidth | Transmit (budget 45888) | Receive (budget 19200000) |
|---|---|---|
| 812.5 kHz | 39620 to 40656, up to 88.6% | 11957231, 62.3% |
| 1625 kHz | 40806, 88.9% | 17209064, 89.6% |

The built-in decoder check (`LORAKAT`) also passed. The receive test feeds in silence with interrupts off, so a real
signal and serial traffic may cost more. Watch `adc_overruns` and `bb_overruns` in `/status` at 1625 kHz.

### Board notes

- **Two serial ports can be one board.** `/dev/ttyACM0` (native USB) and `/dev/ttyUSB0` (CP2102N) both reported MAC
  `84:f7:03:c0:88:04`. Compare MACs before counting boards. **[here]**
- That board is an ESP32-S3 rev v0.1 with 8 MB embedded flash. **[here]**
- Reading the whole flash over native USB failed at 8.4% ("Packet content transfer stopped"), one attempt.
  The CP2102N port at 921600 baud worked: 129 s, verified against the chip. **[here]**
- Use native USB for the terminal. The firmware's README says the UART route needs 2000000 baud and is untested. **[source]**

### First on-air transmit test, 2026-12-28 **[here]**

The classic ESP32 recorded 1 ms slices while the S3 repeated one message at its lowest power (`/backoff 80`).
Each slice was compared with the signal the firmware should send.

| Recording | Matched | Typical match | Best match with nothing sent |
|---|---|---|---|
| 812.5 kHz, fixed gain | 99 of 100 | 99.7% | - |
| 812.5 kHz, with the transmit LED code | 25 of 25 | 99.8% | - |
| 812.5 kHz, automatic gain, coarser analysis | 40 of 40 | 86.9% | 0.9% |

- 1625 kHz was also matched on the air, up to 94%; many slices fell between the shorter messages.
- A different text matched only 32% where the sent text matched 91%.
- The two boards' carriers were within 2 kHz.
- A whole message has not been decoded from slices. This says nothing yet about S3 receive or a real Semtech chip.

### Transmit LED

The S3's RGB LED lights while a LoRa frame is on the air (`main/diagnostics/tx_led.h`). It is GPIO 48 on the
ESP32-S3-DevKitM-1; change `ESP_SDR_TX_LED_GPIO` for other boards. This board showed green when
red was sent first, so `tx_led.h` now sends green first. The owner confirmed red, green and blue in Test 3.
The prebuilt images in `esp32s3-lora24/firmware/` include it and the power-on beacon.

### Next tests

1. Speed check on one board. Done.
2. `CHAT` on two boards 1 to 3 m apart, messages both ways.
3. The XR4 at 812.5 kHz, both ways. This needs only the one ESP32-S3 we have.
4. A real SX1280 at 812.5 kHz, then 1625 kHz. Try `/iq 1` first for both: Test 2 suggests our
   standard and inverted I/Q names are the wrong way round for these chips.

A working ESP32 pair does not prove SX1280 compatibility: both ends could share the same mistake.

## Original ("classic") ESP32

**It can do SDR receive, but it is not a substitute for the ESP32-S3 here.**

| | Classic ESP32 | ESP32-S3 |
|---|---|---|
| Raw receive | Yes, 16 to 80 MS/s ([esp-sdr](https://github.com/ESPARGOS/esp-sdr)) **[source]** | Yes |
| Without gaps | No. One 64 KiB buffer: 1.02 ms at 16 MS/s, then a gap. Best reported coverage about 70% **[source]** | Yes |
| Raw transmit | The trigger register exists, but [esp32-sdr-rs](https://github.com/offlabelsilicon/esp32-sdr-rs) has not verified it on air and leaves it off **[source]** | Yes, in LORA32 |
| Vector instructions | No | Yes, and our receiver uses them |

The gaps are the main problem. At SF7 and 812.5 kHz our shortest frame (2 bytes) lasts about 5.4 ms and a 20-byte frame
about 9.3 ms, so no whole frame fits in one capture **[calc]**. It could detect that LoRa is present, but not read it.

### Our classic ESP32 as a LoRa listener

Board: ESP32-D0WDQ6, 4 MB, MAC `3c:61:05:11:c4:30`, blue LED on GPIO 2. **[here]**

- `firmware-esp-sdr-classic/`: official ESP-SDR images, plus a copy patched to 921600 baud by
  `tools/patch_listener_baud.py`. The board's old CP2102 USB chip cannot reach ESP-SDR's 2 Mbaud. **[here]**
- `classic-listener/`: a change to ESP-SDR commit `18edfec1d3ca0477a99aaf9c7a4158bb55ee7b0b` that detects LoRa on the
  chip and lights the blue LED, with no PC. Built images are in its `firmware/` folder. Apply `esp-sdr.patch` and copy the two headers to `main/targets/esp32/`.
  On saved recordings it detected 96% or more of slices with the S3 sending and none without. Flashed to the board.
- Flash and open ports by `/dev/serial/by-id/` name. The `ttyUSB` numbers of the two boards have swapped once already.
- `tools/listen.py` records and analyses, `tools/stitch.py` tries to rebuild a message.

The LED means "LoRa heard on this channel", from any sender. It does not mean a message was read.

Our prebuilt firmware is for the ESP32-S3 only and will not run on it. Other ways a classic ESP32 is useful:

- Driving a real LoRa chip such as an SX1280 module over SPI. The XR4 is exactly this: an ESP32 plus two LR1121s.
- A transmit experiment, since sending does not suffer from the capture gaps. Unproven, and a separate project.

## RadioMaster XR4 and ExpressLRS

The owner has a RadioMaster XR4 Gemini receiver. It has two Semtech **LR1121** chips, which do real LoRa at 2.4 GHz,
driven by an ordinary ESP32. **It can be our real-LoRa-chip test partner**, in place of buying an SX1280 module first.

Specifications from the [seller's page](https://www.nextfpv.com.au/products/radiomaster-xr4-gemini-xrossband-dual-band-expresslrs-receiver), supplied by the owner **[reported]**:

| | |
|---|---|
| Processor | ESP32D4 |
| Radios | 2 x Semtech LR1121, 2.4 GHz and sub-GHz 900 MHz |
| Supply | 4.5 to 8.4 V DC, so 5 V from USB is fine and **3.3 V is too low** |
| Transmit power (telemetry) | 100 mW. Turn it down for bench tests |
| Antenna connectors | 2 x IPEX-1, dual-band T antennas included |
| Serial ports | 1: CRSF. 2: UART |
| Shipped firmware | ExpressLRS v3.5.1, target `RadioMaster XR4 2.4/900 Gemini RX` |

### Fit with our firmware

| | LR1121 at 2.4 GHz | Our ESP32-S3 firmware |
|---|---|---|
| 812.5 kHz | Yes **[source]** | Yes, default |
| 1625 kHz | No, 812.5 kHz is the widest **[source]** | Needs a real SX1280 to test |
| SF7, CR 4/5, explicit header, CRC, sync word 0x12 | All settable **[source]** | Default |

ExpressLRS uses the same 2.4 GHz LoRa settings for SX1280 and LR1121 radios, which suggests the two chips work with each
other. No Semtech statement confirming it was found. Passing against the XR4 is strong evidence for SX1280
compatibility, not proof.

### Stock ExpressLRS and our firmware **[source]**

The S3 now receives the 150 Hz mode with `tools/elrs_rx.py`; see [Test 2](docs/test-2/README.md). **[here]** Our normal
messages and stock ExpressLRS still cannot talk to each other, for these reasons.

ExpressLRS uses LoRa for its slower modes, and its own packet format on top. Its fastest modes use FSK instead.

| | ExpressLRS 2.4 GHz LoRa | Our firmware |
|---|---|---|
| Spreading factor | SF5 (500 Hz, 333 Hz), SF6 (250 Hz), SF7 (150 Hz, 100 Hz), SF8 (50 Hz) | SF7 |
| Bandwidth | 812.5 kHz | same |
| Preamble | 12 (14 at 250 Hz) | 12 |
| Coding | 4/6 or 4/8, **long interleaver** | 4/5, normal interleaver |
| Header and CRC | none in the LoRa layer | both on |
| IQ | inverted or not, depending on the binding ID | standard |
| Frequency | hops over 80 channels, 2400.4 to 2479.4 MHz | fixed |

So there are two separate projects:

1. **XR4 as a plain LoRa radio.** Put a small test firmware on it using RadioLib's LR1121 driver. Do this first.
2. **ESP32-S3 that speaks ExpressLRS.** The 150 Hz and 100 Hz modes are SF7 at 812.5 kHz, so the signal type already
   matches, and receiving on a fixed channel works. The S3 can retune in about 0.04 ms, and follows a real
   radio's hops; see [Test 3](docs/test-3/README.md). It still needs transmit and the rest of the ExpressLRS protocol. For experiments only, not for flying.

### XR4 pins, from the ExpressLRS targets repository **[source]**

| Signal | Radio 1 | Radio 2 |
|---|---|---|
| NSS | 27 | 13 |
| RST | 26 | 21 |
| BUSY | 36 | 39 |
| DIO1 | 37 | 34 |

Shared: MISO 33, MOSI 32, SCK 25. Serial RX 3, TX 1. Serial 1 RX 5, TX 18. RGB LED 22. Button 0.
The LR1121s use their DC-DC regulator. Antenna switch table (`radio_rfsw_ctrl`): `15, 0, 12, 8, 8, 6, 0, 5`.
RadioLib must be given the matching switch settings, or the XR4 will be nearly deaf.

A test firmware replaces ExpressLRS on the receiver. Back up its flash first. ExpressLRS target name:
`Unified_ESP32_LR1121_RX`, version 3.5.0 or later. Fit both antennas before powering it.

## Other Wi-Fi chips

Main source: [waybeam-sdr](https://github.com/snokvist/waybeam-sdr), which now holds the former `wifi-sdr` and
`mt-wifi-sdr` projects.

| Chip | Raw receive | Raw transmit | Use for LoRa |
|---|---|---|---|
| MediaTek MT7922, PCIe `14c3:0616` | 40 or 80 MS/s continuous **[source]** | Any I/Q, continuous or packets, 50 kS/s to 5.85 MS/s, or 7.53 with `SDR_TX_FAST=1` **[source]** | **Best target, both ways** |
| MediaTek MT7921, PCIe `14c3:7961` | 40 or 80 MS/s continuous **[source]** | Up to 3.95 MS/s, or 5.85 with `SDR_TX_FAST=1`. Tried on 5 GHz only **[source]** | Possible, 2.4 GHz transmit unproven |
| MediaTek MT7921AU, USB | [10 to 80 MS/s](https://shortwaveradio.org/articles/mt7921au-wifi-stick-as-an-sdr-birriasdr-vs-mtk79icap/) **[reported]** | [Cannot play back I/Q](https://github.com/n0p/mt7921-re) **[source]** | Receive-only sniffer |
| Realtek RTL8812BU, USB `0bda:b812` | 2.5 to 40 MS/s continuous on USB 3, up to 5 on USB 2 **[source]** | No arbitrary I/Q. A rough copy of a signal can be hidden in Wi-Fi packets, about 3.4 ms at most **[source]** | Receive-only sniffer |
| Broadcom BCM43455, Raspberry Pi | [Pi 5: 833 kS/s continuous](https://github.com/tomdionysus/pi5-wifi-sdr), or 0.8 ms at 20 MS/s **[reported]** | [Pi 3B+: yes](https://github.com/seemoo-lab/mobisys2018_nexmon_software_defined_radio), separate project **[reported]** | Weak: 833 kS/s barely covers 812.5 kHz **[calc]** |

Do not buy the RTL8812AU (`0bda:8812`) or RTL8821AU by mistake: they have no raw capture block. The RTL8812EU board
tested there has no 2.4 GHz front end. **[source]**

### MT7922 details that matter **[source]**

- It appears in SoapySDR with both a receive and a transmit channel. GNU Radio can use it, so gr-lora_sdr is a
  sensible first modem to try before porting our own.
- It has transmitted a modulated signal at 2.4 GHz: 22.9 to 25.0 dB SNR at the lowest power, no bit errors, one short run.
- **Transmit is allowed only on set channels.** At 2.4 GHz these are 2422, 2437 and 2452 MHz, plus or minus 100 kHz.
- Transmit is off unless the module is loaded with `SDR_TX=1`. Power in dBm has never been measured.
- It cannot receive until about 0.3 s after a transmit stream stops. That slows replies.
- SDR mode takes over the card's Wi-Fi and Bluetooth until it is switched back.
- The driver checks the chip's die ID and crystal trim, because its tables came from one card. Another card may be refused.
- The original project was tested on a Framework Laptop 16. The fork supports Ubuntu's 7.0 kernel.

### Frequency plan between an MT7922 and our ESP32 firmware **[calc]**

Every ESP32 channel sits 2.5 MHz from the nearest allowed MT7922 transmit channel, for example 2439.5 against 2437.
The MT7922 would have to shift the signal by 2.5 MHz in software:

| LoRa bandwidth | Furthest edge from centre | Sample rate needed | Fits |
|---|---|---|---|
| 812.5 kHz | 2.91 MHz | over 5.81 MS/s | Use the 7.53 MS/s mode; 5.85 leaves no margin |
| 1625 kHz | 3.31 MHz | over 6.63 MS/s | 7.53 MS/s mode only |

This rules out the MT7921 as a transmitter to the ESP32 without changing the ESP32's carrier. An SX1280 can be tuned
straight to 2437 MHz, so it does not have this problem. It is the easier first partner for the MT7922.

### Hardware here

This computer has an Intel Wi-Fi card (`8086:06f0`) and no MediaTek or Realtek SDR-capable adapter was found. **[here]**

## Suggested order

1. ESP32-S3 against the XR4, using hardware already here. Then the second ESP32-S3 and SX1280 tests.
2. Get an MT7922 M.2 card (also sold as AMD RZ616) for a PC with a suitable slot.
3. Receive the ESP32 or SX1280 with it using gr-lora_sdr, before transmitting anything.
4. Transmit from the MT7922 to the SX1280 at 2437 MHz, lowest power.

An RTL8812BU stick on USB 3 is a useful independent receiver for checking what the others send.

## Cautions

- Raw transmit bypasses the normal Wi-Fi power and spectrum limits. Check the local 2.4 GHz rules, start at the
  lowest power, and measure before raising it.
- The firmware derived from LORA32 is GPL-3.0-or-later, so code built on it must be too.
- Board backups can contain Wi-Fi passwords and keys. `backups/` is kept out of git.
