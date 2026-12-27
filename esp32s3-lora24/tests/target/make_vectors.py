"""Writes the reference vectors for the QEMU test. GPL-3.0-or-later."""
import sys, zlib, subprocess
from pathlib import Path
here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent))
import numpy as np
import channel
payload = b'Hello from ESP32-S3!'
lines = [f'static const uint8_t payload[]={{{",".join(map(str, payload))}}};']
real = subprocess.run
for khz in (812, 1625):
    raw = real([channel.HOST, 'tx', str(khz), '1', '0', payload.hex()], capture_output=True).stdout
    iq = np.frombuffer(raw, '<i2').astype(np.int32) & 1023
    lines.append(f'#define TX{khz} 0x{zlib.crc32((iq[0::2] | iq[1::2] << 10).astype("<u4").tobytes()):08x}u')
    kept = {}
    def spy(cmd, **k):
        if 'input' in k: kept['words'] = k['input']
        return real(cmd, **k)
    x = channel.esp_tx(khz, payload)
    subprocess.run = spy
    got, _ = channel.esp_rx(khz, x, 10e6, ppm=12, snr=0, delay=1.7e-4)
    subprocess.run = real
    assert got == [payload]
    w = kept['words']; (here / f'main/rx{khz}.bin').write_bytes(w[:len(w) // 32 * 32])
(here / 'main/vectors.h').write_text('\n'.join(lines) + '\n')
