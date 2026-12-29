# Test 10: interop with the TX16S

**Status: successful.** 2026-12-29. The S3 and the Pico 2 W each have a two-way link with the TX16S at 150, 250 and 500
packets a second. For every "answers" below, the owner saw C on the TX16S while only that board answered.

| | S3 receives | S3 answers | Pico 2 W receives | Pico 2 W answers |
|---|---|---|---|---|
| 150 | **Pass** | **Pass** | **Pass** | **Pass** |
| 250 | **Pass** | **Pass** | **Pass** | **Pass** |
| 500 | **Pass** | **Pass** | **Pass** | **Pass** |

Model Match on and off, and the S3's gain: **pass**, below. The steps are at 150 unless they say otherwise.

The goal is 100% compatibility with ExpressLRS 3.x, taken from its published source and proven on a real RadioMaster
TX16S MK3. Our own two boards agreeing with each other does not count: that hid the mistakes listed below.

| Step | Pass mark | State |
|---|---|---|
| 1. S3 receives | From power-up, no ID built in, it finds the TX16S, learns its hops and follows | **Pass** |
| 2. Pico 2 W receives | The same, with the firmware changed since Test 8 | **Pass** |
| 3. Right I/Q direction | Senders and answers use the direction ExpressLRS uses for their ID | **S3: pass**, the TX16S accepts its answers. As a transmitter (Tests 6, 9): corrected, not proven |
| 4. Model Match | Both boards follow the TX16S with Model Match on | **Pass**: both boards follow, and both take their model number from the radio |
| 5. Standard answers | Every field and the telemetry ratio as in the source; checked on a PC against ExpressLRS's own code | **Pass**; the signal strength is approximate |
| 6. Both ways | The TX16S shows telemetry from the S3, with right values | **Connects: pass.** Values not checked yet |

## The radio's settings

Read by the owner from the TX16S's ExpressLRS page (SYS, Apps, ExpressLRS) on 2026-12-29:

| Setting | Value | What it means for these tests |
|---|---|---|
| Version | v3.6.3 FCC915 | The version of the source we compare with |
| Packet Rate | 150 2.4G | At the start; later 250 and 500 too |
| Telem Ratio | 1:16 (281bps) | One slot in 16 is for the receiver's answer; agrees with the rate we measured |
| Switch Mode | Wide | Received by both boards; the PC check covers both modes |
| Antenna Mode | Gemini | See below |
| Link Mode | Normal | |
| Model Match | Off (ID:0) | At the start; switched on for step 4 |
| TX Power | 10mW Dyn | Dynamic power, 10 mW at most |

The page also lists VTX Administrator, WiFi Connectivity, Backpack, BLE Joystick and Bind, with no values shown.

**Gemini** sends each packet twice at the same time, on two channels 40 apart (`FHSSGeminiFreq`). Our boards listen and answer
on the first one only, as a genuine receiver with one radio does. They do not use the second copy.

**Dyn** lets the radio set its power from the receiver's answers. An RSSI of -5 dBm or stronger means "too strong", and
the radio then lowers its power at every answer (`dynpower.cpp`), even with Dyn off. Until this
was found, the S3 sent 0 and so asked for less power all the time. At 10 mW that does nothing, as it is the lowest level.

## Step 4: Model Match

Switched on by the owner, receiver number 0. That is not the same as off: the radio changes 6 bits of the ID in its SYNC packets.

| | Result |
|---|---|
| Pico 2 W | Follows, 100% |
| S3 | Follows after 12.9 s, 131.2 packets/s over 28.9 s, no failsafe |
| TX16S, while the S3 answered | Showed "model mismatch" |

The S3 could not follow at first: it needs two SYNC packets that agree, and forgot the first. "Model mismatch" is what the
radio should show for a receiver without this model's number. The radio sends the number when Model Match is switched while it is
connected, and a receiver saves it. The S3 now does this too.

Tried by the owner switching it off and on: the S3 received number 0 0.5 s after it saw the change, saved it in its flash, and
matched 2.5 s later. The sticks stop for those 2.5 s, as the receiver has to stop to write. Not tried: a number other than 0.

## Steps 1 and 2: receiving

`150 2.4G`, nothing sent by either board. The S3 was restarted for each run. Distance not recorded.

