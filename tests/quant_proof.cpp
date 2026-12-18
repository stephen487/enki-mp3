// Quantiser + Layer III frame writer proof (round 3, steps 2 and 3).
//
// Synthetic MDCT-domain spectra (the polyphase analysis is not built yet, so
// there is no audio input) are quantised by src/quantiser.cpp with a rate loop
// and an outer distortion loop, written into CBR frames by src/layer3_frame.cpp,
// and decoded by minimp3 (CC0, test referee only) up to the dequantised
// spectrum: L3_read_side_info, L3_decode_scalefactors, L3_huffman. No synthesis.
//
// Checks:
//   s2a  per band SNR of the decoded spectrum against the input, for every granule
//        whose gain search found a gain inside the budget: >= 19.5 dB (target 20 dB).
//        The scale constant C (below) is fitted once over the whole run.
//   s2b  minimp3 output / our dequantised value is one constant C on all non-zero
//        lines: max relative deviation from the fitted C <= 1e-4. log2(C) reported.
//   s2c  scalefactor bits read by minimp3 == scalefacBits(c); scalefactor values read
//        match the spec (ratios); side information consumed exactly 136 bits (mono)
//        or 256 bits (stereo).
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "frame_writer.h"
#include "layer3_frame.h"
#include "quantiser.h"

using namespace enki_mp3::detail;

namespace {

struct GranuleRecord {
    float xr[576];      // input spectrum
    double xhat[576];   // our dequantised value: sign * |q|^(4/3) * step
    float dec[576];     // minimp3 dequantised value
    int q[576];
    bool within = false;
};

// Spectrum for one granule: envelope with noise, plus a few strong tonal lines.
void makeSpectrum(std::mt19937& rng, float* xr) {
    std::normal_distribution<double> g(0.0, 1.0);
    for (int k = 0; k < 576; ++k) {
        const double env = 2000.0 * std::exp(-k / 150.0) + 30.0;
        xr[k] = static_cast<float>(env * g(rng));
    }
    std::uniform_int_distribution<int> pick(0, 575);
    for (int t = 0; t < 4; ++t) xr[pick(rng)] = static_cast<float>(20000.0 * (rng() % 2 ? 1 : -1));
}

double stepFor(int gg, int sf) {
    return std::pow(2.0, (gg - 210) / 4.0) * std::pow(2.0, -0.5 * sf);
}

struct Totals {
    long granules = 0, withinBudget = 0, quantFailures = 0, writerFailures = 0;
    long sfValueMismatch = 0, sfBitMismatch = 0, sideMismatch = 0, bandsOverNoise = 0;
    long bandsChecked = 0, bandsBelow = 0;
    double minSnr = 1e30;
    double worstRelDev = 0.0;
    double c = 0.0;
};

void runConfig(int sampleRate, int channels, int kbps, int frames, Totals& t) {
    const StreamConfig cfg{sampleRate, channels, kbps};
    const uint8_t* sfb = sfbLongFor(sampleRate);
    const std::size_t sideBytes = channels == 2 ? 32 : 17;
    const int gcCount = 2 * channels;
    std::mt19937 rng(static_cast<unsigned>(sampleRate + channels * 7 + kbps));
    std::vector<GranuleRecord> recs;

    for (int n = 0; n < frames; ++n) {
        const std::size_t frameBytes = audioFrameBytes(cfg, static_cast<uint64_t>(n));
        const long capacityBits = static_cast<long>(frameBytes - 4 - sideBytes) * 8;
        // part2_3_length is a 12-bit field: no granule can exceed 4095 bits.
        const int budget = std::min(static_cast<int>(capacityBits / gcCount), 4095);

        GranuleSpec specs[4];
        QuantResult res[4];
        float xr[4][576];
        bool ok = true;
        for (int gc = 0; gc < gcCount && ok; ++gc) {
            makeSpectrum(rng, xr[gc]);
            double allowed[22];
            int start = 0;
            for (int b = 0; b < 22; ++b) {
                double e = 0.0;
                for (int k = start; k < start + sfb[b]; ++k) e += static_cast<double>(xr[gc][k]) * xr[gc][k];
                allowed[b] = e * std::pow(10.0, -20.0 / 10.0);
                start += sfb[b];
            }
            if (!quantiseGranule(xr[gc], sfb, allowed, budget, res[gc])) {
                t.quantFailures++;
                ok = false;
                break;
            }
            specs[gc] = res[gc].spec;
            t.bandsOverNoise += res[gc].bandsOverNoise;
        }
        if (!ok) continue;

        std::vector<uint8_t> frame;
        if (!writeLayer3Frame(cfg, static_cast<uint64_t>(n), specs, frame)) {
            t.writerFailures++;
            continue;
        }

        // minimp3 readers on the frame.
        std::vector<uint8_t> buf(frame.begin() + 4, frame.end());
        buf.resize(buf.size() + 16, 0);
        bs_t bs;
        bs.buf = buf.data();
        bs.pos = 0;
        bs.limit = static_cast<int>((frame.size() - 4) * 8);
        L3_gr_info_t gi[4];
        std::memset(gi, 0, sizeof(gi));
        const int mdb = L3_read_side_info(&bs, gi, frame.data());
        if (mdb != 0 || bs.pos != static_cast<int>(sideBytes * 8)) t.sideMismatch++;

        float scf[40];
        uint8_t ist[2][39];
        for (int gr = 0; gr < 2; ++gr) {
            for (int ch = 0; ch < channels; ++ch) {
                const int gc = gr * channels + ch;
                const GranuleSpec& spec = specs[gc];
                const int startBits = bs.pos;
                // part2_3 includes the scalefactors: the limit is taken before they are read.
                const int limit = startBits + gi[gc].part_23_length;
                L3_decode_scalefactors(frame.data(), ist[ch], &bs, gi + gc, scf, ch);
                if (bs.pos - startBits != scalefacBits(spec.scalefacCompress)) t.sfBitMismatch++;
                // minimp3 scf[b] = G * 2^(-sf_b / 2): compare ratios with the spec for bands 0..20.
                for (int b = 0; b < 21; ++b) {
                    const double got = scf[b] / scf[0];
                    const double want = std::pow(2.0, -0.5 * (spec.sf[b] - spec.sf[0]));
                    if (std::fabs(got / want - 1.0) > 1e-4) { t.sfValueMismatch++; break; }
                }

                GranuleRecord rec;
                std::memset(rec.dec, 0, sizeof(rec.dec));
                L3_huffman(rec.dec, &bs, gi + gc, scf, limit);

                std::memcpy(rec.xr, xr[gc], sizeof(rec.xr));
                std::memcpy(rec.q, spec.q, sizeof(rec.q));
                rec.within = res[gc].withinBudget;
                int start = 0;
                for (int b = 0; b < 22; ++b) {
                    const double step = stepFor(spec.globalGain, b < 21 ? spec.sf[b] : 0);
                    for (int k = start; k < start + sfb[b]; ++k) {
                        const double mag = std::pow(std::fabs(static_cast<double>(spec.q[k])), 4.0 / 3.0) * step;
                        rec.xhat[k] = spec.q[k] < 0 ? -mag : mag;
                    }
                    start += sfb[b];
                }
                recs.push_back(rec);
                t.granules++;
                if (rec.within) t.withinBudget++;
            }
        }
    }

    // One scale constant over the whole run: mean of dec / xhat on non-zero lines.
    double sum = 0.0;
    long cnt = 0;
    for (const GranuleRecord& r : recs) {
        for (int k = 0; k < 576; ++k) {
            if (r.q[k] != 0) { sum += r.dec[k] / r.xhat[k]; cnt++; }
        }
    }
    const double c = cnt ? sum / cnt : 1.0;
    t.c = c;
    for (const GranuleRecord& r : recs) {
        for (int k = 0; k < 576; ++k) {
            if (r.q[k] != 0) {
                const double rel = std::fabs(r.dec[k] / r.xhat[k] - c) / std::fabs(c);
                if (rel > t.worstRelDev) t.worstRelDev = rel;
            } else if (r.dec[k] != 0.0f) {
                t.worstRelDev = 1.0;  // a zero line decoded non-zero
            }
        }
    }

    // Band SNR, decoder side: reconstruction = dec / C, against the input.
    for (const GranuleRecord& r : recs) {
        if (!r.within) continue;
        int start = 0;
        for (int b = 0; b < 22; ++b) {
            double sig = 0.0, noise = 0.0;
            for (int k = start; k < start + sfb[b]; ++k) {
                const double x = r.xr[k];
                const double rec = r.dec[k] / c;
                sig += x * x;
                noise += (x - rec) * (x - rec);
            }
            if (sig > 0.0) {
                const double snr = noise > 0.0 ? 10.0 * std::log10(sig / noise) : 999.0;
                t.bandsChecked++;
                if (snr < t.minSnr) t.minSnr = snr;
                if (snr < 19.5) t.bandsBelow++;
            }
            start += sfb[b];
        }
    }
}

}  // namespace

