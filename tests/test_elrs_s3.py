# SPDX-License-Identifier: GPL-3.0-or-later
"""The S3's receiver code, built for this PC, against made-up ExpressLRS packets."""
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "esp32s3-lora24/tests")]
import channel
import elrs_phy as e
import run_host


def receive(x, size, invert, ppm, snr, rng, hz=-100e3, how="elrs"):
    """x at 1.625 MS/s, sent hz away from the S3's channel; returns the program's ELRS lines."""
    x = e.resample(np.concatenate([np.zeros(500), x, np.zeros(500)]), e.FS, 10e6)
    x = x * np.exp(2j * np.pi * hz * np.arange(len(x)) / 10e6)
    y = channel.resample(x, 10e6 * (1 + ppm * 1e-6), 16e6, rng.uniform(1e-4, 4e-4))
    y = y * np.exp(2j * np.pi * np.arange(len(y)) * (2.5e6 + 2.44e9 * ppm * 1e-6) / 16e6)
    sigma = np.sqrt(10 ** (-snr / 10) * 16e6 / e.BW)
    y = np.conj((y + sigma * (rng.normal(size=len(y)) + 1j * rng.normal(size=len(y))) / np.sqrt(2)) * 40 / max(sigma, .25))
    i, q = (np.clip(np.rint(v), -512, 511).astype(np.int32) & 1023 for v in (y.real, y.imag))
    out = subprocess.run([channel.HOST, how, "812", str(invert), str(size)], input=(i | q << 10).astype("<u4").tobytes(),
                         capture_output=True, check=True).stdout.decode()
    return [line for line in out.splitlines() if line.startswith("ELRS")]


def main():
    run_host.build()
    rng = np.random.default_rng(5)
    failed = False
    cases = [(how, mode, size) for how in ("elrs", "elrsraw") for mode, size in (("150Hz", 8), ("100HzFull", 13))]
    for how, mode, size in cases:
        for invert in (0, 1):
            for snr, least in ((20, 30), (0, 28), (-4, 0), (-6, 0)):
                good = wrong = 0
                for _ in range(30):
                    data = rng.bytes(size)
                    x = e.modulate(data, mode)
                    lines = receive(np.conj(x) if invert else x, size, invert, rng.uniform(-20, 20), snr, rng, how=how)
                    good += any(line.endswith(data.hex()) for line in lines)
                    wrong += sum("wrong=0 " in line and not line.endswith(data.hex()) for line in lines)
                failed |= good < least or wrong > 0
                print(f"{how:8} {mode:9} {'inverted' if invert else 'normal':8} {snr:+3d} dB: {good} of 30, false {wrong}", flush=True)
    print("FAILED" if failed else "PASSED")
    return failed


if __name__ == "__main__":
    sys.exit(main())
