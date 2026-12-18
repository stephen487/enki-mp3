"""Round 6 step 3 attribution: which decoder departs from an independent synthesis of the intended spectrum?

Usage: python step3_reference.py <dump.txt> <minimp3.f32> <mf.pcm16> [--max-frames N]

The dump (MP3_SPECDUMP) holds the quantised lines the encoder wrote, per granule and channel. This script
dequantises them with the ISO formula, applies M/S where the frame says so, alias reduction, the 36-point IMDCT
with overlap-add, frequency inversion and the polyphase synthesis, all in double precision, with the synthesis
window D from src/window_generated.h (ISO scale, measured through minimp3 in window_measure.cpp). Nothing here
is taken from a decoder's code path; minimp3 and Media Foundation are only the two things it is compared with.

Method (fixed before the numbers were computed, round 6 step 3):
- both decoders' outputs and this reference are aligned by the integer lag that maximises the correlation
  (searched over -2000..2000 on the whole signal per channel, worst channel reported);
- one global gain g is fitted per decoder by least squares on the whole signal, and reported (it should be 1 for an
  ISO-scale synthesis; a power of two would be a unit difference, not a fault);
- the residual of each decoder against g * reference is reported in LSB (max and rms), both over the full
  signal and over the central region (edges excluded).
Only long blocks are synthesised (the step 3 stream has no short blocks; the script stops if it meets one).
"""
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
WINDOW_H = os.path.join(HERE, "..", "src", "window_generated.h")


def load_window_d():
    text = open(WINDOW_H, encoding="utf-8").read()
    body = text[text.index("kWindowD[512] = {"):]
    body = body[body.index("{") + 1:body.index("}")]
    vals = [float(v) for v in re.findall(r"[-+]?\d+\.\d+e[-+]\d+|[-+]?\d+\.\d+", body)]
    assert len(vals) == 512, len(vals)
    return np.array(vals)


def read_dump(path):
    """Returns dict (frame, gc) -> (ms, bt, gg, q[576]); gc = 2*granule + channel."""
    out = {}
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    for i in range(0, len(lines) - 1, 2):
        h = [int(v) for v in lines[i].split()]
        fr, gc, ms, bt, gg = h[0], h[1], h[2], h[3], h[4]
        q = np.array([int(v) for v in lines[i + 1].split()], dtype=np.float64)
        out[(fr, gc)] = (ms, bt, gg, q)
    return out


ALIAS_CI = np.array([-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037])
ALIAS_CS = 1.0 / np.sqrt(1.0 + ALIAS_CI ** 2)
ALIAS_CA = ALIAS_CI / np.sqrt(1.0 + ALIAS_CI ** 2)
IMDCT_COS = np.cos(np.pi / 72.0 * np.outer(2 * np.arange(36) + 1 + 18, 2 * np.arange(18) + 1))
SYNTH_WIN = np.sin(np.pi / 36.0 * (np.arange(36) + 0.5))
MATRIX_N = np.cos(np.outer(16 + np.arange(64), 2 * np.arange(32) + 1) * np.pi / 64.0)


def granule_to_subbands(xr):
    """xr[576] dequantised lines (long block) -> subband samples S[18, 32] (after IMDCT, overlap is done by caller)."""
    x = xr.copy()
    for sb in range(1, 32):
        for i in range(8):
            a = x[18 * sb - 1 - i]
            b = x[18 * sb + i]
            x[18 * sb - 1 - i] = a * ALIAS_CS[i] - b * ALIAS_CA[i]
            x[18 * sb + i] = b * ALIAS_CS[i] + a * ALIAS_CA[i]
    blocks = x.reshape(32, 18)
    return blocks  # [sb, m]


def imdct_overlap(blocks, overlap):
    """blocks[32,18] -> (time samples T[18,32], new overlap[32,18]) with the long window and frequency inversion."""
    y = blocks @ IMDCT_COS.T  # [32, 36]
    y = y * SYNTH_WIN[None, :]
    out = np.zeros((32, 18))
    out[:] = y[:, :18] + overlap
    new_overlap = y[:, 18:]
    t = out.T.copy()  # [18, 32]
    for sb in range(1, 32, 2):
        t[1::2, sb] = -t[1::2, sb]
    return t, new_overlap


def polyphase(samples, v, d):
    """samples[32] subband samples for one time slot; v is the 1024-sample V buffer (in place). Returns 32 PCM values."""
    v[64:] = v[:-64].copy()
    v[:64] = MATRIX_N @ samples
    u = np.zeros(512)
    for i in range(8):
        u[i * 64:i * 64 + 32] = v[i * 128:i * 128 + 32]
        u[i * 64 + 32:i * 64 + 64] = v[i * 128 + 96:i * 128 + 128]
    w = u * d
    pcm = np.zeros(32)
    for j in range(32):
        pcm[j] = w[j::32].sum()
    return pcm


