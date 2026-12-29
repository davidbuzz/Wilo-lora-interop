# LoRa on a Raspberry Pi Pico 2 W, by its Wi-Fi chip

Sends and receives SF7, 812.5 kHz LoRa at 2.4 GHz with the board's own CYW43439. No LoRa radio is involved.
Test results: [docs/test-5](../docs/test-5/README.md).

| Firmware | Does |
|---|---|
| `firmware/lora_rx.uf2` | Receives only, from power-up |
| `firmware/lora_tx.uf2` | Sends only. **Sends a numbered text every second from power-up**; `/beacon 0` stops it |
| `firmware/lora_trx.uf2` | Receives all the time, and sends when told to. While it sends it cannot hear |
| `firmware/lora_hop.uf2` | **Finds and follows a 150, 250 or 500 Hz ExpressLRS transmitter from power-up**, and answers it once bound with `/bind`: a real radio, or the S3 of Test 6. Its LED flickers while learning and pulses while following |
| `firmware/lora_hop_tx.uf2` | **Sends as a hopping ExpressLRS transmitter from power-up**, at 250, 500 and 150 Hz in turn, a minute each, for bench use; and receives the answers; see [Test 9](../docs/test-9/README.md) [9a](../docs/test-9a/README.md) and [11](../docs/test-11/README.md) |

The first four are built from the same source; `src/main.c` is compiled with `LORA_RX`, `LORA_TX` or both; `lora_hop` is `lora_rx` that starts with `/hop`. `lora_hop_tx` is `src/hop_send.c`.

## Flash

Hold BOOTSEL while plugging in the USB cable, then copy one `.uf2` file to the drive that appears. Or, if one of
these firmwares already runs, without the button:

```sh
./flash.sh lora_trx
```

## Use

Open the USB serial port with any terminal program; the baud rate does not matter.

- **Any text**, then Enter: sends it (2 to 255 bytes).
- **Received frames** are printed as `RX "text" bytes=.. cr=.. crc=ok ..`. Frames with a bad CRC are only counted.
- `/elrs 41` prints ExpressLRS 150 Hz packets heard on channel 41 (0 to 79); `/elrs -1` returns to LoRa. Used in
  [Test 6](../docs/test-6/README.md).
- `/hop learn` or `/hop <binding-ID bytes 2 to 5>` follows a hopping ExpressLRS transmitter over all 80 channels; see
  [Test 7](../docs/test-7/README.md) and [Test 8](../docs/test-8/README.md).
- `/help` lists the commands, `/status` shows settings and counters.

At the start: 2439.5 MHz, sync word 0x12, **inverted IQ**, CR 4/5, CRC on, -4 dBm. These match the S3's `CHAT` as it
is now. For most other LoRa devices use `/iq 0`. Settings are not saved.

The green LED lights for 200 ms when a frame is sent and for 40 ms when a good one is received.

`lora_tx` is on air from power-up. `lora_trx` sends only when you type a text or use `/beacon`. You are responsible for the radio rules where you are.

## How it works

- **Receiving.** The Wi-Fi chip runs our program instead of its firmware. Its radio writes 40 MS/s into a ring; its CPU
  takes every 10th sample, moves the channel to 0 Hz and passes 1 MS/s to the Pico without a gap (`src/chip.c`). The
  Pico's second core resamples to 812.5 kS/s, finds the preamble and decodes (`src/lora_in.c`, `src/lora_codec.c`).
- **Sending.** The chip's sample memory holds 0.2 ms, a frame is 10 ms or more. So the memory holds 32 short tones, and
  every microsecond the chip's CPU names the next 40 samples: the tone gives the frequency, the place in it the phase
  (`src/tones.c`). The oscillator is 3 or 3.5 MHz below the channel, which keeps its leak out of it.

## Build and test

```sh
./build.sh                     # uses ../external: pico-sdk 2.3.1 and cyw43-fun 50e9d8e; builds in ../out
python3 tests/test_host.py     # on the PC: the same C code with a simulated radio, and against the S3's code
python3 tests/air_both.py 100  # over the air: lora_trx against the S3
```

## Known issue

**The first frame sent after the Pico starts is lost.** Seen on 3 of 3 starts, with `lora_tx` and `lora_trx`. The Pico
prints `TX` as usual, but the S3 hears nothing. Every later frame in the tests arrived. The cause is not known.
Workaround: send one throwaway text after power-up. Receiving is not affected.

## Limits

- Only SF7 at 812.5 kHz with an explicit header.
- The gain is fixed: `/gain 0` to `7`. Too much clips strong signals.
- Range and sensitivity are not measured, and neither are the transmitted power and spectrum.

## Licence

GPL-3.0-or-later (`LICENSE`), as the S3 project the packet code comes from. The chip's radio access and parts of
`src/chip.c` are from [cyw43-fun](https://github.com/MakerClassCZ/cyw43-fun), MIT (`LICENSE.cyw43-fun`). The idea of
sending LoRa by joining stored tones is from
[waybeam-sdr](https://github.com/snokvist/waybeam-sdr/blob/HEAD/cypress/TX.md); none of its code is used.
