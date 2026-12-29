#!/bin/bash
# Builds the S3 firmware that listens from power-on (CONFIG_ESP_SDR_BOOT_LISTEN) in ../out, which
# git ignores. With a port as argument it flashes the app only: settings and the ELRS binding stay.
set -eo pipefail
here=$(cd "$(dirname "$0")" && pwd); WHAT=${WHAT:-LISTEN}; BUILD=${BUILD:-$here/../out/build-s3-${WHAT,,}}
export IDF_TOOLS_PATH=${IDF_TOOLS_PATH:-$HOME/esp/espressif-tools} IDF_COMPONENT_MANAGER=0
. "${IDF_PATH:-$HOME/esp/esp-idf-25fe69f}/export.sh" > /dev/null
mkdir -p "$BUILD"; BUILD=$(cd "$BUILD" && pwd)
[ -f "$BUILD/sdkconfig" ] || { cp "$here/config/sdkconfig.info19" "$BUILD/sdkconfig"; echo CONFIG_ESP_SDR_BOOT_$WHAT=y >> "$BUILD/sdkconfig"; }
idf.py -C "$here" -B "$BUILD" -DIDF_TARGET=esp32s3 -DSDKCONFIG="$BUILD/sdkconfig" \
  -DSDKCONFIG_DEFAULTS="$here/sdkconfig.defaults;$here/sdkconfig.defaults.esp32s3" build
grep BOOT_$WHAT=y "$BUILD/sdkconfig"
if [ -n "$1" ]; then python -m esptool --chip esp32s3 -p "$1" -b 921600 write-flash 0x10000 "$BUILD/esp_sdr.bin"; fi
