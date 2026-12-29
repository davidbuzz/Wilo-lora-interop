#!/bin/bash
# As build-listen.sh, for the S3 firmware that sends as a hopping ExpressLRS transmitter from power-on.
WHAT=HOP exec "$(dirname "$0")/build-listen.sh" "$@"
