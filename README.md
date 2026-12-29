# Wilo-lora-interop

**ExpressLRS on ordinary Wi-Fi chips, talking to a real RadioMaster TX16S MK3.**

An ESP32-S3 and a Raspberry Pi Pico 2 W send and receive 2.4 GHz LoRa with nothing but their built-in Wi-Fi radios.
Neither has a LoRa chip: the LoRa signal is made and decoded in software. The TX16S runs its normal, unmodified
ExpressLRS firmware and treats either board as a connected receiver.

**Either board can be the ExpressLRS receiver, and either board can be the ExpressLRS transmitter**, at 150, 250 and 500 Hz.

![Waterfall of LoRa chirps: bright diagonal lines sweeping down through 0.8 MHz](docs/images/waterfall-s3.png)

*A real recording, not a drawing: one millisecond of LoRa sent by the ESP32-S3's Wi-Fi radio. Time runs to the right and frequency
upwards. Each diagonal line is a sweep, or "chirp", and the places where it jumps carry the data.*

| ESP32-S3-DevKitM-1 | Raspberry Pi Pico 2 W (RP2350) | RadioMaster TX16S MK3 |
|:---:|:---:|:---:|
| <img src="docs/images/esp32-s3-devkitm-1.png" alt="ESP32-S3-DevKitM-1 development board" height="240"> | <img src="docs/images/pico-2-w.png" alt="Raspberry Pi Pico 2 W board" height="240"> | <img src="docs/images/tx16s-mk3.jpg" alt="RadioMaster TX16S MK3 radio transmitter" height="240"> |
| Our firmware, **no LoRa chip** | Our firmware, **no LoRa chip** | Stock ExpressLRS 3.6.3, real LoRa chip |

## How it works

```mermaid
flowchart LR
    subgraph T["Transmitter: TX16S, ESP32-S3 or Pico 2 W"]
        A["Sticks"] --> B["Packet"] --> C["LoRa chirps"]
    end
    subgraph R["Receiver: ESP32-S3 or Pico 2 W"]
        D["Raw samples"] --> E["Decode"] --> F["Sticks"]
    end
    C -- "2.4 GHz, hopping" --> D
    R -. "telemetry, 1 slot in 16" .-> T
```

In the two boards, every step is software. The Wi-Fi radio only turns samples into radio waves and back.

**Faster packets use shorter sweeps.** The Pico 2 W's packets at the three rates, recorded over the air by the ESP32-S3:

![Three waterfalls: long sweeps at 150 packets a second, shorter at 250, shortest at 500](docs/images/waterfall-rates.png)

*Look for the backward sweeps in the top two: they mark where the data starts. The bottom one shows a whole stop on one channel:
four packets, then the transmitter has hopped away.*

**The link never stays on one channel.** Both ends jump together through the same order, over all 80 channels.
This is 4 seconds at 500 packets a second; packets on the same stop sit side by side, and the pattern repeats after 1.9 seconds:

![Scatter plot of received packets over time, spread over 80 channels from 2400 to 2480 MHz](docs/images/hops.png)

## As a receiver, with the TX16S

Two-way: the board follows the radio's hops and reads its sticks, and the radio accepts the board's telemetry and shows it
as connected.

| Packet rate | ESP32-S3 receives | ESP32-S3 answers | Pico 2 W receives | Pico 2 W answers |
|:---:|:---:|:---:|:---:|:---:|
| **150 Hz** | ✅ | ✅ | ✅ | ✅ |
| **250 Hz** | ✅ | ✅ | ✅ | ✅ |
| **500 Hz** | ✅ | ✅ | ✅ | ✅ |

- **Finds the radio by itself.** One firmware per board covers all three rates. Power it up and it finds the rate, learns the
  radio's hopping pattern over all 80 channels and follows, with no PC.
- **Answers only its own radio.** Like any receiver, a board is bound to its radio once and remembers it.
- **Stick positions** arrive in both boards.
- **Real telemetry:** link quality, signal strength and signal-to-noise ratio, in the slots the radio leaves free for them.
- **Model Match:** both boards follow the radio with it on or off. They take their model number from the radio and
  remember it.

## As a transmitter, and between the two boards

Either or both boards can choose to be an ExpressLRS transmitter in its own right. From power-up it sends stick packets and SYNC
packets and hops over all 80 channels, and the other board finds and follows it as it does the TX16S.

| | ESP32-S3 to Pico 2 W | Pico 2 W to ESP32-S3 |
|---|:---:|:---:|
| **LoRa messages** (SF7, 812.5 kHz) | ✅ | ✅ |
| **ExpressLRS at 150, 250 and 500 Hz**, hopping over 80 channels | ✅ | ✅ |

