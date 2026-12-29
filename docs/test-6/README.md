# Test 6: the ESP32-S3 sends as a hopping ExpressLRS transmitter

**Status: steps 1 to 3 pass. Step 4, a real ExpressLRS receiver, has not been done.** 2026-12-29.

The S3 followed an ExpressLRS radio's hops in [Test 3](../test-3/README.md). Here it is the radio: 150 packets a second,
hopping over 80 channels, made by the chip's own Wi-Fi radio with no LoRa chip. A Pico 2 W listened.

| Step | Pass mark | State |
|---|---|---|
| 1. Simulation | This project's own receiver and hop follower take what the sender makes | **Pass** |
| 2. One channel | The Pico receives at least 99% of the packets | **Pass**: 1406, 1405 and 1404 of 1406 |
| 3. Hopping | At least 99% arrive, each on its channel and at its time | **Pass**: 2250 of 2250 |
| 4. Real receiver | A genuine ExpressLRS receiver connects and shows the right sticks | **Not done** |

**So this is not yet proof that it works with ExpressLRS equipment.** The packets follow what Tests 2 and 3 learned from
a real radio, and all checks so far use this project's own code at both ends. A shared mistake would not show.

## By itself, from power-up

With the firmware `esp32s3-lora24/firmware/s3-hop` the S3 hops as soon as it has power. No PC, no command. Its LED
cycles red, green, blue, 0.43 s each, in step with the hop order. It sends at the lowest power with the made-up phrase
`buzz-bench-test-6`, **all the time it is powered**. A line on the serial port stops it until the next start.

Checked by resetting the board and sending it nothing: it hopped, and the Pico of [Test 7](../test-7/README.md) followed.

```sh
esp32s3-lora24/build-hop.sh /dev/ttyUSB0         # builds, then replaces only the app
# or, without building: esptool --chip esp32s3 -p /dev/ttyUSB0 write-flash 0x10000 esp32s3-lora24/firmware/s3-hop/esp_sdr.bin
```

## What it sends

ExpressLRS 3.x, `150 2.4G`: SF7 at 812.5 kHz, 8-byte packets of 5868 us in slots of 6666 us, a hop after every fourth
packet, SYNC packets on channel 41, telemetry ratio 1:16 (that slot stays empty). Channel k is 2400.4 + k MHz.

**Bench use only.** Throttle is always down and the arm switch always low. Channels 1 and 2 are ramps, so a receiver's
output can be checked. It refuses the binding ID of the radio this board is bound to. Use a made-up binding phrase.

For measurements it also takes a command on the serial port (2,000,000 baud, `/exit` first if it is in chat):

```
ELRSTX <seconds, 1 to 600> <binding-ID bytes 2 to 5, hex> <channel 0 to 79, or 80 to hop>
```

Any line on the port ends it. The LED cycles red, green, blue while hopping and stays red on a single channel.

## How it works

In this test the transmitter stayed keyed for the whole run, so it could not hear telemetry. That was a shortcut that should
have been fixed long before it was: see the bugfix in [Test 11](../test-11/README.md). Core 1 feeds the DAC one endless signal: packets, and silence between
them. Core 0 makes packets up to 7 slots ahead. In the silence after every fourth packet the oscillator is retuned with
settings saved beforehand, 100 us after the packet's end. Code: `main/common/elrs_send.h` (packets and hop order),
`lora_wave.c` (the stream) and `main/diagnostics/elrs_tx.h`, all in `esp32s3-lora24`.

## Results

**Step 1, on the PC.** 2775 of 2775 packets after the first SYNC were right in a run of 3000 slots, with normal and
with inverted IQ. No wrong bits, nothing on air during a retune.

**Step 2, on air.** Channels 40, 0 and 79, 10 s each, `/backoff 80` (lowest power). No bit had to be corrected.

**Step 3, on air, hopping.**

| Check | Result |
|---|---|
| The Pico follows the hops ([Test 7](../test-7/README.md)) | 2250 of 2250 packets in 16 s, two and a half times round the hop order |
| The Pico stays on channels 41, 0, 40 and 79 | 44 of 44 packets due there, within 0.3 ms of their time |
| Retunes by the S3 | 862, at most 35 us late, 60 us long |
| Slots missed, samples late | none |

**Extra copies.** While the Pico stays on one channel it also hears packets meant for others, up to 16 MHz away. These
also arrive on their own channel, so they are second copies, not wrong hops. Most come from 4, 8, 12 or 16 MHz away: the
Pico reads its radio at 4 MS/s, so those fold in. A smaller part comes from every other distance.
The Pico's lowest gain does not remove them (`--gain 0`: 44 of 44 again, as many copies). Whether the S3 sends them or the
Pico's strongly driven receiver makes them is **not known**; a look at the S3's spectrum would tell.

**Not tested:** a real ExpressLRS receiver, transmitted power and spectrum, range, runs longer than 40 seconds.

## Measure it again

These scripts take over from the power-up behaviour until the next power cycle.

```sh
C=esp32s3-lora24/main/common
gcc -std=gnu11 -O2 -w -DLORA_HOST_TEST -I$C tests/elrs_send_test.c $C/lora_{wave,rx,codec}.c -lm -o /tmp/est && /tmp/est 3000
esp32s3-lora24/build-hop.sh /dev/ttyUSB0         # S3
pico2w-lora24/flash.sh lora_rx                   # Pico 2 W, only to measure
python3 tools/elrs_tx_bench.py fixed 10 40 0 79  # step 2
python3 tools/elrs_tx_bench.py hop 41 0 40 79    # step 3; without channels it visits all 80, 10 minutes
```
