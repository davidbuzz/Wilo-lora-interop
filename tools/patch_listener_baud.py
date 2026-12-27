#!/usr/bin/env python3
"""Make ESP-SDR's classic ESP32 image start at 921600 baud instead of 2000000.

Old CP2102 USB chips cannot reach 2 Mbaud. The source equivalent is building
with CONFIG_ESP_SDR_UART_BAUD=921600. Works only on the image named below.
"""
import hashlib
import struct
import sys
from pathlib import Path

D = Path(__file__).resolve().parents[1] / "firmware-esp-sdr-classic"
SOURCE = "db5fceb254f2a7216f218ed99ed52c2a16fa67b0e4885426cfe10b982547f12c"
PLACES = (0x1611C, 0x20D08)  # initial value of uart_baud; constant in burst_serial_init

b = bytearray((D / "2-esp_sdr.bin").read_bytes())
if hashlib.sha256(b).hexdigest() != SOURCE:
    sys.exit("unexpected source image")
for at in PLACES:
    assert struct.unpack_from("<I", b, at)[0] == 2000000
    struct.pack_into("<I", b, at, 921600)
at, check = 24, 0xEF
for _ in range(b[1]):
    size = struct.unpack_from("<I", b, at + 4)[0]
    for value in b[at + 8: at + 8 + size]:
        check ^= value
    at += 8 + size
b[at | 15] = check
b[-32:] = hashlib.sha256(b[:-32]).digest()
(D / "2-esp_sdr-921600.bin").write_bytes(b)
print("written", D / "2-esp_sdr-921600.bin")
