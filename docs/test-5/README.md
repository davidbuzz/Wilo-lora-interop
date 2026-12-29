# Test 5: LoRa on a Raspberry Pi Pico 2 W, with no LoRa chip

**Status: all four steps pass, with one known issue.** 2026-12-29. The first test on a chip that is not an ESP32.

The goal is LoRa receive, transmit, or both, using only the Pico 2 W's own Wi-Fi chip (Infineon CYW43439).

| Step | Pass mark | State |
|---|---|---|
| 1. Hear LoRa | The Pico sees the S3's chirps only while the S3 sends | **Pass** |
| 2. Receive | The Pico prints the S3's text with a valid CRC, no PC decoding | **Pass** |
| 3. Transmit | The S3 prints the Pico's text with a valid CRC | **Pass**, but the first frame after a start is lost |
| 4. Two-way | Both directions in one session, without reflashing | **Pass** |

## Step 1: hear LoRa (pass, 2026-12-29)

The S3 dev board sent four messages, one per second, with silence before and after: 2439.5 MHz, SF7, 812.5 kHz,
inverted IQ, `/backoff 80` (lowest power), `/repeat 8`. The Pico 2 W recorded 8 seconds at 250 kS/s, gain 2.
Distance not recorded.

| Check | Result |
|---|---|
| Down-chirp slices per message | 250, 252, 260, 254 |
| Down-chirp slices while the S3 was silent | 0 |
| Repeat time of the signal | 157.2, 155.3, 157.3, 157.6 us; SF7 at 812.5 kHz is 157.5 |
| Lost samples | none |
| Samples at full scale in the bursts | 3 to 26%: too strong, use less gain |

Run again: `python3 keyed_test.py out.npy 2`. The recording (16 MB) is not in this folder; it is
`~/pico2w-lora/captures/2026-12-29-s3-keyed-2439.5MHz-250k.npy`.

**What this does not show:** nothing was decoded. 250 kS/s is less than the signal's 812.5 kHz, so the Pico saw only a
slice of each chirp.

## Hardware and firmware

- **Pico 2 W**, RP2350 A2, 4 MB flash, chip ID `C07EE8EC0B41E49E`. It is the W: the CYW43439 answered `0xFEEDBEAD`, its
  test pattern, on 9 of 10 reads (the first came too early). It ran ArduPilot before, which was erased.
- **Pico firmware for step 1:** `pico2w/sdr.uf2`, the unmodified `sdr` example of
  [cyw43-fun](https://github.com/MakerClassCZ/cyw43-fun) `50e9d8e`. Receive only.
- **S3:** the dev board with the firmware left on it from Test 4. It is bound to an ExpressLRS radio, which turns its
  beacon off and makes `CHAT` start with inverted IQ. The binding was kept; `CHAT` was used to send.
- Sources, Pico SDK 2.3.1 and tools are in `~/pico2w-lora`, outside this repository. `pico2w/build.sh` builds it there.

## Steps 2 to 4: receive, transmit, both (pass, 2026-12-29)

Source, firmware files and instructions: [pico2w-lora24](../../pico2w-lora24/README.md). SF7, 812.5 kHz, CR 4/5, CRC on.
The S3 sent at `/backoff 80` and the Pico at -4 dBm, the lowest setting of each. Distance not recorded. A text counts
only if all of it arrived with a good CRC.

| Firmware | Test | S3 to Pico | Pico to S3 |
|---|---|---|---|
| `lora_rx` | 31 bytes, inverted IQ, 2439.5 MHz | 20 of 20 | - |
| `lora_tx` | the same | - | 19 of 20 |
| `lora_trx` | 32 bytes, inverted IQ, 2439.5 MHz, taking turns | 100 of 100 | 99 of 100 |
| `lora_trx` | 250 bytes, the same | 20 of 20 | 20 of 20 |
| `lora_trx` | 32 bytes, normal IQ, 2439.5 MHz | 20 of 20 | 20 of 20 |
| `lora_trx` | 32 bytes, normal IQ, 2469.5 MHz | 20 of 20 | 20 of 20 |

The S3 reported 11 to 13 dB SNR. The two crystals differ by 44 kHz (18 ppm).

**Known issue: the first frame sent after the Pico starts is lost.** Both misses above are that frame, and it also
happened in an earlier run: 3 of 3 starts. In two runs of 10 with a Pico that had sent before, all arrived. The cause is
not known; the search was stopped on purpose. Send one throwaway text after power-up.

Also run: `tests/test_host.py`, the same C code on a PC with a simulated radio and against the S3's own code. All passed.
In that simulation the receiver takes 20 of 20 frames at -4 dB SNR, 18 at -6 dB and none at -8 dB.

## Both boards by themselves (pass, 2026-12-29)

The Pico runs `lora_tx`, which now sends a numbered text every second from power-up. The S3 runs a build that listens
from power-up (`CONFIG_ESP_SDR_BOOT_LISTEN`, off in the normal firmware). After a reset of the S3, and no command to
either board, it printed frames 2 to 33 in 33 s, none missing, at 12 dB SNR. Its LED blinks green for every good frame.

```sh
pico2w-lora24/flash.sh lora_tx                   # Pico 2 W
esp32s3-lora24/build-listen.sh /dev/ttyUSB0      # S3: builds, then replaces only the app
# or, without building: esptool --chip esp32s3 -p /dev/ttyUSB0 write-flash 0x10000 esp32s3-lora24/firmware/s3-listen/esp_sdr.bin
```

The S3 prints at 2,000,000 baud. Its ExpressLRS binding is kept, but not used while it listens. Back to how it was:
write `backups/s3-devkit-cp2102n-207a1332-before-boot-listen.bin` (not in git) to address 0.

**Not tested:** range, sensitivity on air, transmitted power and spectrum, other LoRa devices than this S3, the LED by eye.