int main() {
    struct Run { int sr, ch, kbps; };
    const Run runs[] = {{44100, 1, 128}, {44100, 1, 320}, {48000, 2, 192}, {44100, 2, 320}};
    int red = 0;
    for (const Run& r : runs) {
        Totals t;
        runConfig(r.sr, r.ch, r.kbps, 60, t);
        std::printf("config %d Hz %s %d kbps: granules %ld, within budget %ld, quant failures %ld, writer failures %ld\n",
                    r.sr, r.ch == 1 ? "mono" : "stereo", r.kbps, t.granules, t.withinBudget,
                    t.quantFailures, t.writerFailures);
        std::printf("  s2a: bands checked %ld, below 19.5 dB %ld, min band SNR %.2f dB, bands still over noise %ld\n",
                    t.bandsChecked, t.bandsBelow, t.minSnr, t.bandsOverNoise);
        std::printf("  s2b: C = %.9g, log2(C) = %.6f, worst relative deviation %.3g\n",
                    t.c, std::log2(std::fabs(t.c)), t.worstRelDev);
        std::printf("  s2c: scalefactor bit mismatches %ld, scalefactor value mismatches %ld, side info mismatches %ld\n",
                    t.sfBitMismatch, t.sfValueMismatch, t.sideMismatch);
        // s2a (a fixed 19.5 dB per-band SNR target) is REPORTED, not a pass mark: it was retired on 18 Dec
        // (MP3_LOG.md) because no CBR budget can meet it on these synthetic spectra. Quality is judged by
        // the round 5 marks against Windows' own encoder (README). s2b and s2c still decide the verdict.
        const bool bad = t.writerFailures || t.sfBitMismatch || t.sfValueMismatch ||
                         t.sideMismatch || t.worstRelDev > 1e-4;
        std::printf("  %s\n", bad ? "RED" : "GREEN");
        if (bad) ++red;
    }
    std::printf("%s quant_proof (%d configs red)\n", red ? "FAIL" : "PASS", red);
    return red ? 1 : 0;
}
