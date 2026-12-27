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

## Step 2: the whole receiver on one core (done on the bench)

Before, it used both cores: 54% of one for mixing and decimating, 62% of the
other for resampling (about 40%) and FFTs (20%). Together 116%.

Now one vector routine (`lora_chip.S`) makes each LoRa chip directly from 20 ADC
samples, and everything runs on core 1. Other work there is not possible: its
interrupts stay off.

| Check | Result |
|---|---|
| Load on core 1 | 61.5% while searching for the radio |
| Vector routine against the same thing in C | identical, 1000 of 1000 |
| Simulated packets, +20, 0 and -4 dB | 360 of 360 (old receiver 359) |
| Simulated packets, -6 dB | 100 of 120 (old receiver 104) |
| Following a made-up radio | 305 hops, no samples lost, retune at most 61 us |

Not yet tried with the real radio. It still holds 192 KB of RAM for samples.
`ELRSCORES 2` gives the old way back, `ELRSLOAD` shows the load. Log:
`bench-one-core.log`.

## Step 3: join it to ArduPilot (after step 2)

ArduPilot has this board as `esp32s3m5stampfly`. Its own Wi-Fi must be off, since
the radio is ours. Open questions: free RAM, whether ArduPilot fits on one core,
and that saving parameters to flash stops both cores for a moment.

## ArduPilot alone on the Stamp Fly, one core (`bench-ardupilot-one-core.log`)

Cut-down ArduCopter (no EKF, compass, logging or Wi-Fi), USB power, motors not powered, no receiver yet:

- the flight loop starts about 16 s after power-on and holds 150 Hz
- core 0 is about 58% busy (main loop 30%, gyro reading 16%); core 1 is free for the receiver
- 241 KB of memory is free. The receiver's sample buffer needs 192 KB as it is now, and radio start-up needs more

The first 15 s of load figures are from start-up, before the gyro is read, and do not count.

## Receiver with two sample banks (`bench-two-banks.log`, development board)

128 KB instead of 192 KB of sample memory: 60 s of listening without a lost sample, load unchanged at 61.5% of a core; 1013 made-up hops without a lost sample.

## ArduPilot and the receiver on one chip (`bench-ardupilot-with-receiver.log`, Stamp Fly)

`stampfly/elrs_receiver` is the receiver as an ESP-IDF component; hops and packets are handled on core 1. First run, 41 s with both going, no radio switched on, USB power:

- receiver: 63.2% of core 1, no lost samples, no restarts
- ArduPilot: steady 150 Hz, core 0 about 61% busy
- free memory: 13 KB, largest piece 7 KB. That is little; stacks and network code can still be cut

Not tested yet: any packet from the radio, following its hops on this board, sticks, arming, failsafe, saving parameters while the receiver runs.
