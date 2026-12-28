#!/bin/bash
# usage: build.sh [target]   builds cyw43-fun examples for the Pico 2 W
set -o pipefail; cd "$(dirname "$0")"
export PICO_SDK_PATH=$PWD/pico-sdk PICO_TOOLCHAIN_PATH=/usr/bin PATH=/usr/bin:/bin
rm -rf build-examples
cmake -S cyw43-fun/examples -B build-examples -G Ninja -DPICO_BOARD=pico2_w > build.log 2>&1 && ninja -C build-examples ${1:-sdr} >> build.log 2>&1; rc=$?
echo "rc=$rc"; grep -iE -A14 'FAILED|error:|CMake Error' build.log | cut -c1-700 | head -50; ls -la build-examples/*/*.uf2; exit $rc