| As the transmitter | Pico 2 W | ESP32-S3 |
|---|:---:|:---:|
| Sends sticks and SYNC at **150, 250 and 500 Hz** | ✅ | ✅ |
| Followed by the other board, from power-up | ✅ | ✅ |
| Receives the other board's telemetry at **150, 250 and 500 Hz** | ✅ | ✅ |

The stick positions they send are a test pattern, as no sticks are connected, with the throttle down and disarmed. A ready-made
ExpressLRS receiver has not been tried with either of them yet.

## The Wi-Fi chips, and prior art

| Board | Chip whose radio we use |
|---|---|
| ESP32-S3-DevKitM-1 | Espressif **ESP32-S3FN8**, with the Wi-Fi radio built in |
| Raspberry Pi Pico 2 W | Infineon **CYW43439KUBG**, the Wi-Fi chip next to the RP2350 |

Reaching the raw radio signal of these chips is the work of others, and this project builds on it:

- **ESP32-S3: [esp-sdr](https://github.com/ESPARGOS/esp-sdr)** by ESPARGOS uses the chip as a software radio, and
  **[LORA32](https://github.com/lozaning/LORA32)** by lozaning built two-way LoRa-style messages on it. Our S3 firmware began as LORA32.
- **Pico 2 W: [cyw43-fun](https://github.com/MakerClassCZ/cyw43-fun)** by MakerClassCZ runs custom programs on the Wi-Fi chip and
  receives and sends raw radio samples. Our Pico firmware is built on it.
- **ExpressLRS on Wi-Fi chips: [waybeam-sdr](https://github.com/snokvist/waybeam-sdr)** by snokvist. The ExpressLRS bit layout at
  150 and 250 Hz, and the Pico's way of building LoRa from short stored tones, come from there; none of its code is in our firmware.
- **LoRa coding: [gr-lora_sdr](https://github.com/tapparelj/gr-lora_sdr)** by tapparelj, which our LoRa message coding follows.

Versions and licences: [ESP32-S3](esp32s3-lora24/THIRD_PARTY_NOTICES.md), [Pico 2 W](pico2w-lora24/README.md).

## Good to know

- ✅ means it worked over the air with the devices above, a short distance apart. Range has not been measured.
- The signal strength the boards report is approximate.
- This is a proof of concept, not flight-ready equipment. Do not fly with it.

## More

[ESP32-S3 firmware](esp32s3-lora24/) · [Pico 2 W firmware](pico2w-lora24/) · [Folders and building](docs/building.md) ·
[Research notes and test history](docs/research-notes.md)

## Licence

[GPL-3.0-or-later](LICENSE), as this is derived from other GPL work: see [prior art](#the-wi-fi-chips-and-prior-art). Parts by others keep
their own licences.

[#expresslrs](https://github.com/topics/expresslrs) [#elrs](https://github.com/topics/elrs) [#lora](https://github.com/topics/lora) [#wilo](https://github.com/topics/wilo)
[#sdr](https://github.com/topics/sdr) [#software-defined-radio](https://github.com/topics/software-defined-radio) [#esp32-s3](https://github.com/topics/esp32-s3) [#esp32s3](https://github.com/topics/esp32s3)
[#esp32s3-sdr](https://github.com/topics/esp32s3-sdr) [#esp-sdr](https://github.com/topics/esp-sdr) [#rp2350](https://github.com/topics/rp2350) [#raspberry-pi-pico-2](https://github.com/topics/raspberry-pi-pico-2)
[#pico2w](https://github.com/topics/pico2w) [#pico2w-sdr](https://github.com/topics/pico2w-sdr) [#cyw43439](https://github.com/topics/cyw43439) [#cyw43-sdr](https://github.com/topics/cyw43-sdr)
[#radiomaster](https://github.com/topics/radiomaster)

<sub>The three product pictures belong to their makers and show the models used here, not our own units:
[Espressif](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitm-1/user_guide.html),
[Raspberry Pi](https://github.com/raspberrypi/documentation/tree/master/documentation/asciidoc/microcontrollers/pico-series/images) (cropped from its pinout drawing),
[RadioMaster](https://radiomasterrc.com/products/tx16s-mk3-radio-controller). They are not under this project's licence.</sub>

## Commercial assistance

Would you like commercial help with this, or with something like it? Get in contact with David Buzz:
[davidbuzz@gmail.com](mailto:davidbuzz@gmail.com) or [@davidbuzz](https://github.com/davidbuzz) on GitHub.
