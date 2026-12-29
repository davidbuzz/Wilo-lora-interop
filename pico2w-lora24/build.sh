#!/bin/bash
# Builds lora_rx, lora_tx, lora_trx, lora_hop and lora_hop_tx for the Pico 2 W into firmware/.
# pico-sdk 2.3.1 and cyw43-fun 50e9d8e are submodules in ../external; get them once with
#   git submodule update --init external/pico-sdk external/cyw43-fun
#   git -C external/pico-sdk submodule update --init --depth 1
# The build goes to ../out, which git ignores. It also builds picotool there, for flash.sh.
set -eo pipefail
here=$(cd "$(dirname "$0")" && pwd)
TOOLS=${TOOLS:-$(cd "$here/../external" && pwd)}; BUILD=${BUILD:-$here/../out/build-pico2w}
export PICO_SDK_PATH=$TOOLS/pico-sdk CYW43_FUN_PATH=$TOOLS/cyw43-fun PICO_TOOLCHAIN_PATH=/usr/bin PATH=/usr/bin:/bin
cmake -S "$here" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C "$BUILD" lora_rx lora_tx lora_trx lora_hop lora_hop_tx
mkdir -p "$here/firmware"
cp "$BUILD"/lora_{rx,tx,trx,hop,hop_tx}.uf2 "$here/firmware/"
cd "$here/firmware" && sha256sum *.uf2 | tee SHA256SUMS
