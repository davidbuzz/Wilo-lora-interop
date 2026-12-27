#!/bin/bash
# Save our ArduPilot commits as patch files, so that this repository alone holds every edit.
set -e
cd "$(dirname "$0")/ardupilot-patches"; rm -f ./*.patch
git -C ../../ardupilot format-patch -q --zero-commit -o "$PWD" "$(cat BASE)"..HEAD
ls