| | S3, run 1 | S3, run 2 | Pico 2 W |
|---|---|---|---|
| Following after | 17.5 s | 16.3 s | not measured |
| Stick packets | 6020 in 43.9 s, about 98% | 6145 in 43.9 s, about 99.8% | 100% in the seconds sampled |
| Lowest quality | 28% | 96% | 100% |
| Failsafes | 0 | 0 | none seen |

All four sticks covered 174 to 1811 on the S3 in run 1. **The cause of that run's dip is not known**; it did not come back.

## Step 6: both ways

The S3 answers at its lowest power, about 9.5 times a second, by itself from power-up. The boards and the radio are about 30 cm apart.

| Check | Result |
|---|---|
| ExpressLRS menu of the TX16S, read by the owner | **C**, connected |
| S3 unplugged | Changed to - |
| S3 plugged in again | C again after 11 s |
| SYNC interval of the radio, heard by the Pico | 6.4 s while connected, 2.1 s without the S3's answers, as in ExpressLRS's source |

The S3 answers only the bench sender and the radio whose binding is saved in its flash.

**With the chip's automatic gain the S3 lost packets that the Pico did not:** 91% of what was due while answering, 56% with one
failsafe in one run of only listening, against 100% at the Pico. See the next part.

### The S3's gain

The chip's automatic gain is made for Wi-Fi. With the radio lying still about 50 cm away, it was compared with fixed gains:

| Gain | SNR | Samples clipped |
|---|---|---|
| Automatic | about 0 dB | 4% |
| Fixed, 10 to 40 | 10.5 to 11 dB | 0.01% at 40 |
| Fixed, 50 to 82 | | 12 to 43% |

All of them received 131 packets/s, the most possible while answering at 1:16. The S3 now sets the gain itself after each hop, from
the level it measures. First run, 59 s from power-up: 131.1 packets/s, quality 92 to 93%, no failsafe, SNR mostly 10 to 12 dB,
gain 37 to 44.

**Radio carried around**, from power-up: to the far side of the room and back, waved in all directions. 84 s: 130.9 packets/s,
quality 89 to 93%, no failsafe, worst 2 seconds 128.7 packets/s. The gain moved between 39 and 68. The first step, 10 cm from the
S3, was probably over before the S3 followed: the gain never went below 39. So 10 cm was measured
separately, below.

**Antennas about 10 cm apart**, radio still, from power-up: 131.1 packets/s over 59 s, quality 92 to 93%, no failsafe, gain 24 to 29,
nothing clipped once following. It took 25.5 s to follow, against 14.9 and 15.7 s in the two runs above.

**Gain in dB**, radio still at about 30 cm: from 10 to 50 a step adds about 0.85 dB. Below 10 it is uneven (5 gives slightly
more than 10). Gain 30, measured three times: 29.7, 28.1 and 30.2 dB.

The heavy packet loss has not come back since the S3 sets its own gain. The automatic gain was not repeated on the same walk, so this
is strong evidence for the cause, not proof.

**Signal strength sent to the radio:** worked out from the measured level and the gain. Its zero point is not calibrated but
taken from what 10 mW should give at 10, 30 and 50 cm, so expect it to be wrong by about 6 dB. At 10 cm it sent -11 to -12 dBm.

**While searching the gain stays at 45.** At 70 the S3 needed about 24 s to follow a radio at 10 cm, at 30 about 13 s, three
times each. Adjusting it during the search was tried too and dropped: it changed in the middle of packets.

## Step 5: against ExpressLRS's own code

`python3 tests/elrs_official_test.py` compiles the packet code of ExpressLRS 3.6.3, unchanged, and compares: hop order,
stick packets both ways (both switch modes, 16 channels), SYNC, the answer byte for byte, and the confirmation of data
from the radio. All agree.

The S3 gives up one packet before every answer. At telemetry ratios 1:2 and 1:4 it answers only every 8th slot.

## 250 and 500 packets a second

These are the usual rates in the RC hobby; 150 and slower are for long range. One firmware does all rates. From power-up it tries each rate with both I/Q directions until it hears a radio, with no command.

### 250

`250 2.4G`, telemetry 1:16, Model Match on, radio lying still, antennas about 10 cm apart. The radio then sends 234.4 packets a second.

| | Pico 2 W | S3 |
|---|---|---|
| Packets a second | 233 to 235 | 233.3 over 23.9 s |
| Quality | 98 to 100% | 100% |
| Failsafes | none seen | 0 |
| Following after | about 15 s | 18.5 s |

