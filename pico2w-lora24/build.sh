#!/bin/bash
# Builds lora_rx, lora_tx, lora_trx, lora_hop and lora_hop_tx for the Pico 2 W into firmware/.
# TOOLS is the folder with pico-sdk 2.3.1 (with its submodules) and cyw43-fun at commit 50e9d8e.
# BUILD must be outside this folder's repository if you want to keep it clean.
set -eo pipefail
here=$(cd "$(dirname "$0")" && pwd)
TOOLS=${TOOLS:-$HOME/pico2w-lora}; BUILD=${BUILD:-$TOOLS/build-lora24}
export PICO_SDK_PATH=$TOOLS/pico-sdk CYW43_FUN_PATH=$TOOLS/cyw43-fun PICO_TOOLCHAIN_PATH=/usr/bin PATH=/usr/bin:/bin
cmake -S "$here" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C "$BUILD" lora_rx lora_tx lora_trx lora_hop lora_hop_tx
mkdir -p "$here/firmware"
cp "$BUILD"/lora_{rx,tx,trx,hop,hop_tx}.uf2 "$here/firmware/"
cd "$here/firmware" && sha256sum *.uf2 | tee SHA256SUMS
