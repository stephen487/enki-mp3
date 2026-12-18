// Round 7 step 3 (M3 gap): non-zero scalefactors, direct frame-writer test.
//
// No stream the quantiser makes in rounds 5-6 uses a non-zero scalefactor (quant_proof and the
// step 3 dumps: 0 of 1536 granules), so a mutant that writes scalefactors as zero was never seen.
// This test FORCES the scalefactors: each granule/channel gets a set sf[0..20] with values 0..7
// (several bands non-zero in every granule), a small random integer spectrum, and a fixed gain.
// The frame is written by writeLayer3Frame and decoded by minimp3 (CC0, test referee only):
// L3_read_side_info, L3_decode_scalefactors, L3_huffman.
//
// PRE-REGISTERED marks (round 7, written before the first run):
//   sf1  every granule: the scalefactor bits minimp3 reads == scalefacBits(scalefac_compress)
//   sf2  every granule: for bands 0..20, minimp3's scalefactor step ratio equals 2^(-(sf_b - sf_0)/2)
//        within 1e-4 (so the decoder applied the scalefactors we wrote)
//   sf3  every granule: minimp3's dequantised value dec[k] equals C * sign(q) |q|^(4/3) 2^((gg-210)/4) 2^(-sf_b/2)
//        for ONE constant C over the whole run, relative deviation <= 1e-4 on non-zero lines; zero lines decode to 0
// Mutation M3 (scalefactors written as zero in src/layer3_frame.cpp) must turn sf2 and sf3 red.
//
// Build: tests/sf_proof.cpp, linked to enki_mp3; minimp3 vendored under tests/third_party/minimp3.

#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "frame_writer.h"
#include "layer3_frame.h"

using namespace enki_mp3::detail;

