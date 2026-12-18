// Block-switching proof: the encoder's hybrid stage for every block type (normal, start, short, stop)
// round-trips through minimp3's own decoder stages (CC0 referee, test only). Decoder chain per granule
// (minimp3 L3_decode): L3_antialias (not for short) -> L3_imdct_gr (n_long_bands = 0: all 32 subbands use
// the block type) -> L3_change_sign. Encoder chain under test: frequency inversion -> mdctBlock36 per
// subband with overlap (previous granule's samples) -> antialiasEncode (not for short).
//
// MARK (pre-registered, round 5 step 2): every LEGAL block-type sequence round-trips at >= 60 dB.
// Legal = blockSuccessionLegal(). Illegal successions are reported, not marked.
// Decoded granule g+1 must equal the subband samples of granule g.
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "hybrid.h"

namespace {

constexpr int kLength = 7;     // granules per sequence
constexpr double kMarkDb = 60.0;

// Round trip of one block-type sequence. Returns SNR in dB over granules 0..L-2.
double roundTripDb(const std::vector<int>& types, unsigned seed) {
    const int n = static_cast<int>(types.size());
    std::vector<std::vector<float>> sub(n, std::vector<float>(576));
    unsigned s = seed;
    for (auto& g : sub)
        for (auto& v : g) {
            s = s * 1664525u + 1013904223u;
            v = (static_cast<float>(s >> 8) / 16777216.0f) - 0.5f;
        }

    // Encoder: frequency inversion of each granule, then the lapped transform with overlap.
    std::vector<std::vector<float>> lines(n, std::vector<float>(576));
    std::vector<float> prev(576, 0.0f);
    for (int g = 0; g < n; g++) {
        std::vector<float> t = sub[g];
        enki_mp3::detail::frequencyInversionEncode(t.data());
        for (int sb = 0; sb < 32; sb++) {
            float in36[36];
            for (int i = 0; i < 18; i++) in36[i] = prev[sb * 18 + i];
            for (int i = 0; i < 18; i++) in36[18 + i] = t[sb * 18 + i];
            enki_mp3::detail::mdctBlock36(in36, &lines[g][sb * 18], types[g]);
        }
        if (types[g] != enki_mp3::detail::kBlockShort) enki_mp3::detail::antialiasEncode(lines[g].data());
        prev = t;
    }

    // Decoder: minimp3 stages, one granule at a time, with its overlap state.
    float overlap[9 * 32];
    std::memset(overlap, 0, sizeof(overlap));
    std::vector<std::vector<float>> decoded(n, std::vector<float>(576));
    for (int g = 0; g < n; g++) {
        float grbuf[576];
        std::memcpy(grbuf, lines[g].data(), sizeof(grbuf));
        if (types[g] != enki_mp3::detail::kBlockShort) L3_antialias(grbuf, 31);
        L3_imdct_gr(grbuf, overlap, static_cast<unsigned>(types[g]), 0u);
        L3_change_sign(grbuf);
        std::memcpy(decoded[g].data(), grbuf, sizeof(grbuf));
    }

    double num = 0.0, den = 0.0;
    for (int g = 0; g + 1 < n; g++) {
        for (int i = 0; i < 576; i++) {
            const double a = sub[g][i];
            const double d = decoded[g + 1][i];
            num += (a - d) * (a - d);
            den += a * a;
        }
    }
    return 10.0 * std::log10(den / (num + 1e-300));
}

// Enumerate sequences of kLength block types; legal ones only if `legal` is true.
void enumerate(std::vector<int>& cur, bool legal, std::vector<std::vector<int>>& out) {
    if (static_cast<int>(cur.size()) == kLength) {
        out.push_back(cur);
        return;
    }
    for (int t = 0; t < 4; t++) {
        if (!cur.empty() && legal && !enki_mp3::detail::blockSuccessionLegal(cur.back(), t)) continue;
        if (!cur.empty() && !legal && enki_mp3::detail::blockSuccessionLegal(cur.back(), t)) continue;
        cur.push_back(t);
        enumerate(cur, legal, out);
        cur.pop_back();
    }
}

}  // namespace

int main() {
    std::vector<std::vector<int>> legalSeqs, illegalSeqs;
    std::vector<int> cur;
    enumerate(cur, true, legalSeqs);
    enumerate(cur, false, illegalSeqs);

    double worstLegal = 1e9;
    std::vector<int> worstSeq;
    unsigned seed = 7u;
    for (const auto& seq : legalSeqs) {
        seed += 1013u;
        const double snr = roundTripDb(seq, seed);
        if (snr < worstLegal) {
            worstLegal = snr;
            worstSeq = seq;
        }
    }
    std::printf("legal sequences of length %d: %zu, worst round-trip %.2f dB (worst sequence:", kLength, legalSeqs.size(), worstLegal);
    for (int t : worstSeq) std::printf(" %d", t);
    std::printf(")\n");

    double worstIllegal = 1e9, bestIllegal = -1e9;
    for (const auto& seq : illegalSeqs) {
        const double snr = roundTripDb(seq, 99u);
        if (snr < worstIllegal) worstIllegal = snr;
        if (snr > bestIllegal) bestIllegal = snr;
    }
    std::printf("illegal sequences of length %d: %zu, round-trip range %.2f .. %.2f dB (reported only)\n",
                kLength, illegalSeqs.size(), worstIllegal, bestIllegal);

    const bool pass = worstLegal >= kMarkDb;
    std::printf("MARK block round trip (>= %.0f dB, legal sequences): %s\n", kMarkDb, pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