Both search 150 first, for 10 s.

### Answers at 250

- **S3:** followed for 24 s while answering: 387 answers sent, 1 not sent, 218.6 packets a second, quality 92 to 93%, no failsafe.
  The owner saw C on the TX16S while only the S3 answered.
- **Pico 2 W:** 3666 answers sent in 234 s, none late, 0.12 to 0.18 ms to spare, 98 to 100% of the packets received. The
  owner saw C while the S3 was held in reset. At first it was 0.16 ms too late: loading the stored tones took 0.56 ms.
  They are now half as long and take 0.28 ms. `/bind` makes it answer the radio it follows, also after a power cycle.
- **Model Match with the Pico:** on, the TX16S showed "model mismatch", as it should for a receiver without its number.
  Off, the message went and the sticks came through.
  At 150, switched off and on again while connected: the Pico received number 0, saved it in its flash, matched from then on,
  and the sticks came through with Model Match on.
- The two extra up-chirps at SF6 both carry the value 1: read from raw recordings of the TX16S, all 8 packets.

### 500

`500 2.4G`, telemetry 1:16, Model Match on, radio lying still.

- **S3:** followed after 21.4 s, about 341 packets a second, quality about 73%, no failsafe; 1099 answers sent, 1 not sent.
  The quality is lower because it needs about 4.6 ms around each answer and gives up the packets in that time; at
  ExpressLRS's usual ratio for 500, 1:128, it would lose far fewer (not tried). In the first 10 s the quality was only
  about 42%. It recovered by itself; the cause is not known.
- **Pico 2 W:** 6688 answers sent, none late, 0.09 to 0.14 ms to spare, quality 92 to 100%. The gap between packets is too
  short, so it stops listening 0.14 ms before the end of the packet before an answer. That part holds only check bits.

### Answers at 150 from the Pico 2 W

At first none went out: preparing one takes 13 ms, and it was started only 12 to 16 ms ahead. It now starts 20 to 24 ms
ahead at this rate. Then 546 answers in 60 s, 6 late at the start and none after that, 100% of the packets received.

### The coding at 500, and the bits left over

Worked out from raw recordings of the TX16S:

- 4/6 is the 4/8 code without its last two check bits: check 1 = d0^d1^d2, check 2 = d1^d2^d3. The order of the bits, the
  Gray code and the whitening are the same. 32 of 32 error-free packets agree with one checksum seed.
- At 250 and 500 the last symbol has 4 bits to spare. They repeat bits 1 to 4 of the packet's own bit stream. We sent
  zeros there at first. 150 has spare bits too; those were not examined.

### What differs, from ExpressLRS's source

| | 150 | 250 | 500 |
|---|---|---|---|
| Spreading factor | 7 | 6 | 5 |
| Error correction, long interleaved | 4/8 | 4/8 | 4/6 |
| Packet to packet | 6666 us | 4000 us | 2000 us |
| Packet on the air | 5868 us | 3328 us | 1507 us |
| Number in SYNC | 7 | 6 | 4 |

At SF6 there are two more up-chirps before the payload, and its first 8 symbols carry all their bits.
The same at SF5. The bit layout for 150 and 250 is the one in `tools/elrs_phy.py`, worked out by the waybeam-sdr project.

The Pico's code for 250 and 500 also passes on a PC: `python3 pico2w-lora24/tests/test_host.py`.
The Pico's `/rate 150`, `/rate 250` or `/rate 500` holds one rate; `/rate 0` searches again.

## What was wrong

- **S3 receiver:** had the Pico's made-up ID built in (Test 9) and ignored every other radio. Now it learns any.
- **I/Q direction of all our senders (Tests 6, 9, 9a):** reversed. ExpressLRS inverts I/Q for an odd last ID byte. Our
  name "inverted" is the LR1121's standard: the TX16S, with an even ID, is received only that way, by both boards. A
  real receiver would very probably not have heard them. See `ELRS_INVERT` in `elrs_send.h`.
- **Made-up fields of [Test 9a](../test-9a/README.md#differences-from-expresslrs):** gone. The signal strength is approximate.

## What this test cannot show

The TX16S is a transmitter. **Whether a real receiver hears our own senders (Tests 6 and 9) needs a real receiver.**