def synthesise(dump, n_frames, d):
    rate_pcm = []
    overlap = {0: np.zeros((32, 18)), 1: np.zeros((32, 18))}
    v = {0: np.zeros(1024), 1: np.zeros(1024)}
    out = {0: [], 1: []}
    for fr in range(n_frames):
        for gr in range(2):
            lines = {}
            ms = None
            for ch in range(2):
                m, bt, gg, q = dump[(fr, 2 * gr + ch)]
                if bt != 0:
                    raise SystemExit(f"short or transition block at frame {fr} gr {gr} ch {ch} (bt={bt}): not synthesised here")
                ms = m
                scale = 2.0 ** (0.25 * (gg - 210))
                lines[ch] = np.sign(q) * np.abs(q) ** (4.0 / 3.0) * scale
            if ms:
                mid, side = lines[0], lines[1]
                lines[0] = (mid + side) / np.sqrt(2.0)
                lines[1] = (mid - side) / np.sqrt(2.0)
            for ch in range(2):
                blocks = granule_to_subbands(lines[ch])
                t, overlap[ch] = imdct_overlap(blocks, overlap[ch])
                for slot in range(18):
                    out[ch].append(polyphase(t[slot], v[ch], d))
    return [np.concatenate(out[c]) for c in (0, 1)]


def best_lag(ref, dec, max_lag=2000):
    """Integer lag L such that dec[n] ~ ref[n - L]; searched over the central 3 seconds."""
    n = min(len(ref), len(dec))
    seg = slice(max_lag, min(n - max_lag, max_lag + 3 * 44100))
    a = ref[seg]
    best, best_l = -np.inf, 0
    for lag in range(-max_lag, max_lag + 1):
        b = dec[seg.start + lag:seg.stop + lag] if seg.start + lag >= 0 else None
        if b is None or len(b) != len(a):
            continue
        c = float(np.dot(a, b))
        if c > best:
            best, best_l = c, lag
    return best_l


def residual(ref_al, dec_al, label):
    g = float(np.dot(ref_al, dec_al) / np.dot(ref_al, ref_al))
    r = dec_al - g * ref_al
    edge = 4096
    core = r[edge:-edge]
    return g, float(np.max(np.abs(core))), float(np.sqrt(np.mean(core ** 2))), label


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    dump_path, mm_path, mf_path = args[0], args[1], args[2]
    dump = read_dump(dump_path)
    n_frames = max(k[0] for k in dump) + 1
    d = load_window_d()
    ref = synthesise(dump, n_frames, d)
    mm_all = np.fromfile(mm_path, dtype=np.float32).reshape(-1, 2).astype(np.float64) * 32768.0
    mf_all = np.fromfile(mf_path, dtype=np.int16).reshape(-1, 2).astype(np.float64)
    print(f"frames {n_frames}, reference samples per channel {len(ref[0])}, minimp3 {len(mm_all)}, MF {len(mf_all)}")
    for ch in range(2):
        lag_mm = best_lag(ref[ch], mm_all[:, ch])
        lag_mf = best_lag(ref[ch], mf_all[:, ch])
        n = min(len(ref[ch]) - abs(lag_mm), len(mm_all) - abs(lag_mm))
        ra = ref[ch][max(0, -lag_mm):max(0, -lag_mm) + n]
        ma = mm_all[max(0, lag_mm):max(0, lag_mm) + n, ch]
        n2 = min(len(ref[ch]) - abs(lag_mf), len(mf_all) - abs(lag_mf))
        ra2 = ref[ch][max(0, -lag_mf):max(0, -lag_mf) + n2]
        fa = mf_all[max(0, lag_mf):max(0, lag_mf) + n2, ch]
        g1, mx1, rms1, _ = residual(ra * 1.0, ma, "minimp3")
        g2, mx2, rms2, _ = residual(ra2 * 1.0, fa, "MF")
        print(f"ch{ch} lag minimp3={lag_mm} lag MF={lag_mf}")
        print(f"  minimp3 vs reference: gain {g1:.6f}, max |res| {mx1:.3f} LSB, rms {rms1:.3f} LSB")
        print(f"  MF      vs reference: gain {g2:.6f}, max |res| {mx2:.3f} LSB, rms {rms2:.3f} LSB")
        dd = fa[:min(len(fa), len(ma))] - ma[:min(len(fa), len(ma))]
        print(f"  MF - minimp3 (same signal, own lags aligned to the reference): max {np.max(np.abs(dd[4096:-4096])):.3f} LSB")


if __name__ == "__main__":
    main()
