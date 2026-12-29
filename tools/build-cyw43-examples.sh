#!/bin/bash
# usage: build-cyw43-examples.sh [target]   builds cyw43-fun's own examples for the Pico 2 W in out/, default sdr
set -eo pipefail; cd "$(dirname "$0")/.."
export PICO_SDK_PATH=$PWD/external/pico-sdk PICO_TOOLCHAIN_PATH=/usr/bin PATH=/usr/bin:/bin
cmake -S external/cyw43-fun/examples -B out/build-examples -G Ninja -DPICO_BOARD=pico2_w
ninja -C out/build-examples "${1:-sdr}"
ls -la out/build-examples/*/*.uf2
