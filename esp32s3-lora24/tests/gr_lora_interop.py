"""Cross-check against gr-lora_sdr, an independent LoRa implementation that its
authors tested against Semtech chips. Run with a Python that has
gnuradio-lora_sdr (conda: -c tapparelj -c conda-forge gnuradio-lora_sdr).
GPL-3.0-or-later."""
import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from channel import esp_tx, esp_rx, resample, BW, CARRIER
from gnuradio import gr, blocks
import gnuradio.lora_sdr as lora

OS = 4


def quiet(tb):
    tb.run()


def gr_tx(khz, payload, cr):
    """gr-lora_sdr transmitter at OS samples per chip. Preamble 12, sync 0x12."""
    fs, tb = int(BW[khz] * OS), gr.top_block()
    f = tempfile.NamedTemporaryFile(delete=False)
    f.write(payload.hex().encode() + b',')
    f.close()
    chain = [blocks.file_source(1, f.name, False), lora.whitening(True, False, ',', 'packet_len'),
             lora.header(False, True, cr), lora.add_crc(True), lora.hamming_enc(cr, 7),
             lora.interleaver(cr, 7, 0, int(BW[khz])), lora.gray_demap(7),
             lora.modulate(7, fs, int(BW[khz]), [0x12], int(20 * 128 * OS), 12)]
    sink = blocks.vector_sink_c()
    tb.connect(*chain, sink)
    quiet(tb)
    os.unlink(f.name)
    return np.array(sink.data()), fs


def gr_rx(khz, x):
    """gr-lora_sdr receiver. x is baseband at OS samples per chip."""
    tb = gr.top_block()
    sync = lora.frame_sync(int(CARRIER), int(BW[khz]), 7, False, [0x12], OS, 12)
    head = lora.header_decoder(False, 1, 255, True, 0, False)
    crc = lora.crc_verif(0, True)
    good, sink = blocks.vector_sink_b(), blocks.vector_sink_b()
    tb.connect(blocks.vector_source_c(x.tolist()), sync, lora.fft_demod(False, False), lora.gray_mapping(False),
               lora.deinterleaver(False), lora.hamming_dec(False), head, lora.dewhitening(), (crc, 0), sink)
    tb.connect((crc, 1), good)
    tb.msg_connect((head, 'frame_info'), (sync, 'frame_info'))
    quiet(tb)
    return bytes(sink.data()), list(good.data())


def noisy(rng, x, khz, fs, snr):
    s = np.sqrt(10 ** (-snr / 10) * fs / BW[khz] / 2)
    return x + s * (rng.standard_normal(len(x)) + 1j * rng.standard_normal(len(x)))


def main():
    failed = 0
    for khz in (812, 1625):
        for cr in (1, 4):
            for size in (2, 20, 100, 255):
                rng = np.random.default_rng(size + cr + khz)
                p = rng.integers(0, 256, size, dtype=np.uint8).tobytes()
                ppm, delay = rng.uniform(-20, 20), rng.uniform(1e-3, 3e-3)
                # Firmware transmitter to gr-lora_sdr receiver.
                fs = BW[khz] * OS
                x = resample(esp_tx(khz, p, cr), 10e6 * (1 + ppm * 1e-6), fs, delay, None)
                x = np.concatenate([x, np.zeros(int(fs * 5e-3))])
                x = x * np.exp(2j * np.pi * np.arange(len(x)) * CARRIER * ppm * 1e-6 / fs)
                got, good = gr_rx(khz, noisy(rng, x, khz, fs, 10))
                a = got == p and good == [1]
                # gr-lora_sdr transmitter to firmware receiver.
                y, fs2 = gr_tx(khz, p, cr)
                n = len(y)
                s = np.fft.fft(y)
                up = np.zeros(4 * n, complex)
                up[:n // 2], up[-(n - n // 2):] = s[:n // 2], s[n // 2:]
                packets, log = esp_rx(khz, np.fft.ifft(up) * 4, fs2 * 4, ppm=ppm, snr=10, delay=3e-4, rng=rng)
                b = packets == [p]
                failed += (not a) + (not b)
                print(f'{khz} kHz CR4/{4 + cr} {size:3d} bytes {ppm:+5.1f} ppm: '
                      f'ESP32->gr {"PASS" if a else "FAIL"}  gr->ESP32 {"PASS" if b else "FAIL"}', flush=True)
                if not a: print('   gr got', len(got), good, got[:20].hex(), p[:20].hex())
                if not b: print('   esp got', log.strip()[-200:])
    print('FAILED', failed)
    return failed != 0


if __name__ == '__main__':
    sys.exit(main())
