# Wilo-lora-interop

**ExpressLRS on ordinary Wi-Fi chips, talking to a real RadioMaster TX16S MK3.**

An ESP32-S3 and a Raspberry Pi Pico 2 W send and receive 2.4 GHz LoRa with nothing but their built-in Wi-Fi radios.
Neither has a LoRa chip: the LoRa signal is made and decoded in software. The TX16S runs its normal, unmodified
ExpressLRS firmware and treats either board as a connected receiver.

| ESP32-S3-DevKitM-1 | Raspberry Pi Pico 2 W (RP2350) | RadioMaster TX16S MK3 |
|:---:|:---:|:---:|
| <img src="docs/images/esp32-s3-devkitm-1.png" alt="ESP32-S3-DevKitM-1 development board" height="240"> | <img src="docs/images/pico-2-w.png" alt="Raspberry Pi Pico 2 W board" height="240"> | <img src="docs/images/tx16s-mk3.jpg" alt="RadioMaster TX16S MK3 radio transmitter" height="240"> |
| Our firmware, **no LoRa chip** | Our firmware, **no LoRa chip** | Stock ExpressLRS 3.6.3, real LoRa chip |

## With the TX16S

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

## Between the two boards

| | ESP32-S3 to Pico 2 W | Pico 2 W to ESP32-S3 |
|---|:---:|:---:|
| **LoRa messages** (SF7, 812.5 kHz) | ✅ | ✅ |
| **ExpressLRS at 150 Hz**, hopping over 80 channels | ✅ | ✅ |

Either board can also be the transmitter, with the other one as its receiver.

## Good to know

- ✅ means it worked over the air with the devices above, a short distance apart. Range has not been measured.
- The signal strength the boards report is approximate.
- This is a proof of concept, not flight-ready equipment. Do not fly with it.

## More

[ESP32-S3 firmware](esp32s3-lora24/) · [Pico 2 W firmware](pico2w-lora24/) · [Folders and building](docs/building.md) ·
[Research notes and test history](docs/research-notes.md)

<sub>The pictures belong to their makers and show the models used here, not our own units:
[Espressif](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitm-1/user_guide.html),
[Raspberry Pi](https://github.com/raspberrypi/documentation/tree/master/documentation/asciidoc/microcontrollers/pico-series/images) (cropped from its pinout drawing),
[RadioMaster](https://radiomasterrc.com/products/tx16s-mk3-radio-controller). They are not under this project's licence.</sub>
