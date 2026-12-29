# Test 11: the Pico 2 W and the ESP32-S3 both ways at 250 and 500 Hz

**Status: pass.** 2026-12-29. [Tests 9 and 9a](../test-9a/README.md) at 150 packets a second, now also at 250 and 500. No LoRa
chip on either side. The TX16S was switched off.

**Either board can now be the ExpressLRS transmitter, at all three rates.** With the Pico 2 W in that role the link is two-way; the
S3 does not yet listen for telemetry in it.

The transmitter sends at 250, 500 and 150 in turn, a minute each, by itself from power-up. The follower finds each rate by
itself. Nothing was sent to either board.

## Both ways: the Pico 2 W transmits, the S3 follows and answers

| | 250 | 500 | 150 |
|---|---|---|---|
| **Pico to S3**, stick packets | 7126 of 7637, 93.3% | 16491 of 22223, 74.2% | 6610 of 7083, 93.3% |
| **S3 to Pico**, answers | **484 of 484** | **1433 of 1437** | 450 of 451 |
| Failsafes | 0 | 0 | 0 |
| Counted for | 33 s | 48 s | 50 s |
| First answer after the rate began | 21.9 s | 10.0 s | 7.1 s |

At 250 the time includes the S3's restart; it searches 150 first.

**The stick packets that are missing are given up on purpose.** The S3 needs about 4.6 ms to change to sending and back: 1 packet
in 15 at 150 and 250, about 4 at 500. A real ExpressLRS radio normally asks for fewer answers at 500 (1:128, here 1:16), so
it would cost less.

The Pico missed no slot. It is ready to send 412 us after it stops listening; at 500 there are 493 us between packets,
and 45 of those are for the amplifier.

## One way: the S3 transmits, the Pico 2 W follows

| | 250 | 500 | 150 |
|---|---|---|---|
| Packets a second | 234.5 of 234.4 | 445.1 of 468.8 | 140.8 of 140.6 |
| Received | **100%** | **95%** | **100%** |
| Seconds without sticks | 0 | 0 | 0 |
| Counted for | 42 s | 51 s | 50 s |

The missing packets at 500 are about as many as the Pico cuts short to answer, 1 in 16. It does not yet use the way of reading
damaged packets described below, which would probably save them.

**The S3 as the transmitter does not listen for the answers**, at any rate: it stays keyed for the whole run. The Pico sends
them, as to any radio.

## Run it

```sh
pico2w-lora24/flash.sh lora_hop_tx                       # both ways
WHAT=FOLLOW esp32s3-lora24/build-listen.sh /dev/ttyUSB0
python3 tools/both_ways_test.py                          # counts; restarts the S3, sends nothing

pico2w-lora24/flash.sh lora_hop                          # the other way round
WHAT=HOP esp32s3-lora24/build-listen.sh /dev/ttyUSB0
```

After that they need only power. A radio nearby should be off: the follower may choose it instead.

**Bench use only:** throttle down, disarmed, lowest power, with the made-up phrase `buzz-bench-test-6`.

## What was found

- **At 500 the Pico heard every answer but could read only 42% of them** at first (605 of 1438). Only the last one or two symbols
  were wrong, by one step. The cause is not proven; the likely one is that the Pico stops listening before the S3's answer
  has quite ended. Listening 80 us longer made it miss its next packet every time.
- Those last symbols hold only check bits, and the 4/6 coding of this rate can tell that a bit is wrong but not which. So if the packet's checksum
  fails, the Pico now takes the data bits as they are and tries the checksum again (`elrs_decode_plain`). About two thirds of the answers
  needed that. Nothing changed on the air.
- The Pico makes only what follows the preamble and sync word of each packet, now at every rate. The PC test compares that with
  the whole packet.

## What this test cannot show

Both ends are this project's own. That the receivers and the answers agree with real equipment at these rates is shown by
[Test 10](../test-10/README.md). **The transmitters have not been tried with a real ExpressLRS receiver**, at any rate.
