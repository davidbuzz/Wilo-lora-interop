#!/bin/bash
# usage: flash.sh lora_rx|lora_tx|lora_trx|lora_hop|lora_hop_tx
# A Pico that runs one of these (or cyw43-fun's sdr) goes to BOOTSEL by itself: its port is opened at
# 1200 baud. With anything else on it, hold BOOTSEL while plugging it in, then run this.
out=$(cd "$(dirname "$0")/.." && pwd)/out
PT=${PICOTOOL:-$out/picotool/picotool}
[ -x "$PT" ] || PT=$out/build-pico2w/_deps/picotool/picotool    # made by build.sh
file=$(dirname "$0")/firmware/${1:?which}.uf2
port=$(ls /dev/serial/by-id/usb-Raspberry_Pi_Pico_*-if00 2>/dev/null | head -1)
if [ -n "$port" ]; then stty -F "$port" 1200; sleep 3; fi
"$PT" load -v -x "$file" | tr '\r' '\n' | grep -v '%'
exit "${PIPESTATUS[0]}"
