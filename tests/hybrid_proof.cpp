// Proof of the encoder hybrid stage against minimp3's decoder stages (CC0 referee, test only).
//
// Decoder chain used as referee (minimp3 L3_decode, after dequantisation):
//   L3_antialias(grbuf, 31) -> L3_imdct_gr(grbuf, overlap, long, 32) -> L3_change_sign(grbuf)
// Encoder chain under test: frequencyInversionEncode -> mdctLong36 with overlap -> antialiasEncode.
// With TDAC, the decoder output of granule g+1 must equal the subband time samples of granule g.
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/hybrid.h"

int main() {
    const int granules = 12;
    std::vector<std::vector<float>> sub(granules, std::vector<float>(576));
    unsigned seed = 7u;
    for (auto& g : sub)
        for (auto& v : g) {
            seed = seed * 1664525u + 1013904223u;
            v = (static_cast<float>(seed >> 8) / 16777216.0f) - 0.5f;
        }

    // Encoder: subband time samples (granule-wise) -> lines.
    std::vector<std::vector<float>> lines(granules, std::vector<float>(576));
    std::vector<float> prevTime(576, 0.0f);  // previous granule, in the time domain after frequency inversion
    for (int g = 0; g < granules; g++) {
        std::vector<float> t = sub[g];
        enki_mp3::detail::frequencyInversionEncode(t.data());
        for (int sb = 0; sb < 32; sb++) {
            float in36[36];
            for (int n = 0; n < 18; n++) in36[n] = prevTime[sb * 18 + n];
            for (int n = 0; n < 18; n++) in36[18 + n] = t[sb * 18 + n];
            enki_mp3::detail::mdctLong36(in36, &lines[g][sb * 18]);
        }
        enki_mp3::detail::antialiasEncode(lines[g].data());
        prevTime = t;
    }

    // Decoder referee: minimp3 stages, overlap state per channel.
    float overlap[9 * 32];
    std::memset(overlap, 0, sizeof(overlap));
    std::vector<std::vector<float>> decoded(granules, std::vector<float>(576));
    for (int g = 0; g < granules; g++) {
        float grbuf[576];
        std::memcpy(grbuf, lines[g].data(), sizeof(grbuf));
        L3_antialias(grbuf, 31);
        L3_imdct_gr(grbuf, overlap, 0, 32);
        L3_change_sign(grbuf);
        std::memcpy(decoded[g].data(), grbuf, sizeof(grbuf));
    }

    // Compare decoded[g+1] with sub[g] (one granule of delay). The mark is on the raw
    // output (no gain fit, so a sign or scale error cannot hide); the fitted gain is reported only.
    double num = 0, den = 0, sn = 0, sd = 0;
    for (int g = 0; g + 1 < granules; g++) {
        for (int i = 0; i < 576; i++) {
            const double a = sub[g][i];
            const double b = decoded[g + 1][i];
            num += (a - b) * (a - b);
            den += a * a;
            sn += a * b;
            sd += a * a;
        }
    }
    const double snr = 10.0 * std::log10(den / num);
    std::printf("hybrid round trip: SNR %.2f dB with no gain fit (fitted gain %.9f, reported only)\n",
                snr, sn / sd);
    // Pre-registered mark for this stage: SNR >= 90 dB with no gain fit.
    const bool pass = snr >= 90.0;
    std::printf("hybrid round trip mark (>= 90 dB, no gain fit): %s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
