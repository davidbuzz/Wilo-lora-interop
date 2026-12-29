# Test 9a: full bi-directional LoRa + ELRS + hopping between Pico 2 W and ESP32-S3

**Status: pass.** 2026-12-29. The Pico 2 W hops as the transmitter ([Test 9](../test-9/README.md)) and the
ESP32-S3 now answers it, on the hopping channel, in the slot that ExpressLRS keeps empty for that (1 in 16). Both do it
by themselves from power-up. No LoRa chip on either side. The LEDs on both boards were
confirmed by the owner's eye.

| Check (30 s, the S3 restarted, nothing sent to either board) | Result |
|---|---|
| S3 to Pico, and confirmed back | **252 of 252** answers, 9 to 10 a second |
| Answers not sent | 1, the first after the restart: too late, so it was skipped |
| Answers with a wrong checksum at the Pico | none |
| Pico to S3 | 3542 of 3794 stick packets, 93.3%; failsafes 0 |
| Pico: slots missed | 1, at its start |
| Sticks | Throttle down and disarmed in every report |

**The missing 6.7% is deliberate.** The S3 needs about 4 ms to change from receiving to sending, and the gap between
packets is 0.8 ms. So it gives up the packet before each answer, 1 in 15. No other packet was lost.

## Run it

As [Test 9](../test-9/README.md): the same two firmware files, which now contain both tests. After that they need only power.

- S3: cycles red, green, blue while it follows.
- Pico, green LED: **on together with the S3's green only while it gets answers. Quick flicker: sending, but no answers.**

`python3 tools/s3_follow_test.py 30` prints the counts above.

## How it works

- Every answer has a running number. The Pico sends the last number it received back as channel 4, and the S3 counts
  it as confirmed only when it sees its own number again. So the count covers both directions.
- S3 (`diagnostics/elrs_reply.h`): stops receiving after packet 14 of 0 to 15, plays the answer through the DAC, and is
  back in time for packet 1. The chirp tables take 7 ms to make, so they are made once and stay in one of the three
  memory banks; the receiver uses the other two.
- The S3 dates packets by when they are decoded, most of a millisecond late. For the answer it goes back to the
  time of the samples (`elrs_first_began`, `elrs_lag`). Before that, the last symbol came after the Pico had stopped listening.
- Pico: the Wi-Fi chip has one memory for the received samples and for the tones it sends. After listening, the tones are
  loaded again (0.56 ms), and it is ready to send 0.69 ms after the packet's end. Little is left of the 0.80 ms gap.

**Limits.** Only the timing, hopping and packet format of the answer follow ExpressLRS. The meaning of its data bytes was not
checked against a real radio, and signal strength is sent as 0. **Not tested:** a real ExpressLRS radio or receiver,
range, transmitted power and spectrum, long runs.
