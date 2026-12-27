# Test 4: fly a small drone from the RadioMaster

**Status: in progress. Not flown, and not yet tried on air.**

The drone is an M5Stack Stamp Fly running ArduPilot. The goal is one chip: the
drone's own ESP32-S3 receives ExpressLRS with its Wi-Fi radio on one core, and
ArduPilot flies on the other. No ESP-NOW, no joystick, no second board.

## Step 1: a receiver fit for flight (done on the bench)

Developed on the S3 DevKitM. New since Test 3:

- **Binding.** It follows one radio only and ignores all others.
- **No PC.** From power-on it looks for that radio. While bound it never transmits.
- **Sixteen channels.** Sticks, channel 5 (arm) and the switches, decoded.
- **Failsafe.** 250 ms without a good packet and output stops. It resumes only
  after 10 good packets and once every switch position is known again.
- **Recovery** from lost samples, a stopped receiver and a hung program.
- **Oscillator tracking.** The saved tuning is corrected as the chip warms up.
- **CRSF or SBUS** on GPIO17, useful for any other flight controller.

| Bench check | Result |
|---|---|
| CRSF, 420000 baud, read back from the pin | 100 of 100 frames, idles high |
| SBUS, 100000 baud inverted, read back from the pin | 100 of 100 frames, idles low |
| Samples lost on purpose | carried on |
| Receiver stopped on purpose | restarted by itself |
| Program hung on purpose | restarted after 1.5 s, receiving again |
| Radio used by a PC command | back to receiving by itself |
| Tuning value too low / too high | reads 1 / 2, so the correction goes the right way |

Log: `bench-recovery.log`. Host test: `tests/elrs_out_test.c`.

Commands: `tools/elrs_fly.py bind | show | out crsf|sbus | pin | forget`.

## Step 2: the whole receiver on one core (next)

Today it uses both cores. Measured or estimated share of one 240 MHz core:

| Part | Now |
|---|---|
| Mix and decimate 16 to 4 MS/s | about 55% (estimated from the instruction count) |
| Resample to 812.5 kS/s | about 40% (measured with the next line: 62%) |
| FFTs | 20% (measured) |

It also holds 192 KB of RAM for samples.

## Step 3: join it to ArduPilot (after step 2)

ArduPilot has this board as `esp32s3m5stampfly`. Its own Wi-Fi must be off, since
the radio is ours. Open questions: free RAM, whether ArduPilot fits on one core,
and that saving parameters to flash stops both cores for a moment.
