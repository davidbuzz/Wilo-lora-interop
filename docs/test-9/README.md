# Test 9: the Pico 2 W sends as a hopping ExpressLRS transmitter, the ESP32-S3 follows

**Status: the Pico as a sender passes; the S3 as a receiver FAILED the owner's requirement**, which is to follow any
transmitter by itself from power-up. In this test it had the Pico's made-up ID built in and ignored every other radio.
The pass covers only our own two boards. 2026-12-29. Tests 6 and 7 with the roles swapped: this time the Pico 2 W hops as the transmitter and
the S3 as the receiver. Both do it by themselves from power-up. No LoRa chip on either side.

| Check | Result |
|---|---|
| Packets | **3990 of 3990** stick packets in 28.5 s, quality 100% throughout, no failsafe |
| Start | The S3 was following 0.8 s after its restart |
| Pico: samples named late | none |
| Pico: retune between packets | 104 us; the gap is 798 us |
| Pico: work per packet | 3.4 ms of the 6.67 ms available |
| Sticks | Throttle down and disarmed in every report |

Both ends are this project's own code. The S3's receiver followed a real ExpressLRS radio in [Test 3](../test-3/README.md),
so it judges the Pico's packets as it would a real radio's.

## Run it

```sh
pico2w-lora24/flash.sh lora_hop_tx                       # Pico 2 W
WHAT=FOLLOW esp32s3-lora24/build-listen.sh /dev/ttyUSB0  # S3: builds, then replaces only the app
# or, without building: esptool --chip esp32s3 -p /dev/ttyUSB0 write-flash 0x10000 esp32s3-lora24/firmware/s3-follow/esp_sdr.bin
```

These files now also contain [Test 9a](../test-9a/README.md): the S3 answers, which costs it 1 packet in 15, and the Pico's LED
needs those answers. The figures above are from before that.

After that they need only power. The S3 cycles red, green, blue while it follows, and the Pico's green LED is on while
the S3 should show green. Confirmed by the owner's eye, 2026-12-29: both boards go green together. When the S3 loses the Pico, it blinks red.

`python3 tools/s3_follow_test.py 30` counts packets. It restarts the S3 and otherwise only listens.

**Bench use only.** The Pico sends all the time it has power, at -4 dBm, its lowest setting: throttle down, disarmed,
with the made-up phrase `buzz-bench-test-6`. The S3's saved binding to a real radio is kept, but this firmware does not
use it. The S3 drives no output pin.

## How it works

- The Pico makes each packet up to three slots ahead: 5869 numbers, one per microsecond, each naming a stored tone. The
  first 2560, preamble and sync word, never change, so only the rest is made and sent to the Wi-Fi chip.
- The Wi-Fi chip's own CPU keeps the time: retune after every fourth packet, amplifier on 45 us before the packet,
  then every microsecond the next tone (`plan_slot()` in `src/chip.c`).
- The chip's radio library sends only with its oscillator between 2400 and 2483 MHz. Channels start at 2400.4 MHz, so
  the oscillator is 2.6 MHz above each channel.

**Not tested:** a real ExpressLRS receiver, range, transmitted power and spectrum, long runs.
