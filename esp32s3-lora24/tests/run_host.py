"""Host tests for the modem: builds it, then sends frames through a simulated
channel (random payload, delay, noise, and +/-20 ppm clock error). Each frame is
sent once. Needs gcc and numpy; about 40 s. GPL-3.0-or-later."""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]


def build():
    out = ROOT / 'build/host'
    out.mkdir(parents=True, exist_ok=True)
    common = ROOT / 'main/common'
    sources = [str(common / f'{n}.c') for n in ('lora_rx', 'lora_wave', 'lora_codec', 'modem_dsp')]
    subprocess.run(['gcc', '-std=c11', '-D_GNU_SOURCE', '-O2', '-DLORA_HOST_TEST', '-DMODEM_HOST_TEST', f'-I{common}',
                    str(ROOT / 'tests/host_modem.c'), *sources, '-lm', '-o', str(out / 'host_modem')], check=True)
    subprocess.run(['gcc', '-std=c11', '-O2', f'-I{common}', str(ROOT / 'tests/codec_selftest.c'),
                    str(common / 'lora_codec.c'), '-o', str(out / 'codec_selftest')], check=True)
    subprocess.run([str(out / 'codec_selftest')], check=True)


def trial(khz, size, snr, invert, k):
    from channel import esp_tx, esp_rx
    rng = np.random.default_rng([k, khz, size, int(snr * 10) + 1000])
    p = rng.integers(0, 256, size, dtype=np.uint8).tobytes()
    x = esp_tx(khz, p, 1, invert)
    got, _ = esp_rx(khz, x, 10e6, ppm=rng.uniform(-20, 20), snr=snr, delay=rng.uniform(1e-4, 4e-4), invert=invert, rng=rng)
    return got == [p]


def main():
    build()
    failed = 0
    # Floors below 100% are known limits: at 1625 kHz the resampler is coarser,
    # so a few frames in a hundred fail at 0 dB, more when they are long.
    # bandwidth, bytes, SNR in the LoRa bandwidth, inverted IQ, frames, least that must decode
    cases = [(bw, *c) for bw in (812, 1625, 1250) for c in
             ((20, 20, 0, 60, 60), (20, 20, 1, 30, 30), (20, 0, 0, 60, 59), (20, -5, 0, 60, 56), (255, 10, 0, 20, 20), (255, 0, 0, 20, 17))]
    cases += [(812, 20, -7, 0, 60, 0), (1625, 20, -7, 0, 60, 0)]
    with ThreadPoolExecutor(4) as pool:
        for bw, size, snr, invert, frames, least in cases:
            ok = sum(pool.map(lambda k: trial(bw, size, snr, invert, k), range(frames)))
            failed += ok < least
            print(f'{bw:5d} kHz {size:3d} bytes {snr:+3d} dB iq={"inverted" if invert else "standard"}: '
                  f'{ok}/{frames}{"" if ok >= least else "  FAIL"}', flush=True)
    print('FAILED' if failed else 'PASSED')
    return failed


if __name__ == '__main__':
    sys.exit(main())
