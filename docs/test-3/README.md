# Test 3: the ESP32-S3 follows an ExpressLRS radio's hops

Prepared 2026-12-28. **Result: not run yet.** The code is on the S3 and passes every check that needs no radio.

In [Test 2](../test-2/README.md) the S3 stayed on one frequency and caught about 30% of the packets, and only that many
because it hears every fourth channel. Here it should move with the radio and catch nearly all of them.

## How it works

It all runs on the S3; the PC only displays. The code is `elrs_link.h` (logic) and `elrs_rx.h` (radio) in
[`esp32s3-lora24/main`](../../esp32s3-lora24/main/).

1. **Search.** Wait on the sync channel, 2441.4 MHz, for a SYNC packet with a correct checksum. It gives the packet
   counter, the place in the hop order and binding-ID bytes 3 to 5.
2. **Learn.** The hop order also depends on byte 2, which is not sent. The S3 stays put, notes the hop places at which
   packets get through, and tries all 128 values that matter. The right one puts the packets on the fewest channels. No
   binding phrase is needed.
3. **Follow.** Retune after every fourth packet, in the 0.8 ms gap before the next. Each packet received corrects the
   clock. After 2 s without a packet, search again; the hop order is remembered.

The hop order is ELRS 3.6.3's: a generator seeded with binding-ID bytes 2 to 5 shuffles the 80 channels, and the sync
channel comes first in each round. ELRS 4.x is not supported.

### Fast retuning

libphy's own retune calibrates the oscillator each time. That blocked the decoder long enough to lose samples. The S3
now calibrates all 80 channels once at the start, about 0.1 s, and loads the saved values on each hop.

| Retune, following a made-up radio | Longest | Dropouts |
|---|---|---|
| libphy, frequency only | 2.3 ms | 6 in 305 hops |
| libphy, full channel change | 2.8 ms | 9 in 305 hops |
| **Saved calibration (used)** | **0.06 ms**, typically 0.04 | **0 in 915 hops** |

The saved values are for the temperature at the start. A long run with a large temperature change is untested.

### LED

- **Red, green, blue, pause, repeating:** following the radio and receiving packets.
- **Off:** searching or learning.
- **Red once a second:** not receiving; the S3 is sending its own beacon.

## Checks that need no radio

| Check | Result |
|---|---|
| Hop logic against 240 simulated radios, 0 to 50% loss, ±20 ppm, one second of silence | Right hop order in all 240; on the right channel throughout, within the simulated loss |
| Hop logic on the packets recorded from the TX16S in Test 2 | Learned the hop order in 4.4 s; 6786 of 6878 packets fit the timing and checksum |
| Oscillator in range after each of 400 fast retunes over 80 channels | 400 of 400 |
| Same with deliberately wrong values | 0 of 400, so the check can fail |

These do not show that packets are received while hopping. Only the radio can.

## Run it

Radio: `150 2.4G`, 10 mW, as in Test 2. S3 on USB. From the project folder:

```sh
/home/buzz/venv-ardupilot/bin/python tools/elrs_rx.py --hop --log docs/test-3/hop.log
```

It should find the radio within a few seconds, learn for about 5 seconds, then print one line a second with the share of
packets received. Up to 15 of 16 is the most to expect if the radio leaves its telemetry slots empty (1:16). Stop with
Ctrl-C for a summary.

**Pass** if it follows for at least a minute, receives on all 80 channels, and catches clearly more than Test 2's 30%.
Also check: move the sticks; switch the radio off and on, and see that it finds it again.

If it learns but then loses the radio, try `--guard 0`, `--guard 200` or `--method 1`.

## Repeat the bench checks

```sh
gcc -std=gnu11 -O2 -Iesp32s3-lora24/main/common tests/elrs_link_test.c -o /tmp/elrs_link_test && /tmp/elrs_link_test
gcc -std=gnu11 -O2 -Iesp32s3-lora24/main/common tests/elrs_link_replay.c -lm -o /tmp/elrs_link_replay
/tmp/elrs_link_replay < docs/test-2/s3-150hz-long.log
```

On the S3's serial port: `ELRSLOCK`, and `ELRSTUNE 3 300`.
