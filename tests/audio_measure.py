"""Measures the audio marks for enki_mp3 output.

Inputs: the exact input as raw float32 interleaved (written by audio_encode), and the
decoded PCM from the two referees: Windows Media Foundation (raw int16 interleaved, from
decode_mf) and minimp3 (raw float32 interleaved, from mp3_decode_minimp3).

Usage: audio_measure.py <kind> <input.f32> <channels> <mf.pcm16> <minimp3.f32> [--sr 44100]
Prints one line per measurement. Nothing here is used by the encoder.
"""
import sys
import numpy as np


def load_input(path, ch):
    x = np.fromfile(path, dtype=np.float32).astype(np.float64)
    return x.reshape(-1, ch)


def load_mf(path, ch):
    y = np.fromfile(path, dtype=np.int16).astype(np.float64) / 32768.0
    return y.reshape(-1, ch)


def load_mm(path, ch):
    y = np.fromfile(path, dtype=np.float32).astype(np.float64)
    return y.reshape(-1, ch)


def best_delay(x, y, max_delay=4000):
    """Integer delay d so that y[n + d] best matches x[n], by FFT cross-correlation on channel 0."""
    n = min(len(x), len(y) - max_delay)
    a = x[:n, 0]
    b = y[:n + max_delay, 0]
    nfft = 1 << int(np.ceil(np.log2(len(a) + len(b))))
    corr = np.fft.irfft(np.fft.rfft(b, nfft) * np.conj(np.fft.rfft(a, nfft)), nfft)[: max_delay + 1]
    return int(np.argmax(corr))


def snr_db(x, y, d, guard=20000):
    n = min(len(x), len(y) - d)
    xs = x[guard:n - guard]
    ys = y[guard + d: n - guard + d]
    err = xs - ys
    return 10 * np.log10(np.sum(xs ** 2) / np.sum(err ** 2))


def snr_gainfit_db(x, y, d, guard=20000):
    n = min(len(x), len(y) - d)
    xs = x[guard:n - guard]
    ys = y[guard + d: n - guard + d]
    g = np.sum(xs * ys) / np.sum(ys * ys)
    err = xs - g * ys
    return 10 * np.log10(np.sum(xs ** 2) / np.sum(err ** 2)), g


def sweep_response(x, y, d, sr, guard=20000, nfft=4096):
    """Per-frequency gain in dB of the decoder output against the input (STFT ratio on channel 0)."""
    n = min(len(x), len(y) - d) - 2 * guard
    xs = x[guard:guard + n, 0]
    ys = y[guard + d: guard + d + n, 0]
    win = np.hanning(nfft)
    hop = nfft // 2
    freqs = np.fft.rfftfreq(nfft, 1 / sr)
    gains = []
    for start in range(0, n - nfft, hop):
        X = np.abs(np.fft.rfft(xs[start:start + nfft] * win))
        Y = np.abs(np.fft.rfft(ys[start:start + nfft] * win))
        mask = X > X.max() * 1e-2
        gains.append((freqs, np.where(mask, 20 * np.log10((Y + 1e-12) / (X + 1e-12)), np.nan)))
    return freqs, np.nanmean(np.vstack([g[1] for g in gains]), axis=0)


def main():
    kind, in_path, ch, mf_path, mm_path = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5]
    sr = 44100
    if "--sr" in sys.argv:
        sr = int(sys.argv[sys.argv.index("--sr") + 1])
    x = load_input(in_path, ch)
    mf = load_mf(mf_path, ch)
    mm = load_mm(mm_path, ch)
    print(f"input samples/ch {len(x)}, MF samples/ch {len(mf)}, minimp3 samples/ch {len(mm)}")

    d_mf = best_delay(x, mf)
    d_mm = best_delay(x, mm)
    print(f"delay (MF) {d_mf} samples, delay (minimp3) {d_mm} samples")
    for name, y, d in (("MF", mf, d_mf), ("minimp3", mm, d_mm)):
        s = snr_db(x, y, d)
        sg, g = snr_gainfit_db(x, y, d)
        print(f"SNR {name} ({kind}, ch0, aligned): {s:.2f} dB no gain fit | gain-fit SNR {sg:.2f} dB, gain {g:.6f}")
        print(f"peak |out| {name}: {np.max(np.abs(y)):.6f} ({20*np.log10(np.max(np.abs(y))):.3f} dBFS)")
    # MF vs minimp3 agreement on the same stream, aligned by the minimp3 delay.
    dd = d_mf - d_mm
    n = min(len(mf) - d_mf, len(mm) - d_mm) - 20000
    diff = mf[20000 + d_mf: 20000 + d_mf + n] - mm[20000 + d_mm: 20000 + d_mm + n]
    print(f"MF minus minimp3, max abs {np.max(np.abs(diff)):.3e} (= {np.max(np.abs(diff))*32768:.2f} LSB), rms {np.sqrt(np.mean(diff**2)):.3e}")
    if kind == "sweep":
        f, g = sweep_response(x, mm, d_mm, sr)
        band = (f >= 20) & (f <= 15000)
        vals = g[band]
        print(f"sweep response (minimp3, 20 Hz - 15 kHz): mean {np.nanmean(vals):.3f} dB, max-min {np.nanmax(vals)-np.nanmin(vals):.3f} dB, max |dev| {np.nanmax(np.abs(vals-np.nanmean(vals))):.3f} dB")


if __name__ == "__main__":
    main()
