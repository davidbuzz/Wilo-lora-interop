# ArduPilot on the M5Stack Stamp Fly

The scripts here work on `../ardupilot`, a separate clone of ArduPilot that git ignores. Our changes to it are the patch files
in `ardupilot-patches/`; they and the public ArduPilot commit in `ardupilot-patches/BASE` are enough to make it. From this folder:

    git clone https://github.com/ArduPilot/ardupilot ../ardupilot
    cd ../ardupilot
    git checkout -b stampfly-elrs $(cat ../stampfly/ardupilot-patches/BASE)
    git am ../stampfly/ardupilot-patches/*.patch
    git submodule update --init --recursive

After a commit there, run `patches.sh` and commit the patch files here: nothing else keeps it.

| Script | Use |
|---|---|
| `build.sh` | build board `esp32s3m5stampfly-elrs` (needs the ESP-IDF 5.3 tools in `~/esp/espressif-tools-5.3`) |
| `flash.sh [seconds] [erase]` | flash it by USB and print the console |
| `patches.sh` | write the patch files again after a commit in `../ardupilot` |

To go back to the M5Stack firmware, write `backups/m5-48ca433899b8-original-8mb.bin` at address 0x0.
