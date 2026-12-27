#!/bin/bash
# Flash the last build to the Stamp Fly, then print its console.  flash.sh [seconds] [erase|restart]
# restart: only restart it, without flashing
set -eo pipefail
cd "$(dirname "$0")/../ardupilot"
BOARD=${BOARD:-esp32s3m5stampfly-elrs}; SECONDS_SHOWN=${1:-35}
P=${PORT:-/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_48:CA:43:38:99:B8-if00}
V=${VENV:-$HOME/venv-ardupilot}/bin
T="$V/esptool --chip esp32s3 -p $P"
D=build/$BOARD/esp-idf_build
if [ "$2" = erase ]; then $T --before usb-reset --after no-reset erase-flash | tail -2; fi
if [ "$2" = restart ]; then $T --before usb-reset --after watchdog-reset read-mac | tail -1; else
$T --before usb-reset --after watchdog-reset write-flash --flash-mode dio --flash-size 8MB --flash-freq 80m \
  0x0 $D/bootloader/bootloader.bin 0x10000 $D/partition_table/partition-table.bin 0x20000 $D/ardupilot.bin 2>&1 | tr '\r' '\n' | grep -E "Hash|rror|verif"
fi
"$V/python" ../stampfly/console.py "$P" "$SECONDS_SHOWN"
