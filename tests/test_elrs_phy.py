# SPDX-License-Identifier: GPL-3.0-or-later
"""Round trips on made-up packets. These show the code agrees with itself, not with a real radio."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import elrs_phy as e


def sync_packet(size=8, uid4=0x5A, uid5=0xC3, version=3):
    body = [2, 40, 17, 0x3F, 0x11, uid4, uid5]
    seed = (uid4 << 8 | uid5) ^ (3 if version == 3 else version << 8)
    if size == 13:
        body += [0] * 4
        c = e.crc(body, seed, 16, 0x3D65)
        return bytes([*body, c & 255, c >> 8])
    c = e.crc(body, seed & 0x3FFF, 14, 0x2E57)
    return bytes([2 | (c >> 8) << 2, *body[1:], c & 255])


def main():
    rng = np.random.default_rng(1)
    for size in (8, 13):
        for version in (3, 4):
            assert e.sync_seed(sync_packet(size, version=version))[1] == version
        broken = bytearray(sync_packet(size))
        broken[2] ^= 1
        assert e.sync_seed(broken) is None
    packet = sync_packet()
    for mode, (_, size, _, _) in e.MODES.items():
        good = 0
        for trial in range(20):
            data = packet if size == 8 else rng.bytes(size)
            s = e.modulate(data, mode)
            x = np.concatenate([np.zeros(rng.integers(200, 4000)), s, np.zeros(3000)]).astype(complex)
            x = e.resample(x, e.FS, 2e6)
            cfo = -100e3 + rng.uniform(-40e3, 40e3)
            x = x * np.exp(2j * np.pi * (cfo / 2e6 * np.arange(len(x)) + rng.random()))
            x += 0.5 * (rng.normal(size=len(x)) + 1j * rng.normal(size=len(x)))  # about +3 dB SNR
            if trial % 2:
                x = np.conj(x)
            got, _ = e.decode(x)
            good += any(p["data"] == data and p["mode"] == mode and p["inverted"] == bool(trial % 2) for p in got)
        print(mode, good, "of 20")
        assert good >= 19, mode
    noise = [e.decode(rng.normal(size=32768) + 1j * rng.normal(size=32768)) for _ in range(40)]
    print("packets from noise", sum(len(p) for p, _ in noise), "preambles", sum(len(s) for _, s in noise))
    assert not any(p for p, _ in noise)


if __name__ == "__main__":
    main()
