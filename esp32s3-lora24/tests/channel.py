"""Channel model for the host tests: clock error, delay, noise, ADC. GPL-3.0-or-later."""
import subprocess
from pathlib import Path
import numpy as np

HOST = str(Path(__file__).resolve().parents[1] / 'build/host/host_modem')
BW = {812: 812500.0, 1625: 1625000.0, 1250: 1250000.0}
CARRIER = 2439.5e6


def esp_tx(khz, payload, cr=1, invert=0):
    """Frame from the firmware transmitter as complex baseband at 10 MS/s."""
    raw = subprocess.run([HOST, 'tx', str(khz), str(cr), str(invert), payload.hex()],
                         capture_output=True, check=True).stdout
    iq = np.frombuffer(raw, '<i2').astype(np.float32)
    x = (iq[0::2] + 1j * iq[1::2]) / 180
    x = x * np.exp(-2j * np.pi * np.arange(len(x)) * (2.5e6 / 40e6))
    n = len(x) // 4 * 4
    s = np.fft.fft(x[:n])
    m = n // 4
    out = np.empty(m, complex)
    out[:m // 2], out[m // 2:] = s[:m // 2], s[-(m - m // 2):]
    return np.fft.ifft(out) / 4


def resample(x, fs_in, fs_out, delay=0.0, length=None):
    """Cubic interpolation. x must be well oversampled. delay is in seconds."""
    x = np.concatenate([np.zeros(4), x, np.zeros(4)])
    total = length or int((len(x) / fs_in + delay) * fs_out)
    t = (np.arange(total) / fs_out - delay) * fs_in + 4
    k = np.floor(t).astype(int)
    f = t - k
    ok = (k >= 1) & (k < len(x) - 2)
    k, f = k[ok], f[ok]
    a, b, c, d = x[k - 1], x[k], x[k + 1], x[k + 2]
    y = np.zeros(total, complex)
    y[ok] = b + .5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)))
    return y


def esp_rx(khz, x, fs, ppm=0.0, snr=30.0, delay=0.0, invert=0, rng=None, noise_rms=40.0, tail=4e-4):
    """Run unit-amplitude baseband x through a channel into the firmware receiver.
    ppm is the sender's clock error against this board: it moves the carrier
    and the symbol rate together, as a crystal does. SNR is in the LoRa bandwidth."""
    rng = rng or np.random.default_rng(0)
    y = resample(x, fs * (1 + ppm * 1e-6), 16e6, delay, int((len(x) / fs + delay + tail) * 16e6))
    n = np.arange(len(y))
    y = y * np.exp(2j * np.pi * n * ((2.5e6 + CARRIER * ppm * 1e-6) / 16e6))
    noise = (rng.standard_normal(len(y)) + 1j * rng.standard_normal(len(y))) / np.sqrt(2)
    # Total noise power at 16 MS/s for this SNR when |signal| = 1.
    sigma = np.sqrt(10 ** (-snr / 10) * 16e6 / BW[khz])
    y = y + sigma * noise
    y = np.conj(y * (noise_rms / max(sigma, .25)))
    i = np.clip(np.rint(y.real), -512, 511).astype(np.int32) & 1023
    q = np.clip(np.rint(y.imag), -512, 511).astype(np.int32) & 1023
    words = (i | q << 10).astype('<u4').tobytes()
    out = subprocess.run([HOST, 'rx', str(khz), str(invert)], input=words, capture_output=True, check=True).stdout.decode()
    packets = [bytes.fromhex(l.split('hex=')[1]) for l in out.splitlines() if l.startswith('PACKET')]
    return packets, out
