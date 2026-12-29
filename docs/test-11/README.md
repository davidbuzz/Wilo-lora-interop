# Test 11: the Pico 2 W and the ESP32-S3 both ways at 250 and 500 Hz

**Status: pass.** 2026-12-29. [Tests 9 and 9a](../test-9a/README.md) at 150 packets a second, now also at 250 and 500. No LoRa
chip on either side. The TX16S was switched off.

**Either board can be the ExpressLRS transmitter, at all three rates, and the link is two-way whichever it is.** This was first
called a pass while the S3 as the transmitter could not hear telemetry. That was wrong: see the two bugfixes below.

The transmitter sends at 250, 500 and 150 in turn, a minute each, by itself from power-up. The follower finds each rate by
itself. Nothing was sent to either board.

## Both ways: the Pico 2 W transmits, the S3 follows and answers

| | 250 | 500 | 150 |
|---|---|---|---|
| **Pico to S3**, stick packets | 5740 of 6279, 91.4% | 16562 of 22403, 73.9% | 6629 of 7140, 92.8% |
| **S3 to Pico**, answers | **406 of 406** | **1433 of 1437** | **458 of 460** |
| Failsafes | 0 | 0 | 0 |
| Counted for | 27 s | 48 s | 51 s |
| First answer after the rate began | 13.8 s | 9.6 s | 6.8 s |

**The stick packets that are missing are given up on purpose.** The S3 needs about 4.6 ms to change to sending and back: 1 packet
in 15 at 150 and 250, about 4 at 500. A real ExpressLRS radio normally asks for fewer answers at 500 (1:128, here 1:16), so
it would cost less.

The Pico missed no slot. It is ready to send 412 us after it stops listening; at 500 there are 493 us between packets,
and 45 of those are for the amplifier.

## Both ways: the S3 transmits, the Pico 2 W follows and answers

| | 250 | 500 | 150 |
|---|---|---|---|
| **S3 to Pico**, packets | 11858 of 11867, 99.9% | 19916 of 21076, 94.5% | 5793 of 5804, 99.8% |
| **Pico to S3**, answers | **801 of 801** | **1405 of 1425** | **398 of 401** |
| Seconds without sticks | 0 | 0 | 0 |
| Counted for | 54 s | 48 s | 44 s |

The missing packets at 500 are about as many as the Pico cuts short to answer, 1 in 16.

The S3 stops sending when the packet before an empty slot has ended, listens 0.2 ms later, and reads the answer. It then skips one
packet to get ready to send again; at 500 it is ready 0.37 ms before the next. If the packet to skip would be
a SYNC packet it does not listen at all, 1 answer in 20, because a follower cannot do without SYNC.

## Two bugfixes

- **The S3 as transmitter never listened for telemetry**, since [Test 6](../test-6/README.md): it stayed keyed the whole time. No test
  asked for that direction, and it was noted instead of fixed. It now listens as described above.
- **The Pico 2 W sent none of its answers at 150** when it followed the S3: 0 of 418. Its decoder used 97 to 98% of its processor core
  at this rate. Learning the hop order put it behind, it could not catch up, and every answer was ready about 13 ms too late. With
  the TX16S it had just managed to. The decoder now needs 90%, with the same results, and no answer was late.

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
