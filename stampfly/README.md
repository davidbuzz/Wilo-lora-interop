# ArduPilot on the M5Stack Stamp Fly

`../ardupilot` is ArduPilot with our edits, as a git submodule with its own history (branch `stampfly-elrs`).
Our commits there are not on any server. `ardupilot-patches/` holds the same edits as patch files, so this
repository alone is enough to rebuild that branch:

    git submodule update --init ardupilot        # fails to find our commit on a fresh clone; that is expected
    cd ardupilot
    git checkout -b stampfly-elrs $(cat ../stampfly/ardupilot-patches/BASE)
    git am ../stampfly/ardupilot-patches/*.patch
    git submodule update --init --recursive

| Script | Use |
|---|---|
| `build.sh` | build board `esp32s3m5stampfly-elrs` (needs the ESP-IDF 5.3 tools in `~/esp/espressif-tools-5.3`) |
| `flash.sh [seconds] [erase]` | flash it by USB and print the console |
| `patches.sh` | write the patch files again after a commit in `../ardupilot` |

To go back to the M5Stack firmware, write `backups/m5-48ca433899b8-original-8mb.bin` at address 0x0.