namespace {

constexpr int kGain = 200;

struct Result {
    long granules = 0, writerFailures = 0, chooseFailures = 0, sideMismatch = 0;
    long sf1Bad = 0, sf2Bad = 0, sf3Bad = 0;
    long nonZeroSfBands = 0;
    double c = 0.0;
    double worstRelDev = 0.0;
};

double stepFor(int gg, int sf) { return std::pow(2.0, (gg - 210) / 4.0) * std::pow(2.0, -0.5 * sf); }

void runConfig(int sampleRate, int channels, int kbps, int frames, Result& r) {
    const StreamConfig cfg{sampleRate, channels, kbps};
    const uint8_t* sfb = sfbLongFor(sampleRate);
    const std::size_t sideBytes = channels == 2 ? 32 : 17;
    std::mt19937 rng(static_cast<unsigned>(sampleRate * 3 + channels * 11 + kbps));
    std::uniform_int_distribution<int> sfPick(0, 7), qPick(-2, 2), coin(0, 9);

    struct Rec { int q[576]; int sf[21]; int gg; int sfCompress; double dec[576]; };
    std::vector<Rec> recs;

    for (int n = 0; n < frames; ++n) {
        GranuleSpec specs[4];
        const int gcCount = 2 * channels;
        bool ok = true;
        for (int gc = 0; gc < gcCount && ok; ++gc) {
            GranuleSpec& s = specs[gc];
            s.globalGain = kGain;
            s.blockType = 0;
            for (int b = 0; b < 21; ++b) s.sf[b] = static_cast<uint8_t>(sfPick(rng));
            s.sf[21] = s.sf[22] = 0;
            const int c = chooseScalefacCompress(s.sf);
            if (c < 0) { r.chooseFailures++; ok = false; break; }
            s.scalefacCompress = c;
            // Sparse small integer spectrum: about one line in ten is non-zero, magnitude 1..2.
            int start = 0;
            for (int b = 0; b < 22; ++b) {
                for (int k = start; k < start + sfb[b]; ++k) {
                    const int v = qPick(rng);
                    s.q[k] = coin(rng) == 0 ? (v == 0 ? 1 : v) : 0;
                }
                start += sfb[b];
            }
            for (int b = 0; b < 21; ++b) if (s.sf[b] != 0) r.nonZeroSfBands++;
        }
        if (!ok) continue;

        std::vector<uint8_t> frame;
        if (!writeLayer3Frame(cfg, static_cast<uint64_t>(n), specs, frame)) {
            r.writerFailures++;
            continue;
        }

        std::vector<uint8_t> buf(frame.begin() + 4, frame.end());
        buf.resize(buf.size() + 16, 0);
        bs_t bs;
        bs.buf = buf.data();
        bs.pos = 0;
        bs.limit = static_cast<int>((frame.size() - 4) * 8);
        L3_gr_info_t gi[4];
        std::memset(gi, 0, sizeof(gi));
        const int mdb = L3_read_side_info(&bs, gi, frame.data());
        if (mdb != 0 || bs.pos != static_cast<int>(sideBytes * 8)) r.sideMismatch++;

        float scf[40];
        uint8_t ist[2][39];
        for (int gr = 0; gr < 2; ++gr) {
            for (int ch = 0; ch < channels; ++ch) {
                const int gc = gr * channels + ch;
                const GranuleSpec& spec = specs[gc];
                const int startBits = bs.pos;
                const int limit = startBits + gi[gc].part_23_length;
                L3_decode_scalefactors(frame.data(), ist[ch], &bs, gi + gc, scf, ch);
                if (bs.pos - startBits != scalefacBits(spec.scalefacCompress)) r.sf1Bad++;
                for (int b = 0; b < 21; ++b) {
                    const double got = scf[b] / scf[0];
                    const double want = std::pow(2.0, -0.5 * (spec.sf[b] - spec.sf[0]));
                    if (std::fabs(got / want - 1.0) > 1e-4) { r.sf2Bad++; break; }
                }
                Rec rec;
                std::memcpy(rec.q, spec.q, sizeof(rec.q));
                for (int b = 0; b < 21; ++b) rec.sf[b] = spec.sf[b];  // uint8 -> int, not memcpy
                rec.gg = spec.globalGain;
                rec.sfCompress = spec.scalefacCompress;
                float dec[576];
                std::memset(dec, 0, sizeof(dec));
                L3_huffman(dec, &bs, gi + gc, scf, limit);
                for (int k = 0; k < 576; ++k) rec.dec[k] = dec[k];
                recs.push_back(rec);
                r.granules++;
            }
        }
    }

    // One constant C over the run: dec / (expected without C) on non-zero lines.
    double sum = 0.0;
    long cnt = 0;
    for (const Rec& rec : recs) {
        int start = 0;
        for (int b = 0; b < 22; ++b) {
            const double step = stepFor(rec.gg, b < 21 ? rec.sf[b] : 0);
            for (int k = start; k < start + sfb[b]; ++k) {
                if (rec.q[k] == 0) continue;
                const double mag = std::pow(std::fabs(static_cast<double>(rec.q[k])), 4.0 / 3.0) * step;
                const double xhat = rec.q[k] < 0 ? -mag : mag;
                sum += rec.dec[k] / xhat;
                cnt++;
            }
            start += sfb[b];
        }
    }
    const double c = cnt ? sum / cnt : 1.0;
    r.c = c;
    for (const Rec& rec : recs) {
        int start = 0;
        for (int b = 0; b < 22; ++b) {
            const double step = stepFor(rec.gg, b < 21 ? rec.sf[b] : 0);
            for (int k = start; k < start + sfb[b]; ++k) {
                if (rec.q[k] == 0) {
                    if (rec.dec[k] != 0.0) { r.sf3Bad++; }
                    continue;
                }
                const double mag = std::pow(std::fabs(static_cast<double>(rec.q[k])), 4.0 / 3.0) * step;
                const double xhat = rec.q[k] < 0 ? -mag : mag;
                const double rel = std::fabs(rec.dec[k] / xhat - c) / std::fabs(c);
                if (rel > r.worstRelDev) r.worstRelDev = rel;
                if (rel > 1e-4) r.sf3Bad++;
            }
            start += sfb[b];
        }
    }
}

}  // namespace

int main() {
    struct Cfg { int rate, ch, kbps; };
    const Cfg cfgs[] = {{44100, 1, 128}, {44100, 2, 320}, {48000, 1, 320}, {48000, 2, 128}};
    bool allGreen = true;
    for (const Cfg& c : cfgs) {
        Result r;
        runConfig(c.rate, c.ch, c.kbps, 40, r);
        const bool bad = r.writerFailures || r.chooseFailures || r.sideMismatch || r.sf1Bad || r.sf2Bad || r.sf3Bad ||
                         r.granules == 0 || r.nonZeroSfBands == 0;
        std::printf("sf_proof %d Hz ch%d %d kbps: granules %ld, nonzero sf bands %ld, writer fail %ld, choose fail %ld, "
                    "side %ld, sf1 bits %ld, sf2 values %ld, sf3 dequant %ld (C=%.9g, worst rel dev %.3g) -> %s\n",
                    c.rate, c.ch, c.kbps, r.granules, r.nonZeroSfBands, r.writerFailures, r.chooseFailures,
                    r.sideMismatch, r.sf1Bad, r.sf2Bad, r.sf3Bad, r.c, r.worstRelDev, bad ? "RED" : "GREEN");
        if (bad) allGreen = false;
    }
    std::printf("sf_proof: %s\n", allGreen ? "PASS" : "FAIL");
    return allGreen ? 0 : 1;
}
