# Test 8: the Pico 2 W follows a real ExpressLRS radio

**Status: pass.** 2026-12-29. A Raspberry Pi Pico 2 W with no LoRa chip finds a RadioMaster TX16S MK3 by itself, follows
it over all 80 channels and reads its sticks. No PC, no command, nothing told to it about the radio.

In [Test 7](../test-7/README.md) both ends were this project's own code. Here the sender is a real ExpressLRS radio, so
this is the first proof that the Pico's receiver works with ExpressLRS equipment.

| Step | Result |
|---|---|
| 1. Rehearsal: the S3 with an ID unknown to the Pico, and the other IQ setting | **Pass**: ID, hop order and IQ right; 100% of packets |
| 2. The TX16S, S3 unplugged | **Pass**: following 6 s after it was first heard. Again, after a power cycle of the Pico, 6 s after the Pico appeared on USB |
| 3. Reception, at least 99% | **Pass**: 18983 packets in 135 s, where 18986 are due. Seconds in which following began or the radio went off are not counted |
| 4. Sticks | **Pass**: channels 1 to 4 each covered 174 to 1811 and came back to rest |
| 5. Radio off and on | **Pass**: failsafe within the second, search 2 s later. When the radio was heard again, following within about a second, without learning |

The owner saw the LED pulse, also after the power cycle and after the radio's return.

## Run it

Flash `lora_hop` once (`pico2w-lora24/flash.sh lora_hop`). **Power off the S3**: it is a transmitter too, and the Pico
takes the first one it hears. Give the Pico power and switch on the radio at `150 2.4G`.

| Green LED | Means |
|---|---|
| Dark | No radio heard; it keeps looking |
| Fast flicker | Radio heard, working out its hop order, about 5 s |
| Slow pulse, 0.43 s in every 1.28 s | Following |

What it reports each second can be read on its USB serial port. **That includes the radio's binding ID**, so do not
publish it. It is left out here.

## What is new since Test 7

- The Pico knows no ID beforehand, except the S3 test sender's, which it need not learn.
- The radio's ID also decides on normal or inverted IQ. While nothing is heard, the Pico changes it every 5 s.
- It remembers the last radio until it loses power.

## What this does not show

- It is a listener: no telemetry, no receiver output. **Not for flying.**
- The sticks were moved together, so which stick is on which channel was not checked, except throttle, which rests low.
- Range, weak signals, other packet rates, several radios at once and long runs. Distance and radio power not recorded.
