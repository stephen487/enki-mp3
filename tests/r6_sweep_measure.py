"""Round 6 lowpass sweep measurement (minimp3 referee only).

Usage: python r6_sweep_measure.py <dir> <out.csv>
For each <sig>_<rate>_2_<kbps>_c<cut>.mp3 with its minimp3 decode <stem>.mm.f32 and the exact input
<sig>_<rate>_2.f32, writes the SNR over 0-15 kHz and 0-8 kHz (worst channel, the r5 method), and for the
sweep signal the response deviation over 20 Hz - 15 kHz (audio_measure.sweep_response, c2 mark).
"""
import csv
import glob
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import audio_measure  # noqa: E402
import r5_measure  # noqa: E402

NAME_RE = re.compile(r"^(?P<sig>[a-z]+)_(?P<rate>\d+)_2_(?P<kbps>\d+)_c(?P<cut>\d+)\.mp3$")
EDGE = 4096


def main():
    d, out = sys.argv[1], sys.argv[2]
    rows = []
    for mp3 in sorted(glob.glob(os.path.join(d, "*.mp3"))):
        m = NAME_RE.match(os.path.basename(mp3))
        if not m:
            continue
        sig, rate, kbps, cut = m.group("sig"), int(m.group("rate")), int(m.group("kbps")), int(m.group("cut"))
        stem = mp3[:-4]
        inp = os.path.join(d, f"{sig}_{rate}_2.f32")
        mm = stem + ".mm.f32"
        if not (os.path.exists(inp) and os.path.exists(mm)):
            print("missing", os.path.basename(mp3))
            continue
        ref = r5_measure.load_f32(inp, 2)
        dec = r5_measure.load_f32(mm, 2)
        n = len(ref)
        s15, s8 = [], []
        for c in range(2):
            r = ref[:, c]
            lag = r5_measure.delay_of(r, dec[:, c])
            al = r5_measure.aligned(r, dec[:, c], lag)
            sl = slice(EDGE, n - EDGE)
            s15.append(r5_measure.snr_band(r[sl], al[sl], rate, 15000.0))
            s8.append(r5_measure.snr_band(r[sl], al[sl], rate, 8000.0))
        row = dict(sig=sig, rate=rate, kbps=kbps, cut=cut, snr15=min(s15), snr8=min(s8), c2_dev="")
        if sig == "sweep":
            lag = r5_measure.delay_of(ref[:, 0], dec[:, 0])
            f, g = audio_measure.sweep_response(ref, dec, lag, rate)
            band = (f >= 20) & (f <= 15000)
            vals = g[band]
            row["c2_dev"] = float(np.nanmax(np.abs(vals - np.nanmean(vals))))
        rows.append(row)
        print(f"{sig:6s} {rate} {kbps:3d} cut={cut:5d} snr15={row['snr15']:.3f} snr8={row['snr8']:.3f} c2={row['c2_dev']}")
    cols = ["sig", "rate", "kbps", "cut", "snr15", "snr8", "c2_dev"]
    with open(out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        w.writerows(rows)
    print("wrote", out, len(rows), "rows")


if __name__ == "__main__":
    main()
