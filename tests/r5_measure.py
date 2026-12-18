"""Round 5 measurement: SNR (0-15 kHz and 0-8 kHz), click pre-echo, MF check, per stream.

Usage: python r5_measure.py <dir> <out.csv>
Expects, for each stream <sig>_<rate>_<ch>_<kbps>_<enc>.mp3 (enc = ours | win), its minimp3 decode
<stem>.mm.f32 and MF decode <stem>.mf.pcm16, plus the exact input <sig>_<rate>_<ch>.f32.

Method (fixed before any number was computed; see MP3_LOG.md, ROUND 5 MARKS):
- delay per stream and per channel = argmax of the normalised cross-correlation of decoded vs input over lags 0..3000
  (minimp3 output; the MF output gets its own delay). Periodic signals (sine) are ambiguous modulo the period;
  the argmax is taken as is.
- region = [4096, N-4096] after alignment (start-up and tail excluded).
- SNR over a band: the reference and the error are both brickwall-lowpassed by the same FFT mask, then
  10 log10( sum ref^2 / sum (dec - ref)^2 ). No gain fit.
- pre-echo (click train only): mean over clicks of the error energy in the 5 ms before each click, in dB.
- Row value across channels: the WORST channel (min for SNR, max for pre-echo).
"""
import csv
import glob
import os
import re
import sys

import numpy as np

SIG_RE = re.compile(r"^(?P<sig>[a-z]+)_(?P<rate>\d+)_(?P<ch>\d)_(?P<kbps>\d+)_(?P<enc>ours|win)\.mp3$")
MAX_LAG = 3000
EDGE = 4096


def load_f32(path, ch):
    a = np.fromfile(path, dtype=np.float32).astype(np.float64)
    return a.reshape(-1, ch)


def load_pcm16(path, ch):
    a = np.fromfile(path, dtype=np.int16).astype(np.float64) / 32768.0
    n = (a.size // ch) * ch
    return a[:n].reshape(-1, ch)


def delay_of(ref0, dec0):
    """Argmax over lags L in [0, MAX_LAG] of the normalised correlation of dec0[L + i] with ref0[i]."""
    from scipy.signal import fftconvolve

    n = len(ref0)
    # full convolution of dec0 with reversed ref0: c[k] = sum_i ref0[i] * dec0[i + k - (n - 1)]
    c = fftconvolve(dec0, ref0[::-1], mode="full")
    lags = np.arange(0, MAX_LAG + 1)
    vals = c[(n - 1) + lags]
    padded = np.concatenate([dec0, np.zeros(MAX_LAG + n)])
    cs = np.concatenate([[0.0], np.cumsum(padded ** 2)])
    energy_dec = cs[lags + n] - cs[lags]
    norm = vals / np.sqrt(np.sum(ref0 ** 2) * np.maximum(energy_dec, 1e-30))
    return int(lags[int(np.argmax(norm))])


def lowpass(x, rate, fc):
    """Brickwall FFT lowpass of a 1-D signal at fc (Hz)."""
    n = len(x)
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, d=1.0 / rate)
    X[f > fc] = 0.0
    return np.fft.irfft(X, n)


def snr_band(ref, dec, rate, fc):
    r = lowpass(ref, rate, fc)
    d = lowpass(dec, rate, fc)
    err = d - r
    return 10.0 * np.log10(np.sum(r * r) / max(np.sum(err * err), 1e-30))


def aligned(ref_ch, dec_ch, lag):
    n = len(ref_ch)
    d = np.zeros(n)
    seg = dec_ch[lag:lag + n]
    d[:len(seg)] = seg
    return d


def click_positions(ref_ch, rate):
    # Click train: impulses every 0.25 s, so the reference is nonzero only at the clicks.
    idx = np.nonzero(np.abs(ref_ch) > 0)[0]
    return idx


def preecho_db(ref_ch, dec_ch, rate):
    w = int(round(0.005 * rate))
    pos = click_positions(ref_ch, rate)
    err = dec_ch - ref_ch
    energies = []
    for p in pos:
        if p - w < 0:
            continue
        seg = err[p - w:p]
        energies.append(np.sum(seg * seg))
    if not energies:
        return float("nan")
    return 10.0 * np.log10(np.mean(energies) + 1e-30)


def measure_stream(input_f32, mm_f32, mf_pcm16, rate, ch, sig):
    ref = load_f32(input_f32, ch)
    dec = load_f32(mm_f32, ch)
    decmf = load_pcm16(mf_pcm16, ch)
    n = len(ref)
    row = {}
    snr15, snr8, pe = [], [], []
    delays = []
    for c in range(ch):
        r = ref[:, c]
        d_full = dec[:, c]
        lag = delay_of(r, d_full)
        delays.append(lag)
        d = aligned(r, d_full, lag)
        sl = slice(EDGE, n - EDGE)
        snr15.append(snr_band(r[sl], d[sl], rate, 15000.0))
        snr8.append(snr_band(r[sl], d[sl], rate, 8000.0))
        if sig == "click":
            pe.append(preecho_db(r, d, rate))
    row["delay_minimp3"] = ",".join(str(x) for x in delays)
    row["snr15_minimp3_dB"] = min(snr15)
    row["snr8_minimp3_dB"] = min(snr8)
    row["preecho_dB"] = max(pe) if pe else ""
    # MF check: its own delay, same band measures, channel 0 only (MF is int16 output).
    mf_snr15 = []
    mf_delay = []
    for c in range(ch):
        r = ref[:, c]
        m_full = decmf[:, c]
        lag = delay_of(r, m_full)
        mf_delay.append(lag)
        m = aligned(r, m_full, lag)
        sl = slice(EDGE, n - EDGE)
        mf_snr15.append(snr_band(r[sl], m[sl], rate, 15000.0))
    row["delay_mf"] = ",".join(str(x) for x in mf_delay)
    row["snr15_mf_dB"] = min(mf_snr15)
    return row


def main():
    d = sys.argv[1]
    out = sys.argv[2]
    rows = []
    for mp3 in sorted(glob.glob(os.path.join(d, "*.mp3"))):
        base = os.path.basename(mp3)
        m = SIG_RE.match(base)
        if not m:
            continue
        sig, rate, ch, kbps, enc = m.group("sig"), int(m.group("rate")), int(m.group("ch")), int(m.group("kbps")), m.group("enc")
        stem = mp3[:-4]
        inp = os.path.join(d, f"{sig}_{rate}_{ch}.f32")
        mm = stem + ".mm.f32"
        mf = stem + ".mf.pcm16"
        if not (os.path.exists(inp) and os.path.exists(mm) and os.path.exists(mf)):
            print("missing decodes for", base)
            continue
        row = measure_stream(inp, mm, mf, rate, ch, sig)
        row.update(dict(sig=sig, rate=rate, ch=ch, kbps=kbps, enc=enc))
        rows.append(row)
        print(f"{sig:7s} {rate} ch{ch} {kbps:3d} {enc:4s} snr15={row['snr15_minimp3_dB']:7.2f} snr8={row['snr8_minimp3_dB']:7.2f} "
              f"pre={row['preecho_dB']} mf15={row['snr15_mf_dB']:7.2f} delay={row['delay_minimp3']}")
    cols = ["sig", "rate", "ch", "kbps", "enc", "snr15_minimp3_dB", "snr8_minimp3_dB", "preecho_dB",
            "snr15_mf_dB", "delay_minimp3", "delay_mf"]
    with open(out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in rows:
            w.writerow({k: r.get(k, "") for k in cols})
    print("wrote", out, len(rows), "rows")


if __name__ == "__main__":
    main()
