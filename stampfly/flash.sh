#!/bin/bash
# Flash the last build to the Stamp Fly, then print its console.  flash.sh [seconds] [erase]
set -eo pipefail
cd "$(dirname "$0")/../ardupilot"
BOARD=${BOARD:-esp32s3m5stampfly-elrs}; SECONDS_SHOWN=${1:-35}
P=${PORT:-/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_48:CA:43:38:99:B8-if00}
V=${VENV:-$HOME/venv-ardupilot}/bin
T="$V/esptool --chip esp32s3 -p $P"
D=build/$BOARD/esp-idf_build
[ "$2" = erase ] && $T --before usb-reset --after no-reset erase-flash | tail -2
$T --before usb-reset --after watchdog-reset write-flash --flash-mode dio --flash-size 8MB --flash-freq 80m \
  0x0 $D/bootloader/bootloader.bin 0x10000 $D/partition_table/partition-table.bin 0x20000 $D/ardupilot.bin 2>&1 | tr '\r' '\n' | grep -E "Hash|rror|verif"
"$V/python" - "$P" "$SECONDS_SHOWN" <<'Y'
import serial, sys, time
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 115200; s.timeout = .2; s.dtr = False; s.rts = False
end = time.time() + float(sys.argv[2])
while time.time() < end:
    try:
        if not s.is_open: s.open()
        line = s.readline().decode(errors="replace").rstrip()
        if line: print(line[:200], flush=True)
    except (OSError, serial.SerialException):
        s.close(); time.sleep(.2)
Y
