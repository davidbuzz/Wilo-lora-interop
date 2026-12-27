#!/bin/bash
# Build ArduPilot for the Stamp Fly.  build.sh [board]   (log: ardupilot/build/build.log)
set -eo pipefail
BOARD=${1:-esp32s3m5stampfly-elrs}
cd "$(dirname "$0")/../ardupilot"
export IDF_TOOLS_PATH=${IDF_TOOLS_PATH:-$HOME/esp/espressif-tools-5.3} IDF_PATH=$PWD/modules/esp_idf
# the tools remember the chosen chips by folder, so choose the S3 for this one (downloads only what is missing)
idf_env() { . modules/esp_idf/export.sh >/dev/null 2>&1; }
idf_env || { modules/esp_idf/install.sh esp32s3; idf_env; } || { echo "ESP-IDF tools are not usable"; exit 1; }
python -m pip install -q empy==3.3.4 pexpect future lxml intelhex 2>&1 | tail -2
export ELRS_RECEIVER_DIR=$PWD/../stampfly/elrs_receiver
mkdir -p build; LOG=$PWD/build/build.log
./waf configure --board="$BOARD" > "$LOG" 2>&1 || { tail -20 "$LOG"; exit 1; }
./waf copter >> "$LOG" 2>&1 || { grep -E "error:|undefined reference|overflow" "$LOG" | sort -u | head -30; tail -5 "$LOG"; exit 1; }
E=$(find "build/$BOARD" -maxdepth 4 -name ardupilot.elf | head -1)
xtensa-esp32s3-elf-size -A "$E" | grep -E "^\.(dram|iram0.text |iram0.vec|flash.text|flash.rodata )"
