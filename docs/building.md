# Folders and building

## What is where

| Folder | |
|---|---|
| `esp32s3-lora24/` | ESP32-S3 firmware, its tests and ready-made images |
| `pico2w-lora24/` | Pico 2 W firmware, its tests and ready-made images |
| `docs/` | One page per test, with its logs |
| `tests/`, `tools/` | Tests and tools that are not for one board, and the ExpressLRS reference decoder |
| `captures/` | Radio recordings. `tools/readme_pictures.py` draws the README's pictures from them; `record_waterfalls.py` and `record_hops.py` made them |
| `stampfly/` | The Stamp Fly receiver, and our changes to ArduPilot as patch files |
| `classic-listener/`, `firmware-esp-sdr-classic/` | Classic ESP32 as an independent listener |
| `external/` (submodules) | Pico SDK 2.3.1 and cyw43-fun `50e9d8e` |
| `out/` | Everything that is built. Not in git |

## Building

```sh
git submodule update --init external/pico-sdk external/cyw43-fun
git -C external/pico-sdk submodule update --init --depth 1
pico2w-lora24/build.sh                       # Pico 2 W
WHAT=FOLLOW esp32s3-lora24/build-listen.sh   # ESP32-S3, the ExpressLRS receiver
```

Needed from outside this repository:

- **Pico 2 W:** CMake, Ninja and the ARM compiler `arm-none-eabi-gcc` (system packages).
- **ESP32-S3:** ESP-IDF at commit `25fe69f946311abdaf9ad56591f25fedbc20ac98` exactly, expected in `~/esp/esp-idf-25fe69f`
  with its tools in `~/esp/espressif-tools`. `IDF_PATH` and `IDF_TOOLS_PATH` change that.
