# Test 7: the Pico 2 W follows a hopping ExpressLRS signal

**Status: pass against the ESP32-S3 as transmitter. Not yet tried with a real ExpressLRS radio.** 2026-12-29.

The Pico 2 W hops over all 80 channels in step with a 150 Hz ExpressLRS transmitter and decodes its sticks, using only
its own Wi-Fi chip. The transmitter was the S3 of [Test 6](../test-6/README.md), at its lowest power, distance not
recorded.

| Check | Result |
|---|---|
| Binding ID given, first run | Following within 2 s; 2250 of 2250 packets in the next 16 s |
| `learn`: nothing given, 40 s run | ID and hop order worked out from the air in 11 s, both right; 3797 of 3797 packets in the next 27 s |
| No commands to either board, S3 restarted while the Pico ran | Signal lost, found again in about 5 s, then 100% until the check ended 9 s later |
| Retune | 112 us at most; the gap between packets is 798 us |

Both ends are this project's own code, so this does not show that a real radio is received. Channel numbers, hop order
and checksums are the ones that followed a real radio in [Test 3](../test-3/README.md).

## By itself, from power-up

Flash `lora_hop` once. From then on the Pico follows the S3's Test 6 firmware as soon as it has power. No PC, no
command. **Its green LED is on exactly while the S3 shows green**, and off during red and blue. Both take the colour from
the hop place, so the LEDs can only agree while the Pico follows. Without a signal it stays dark and keeps looking.

```sh
esp32s3-lora24/build-hop.sh /dev/ttyUSB0         # S3
pico2w-lora24/flash.sh lora_hop                  # Pico 2 W
```

Confirmed by the owner's eye, 2026-12-29: the S3 cycles its colours, the Pico's green LED pulses in step with it, and it
stops when the S3 is powered off.

## Commands, for other transmitters

`lora_hop`, `lora_rx` and `lora_trx` also take commands. Open the Pico's USB serial port and type:

| Command | Does |
|---|---|
| `/hop 3985579d` | Follows the transmitter with these binding-ID bytes 2 to 5 |
| `/hop learn` | Finds out ID and hop order from the air, if IQ is set right: `/iq 1` for an odd last ID byte, `/iq 0` for an even one |
| `/packets 0` | Prints no single packets, only the summary each second |
| `/elrs 41` | Stays on one channel |
| `/elrs -1` | Back to ordinary LoRa |

The summary shows the state (`search`, `learn`, `follow`), packets in the last second, quality, and the first five
channels. **It is a listener:** no telemetry, no receiver output, not for flying.

## How it works

- The Pico's second core decodes, and runs the same hop follower as the S3 (`elrs_link.h`). It works out when the next
  hop is due and tells the Wi-Fi chip ahead of time.
- The Wi-Fi chip's own CPU retunes at that sample, 100 us after a packet's end (`hop_check()` in `src/chip.c`).
- Samples lost while it retunes are replaced with silence, so the count of samples stays the clock for everything.

## Measure it again

With the two firmwares above. The script takes over until the next power cycle.

```sh
python3 tools/pico_hop_test.py 20                # or: 40 learn
```

**Not tested:** a real radio, range, weak signals, a transmitter that disappears and returns, 100 Hz Full mode.
