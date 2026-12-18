// Polyphase reconstruction proof: analysis (src/polyphase.cpp) -> minimp3 synthesis
// (CC0, test referee only). No quantisation, no hybrid stage. White noise and a 1 kHz
// sine, aligned by the best delay found in the output. Pre-registered mark: SNR >= 60 dB.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "third_party/minimp3/minimp3.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "polyphase.h"

using namespace enki_mp3::detail;

namespace {

// Runs analysis then minimp3 synthesis. Returns the decoder output (float, full scale 1.0).
std::vector<double> roundTrip(const std::vector<double>& x, double& analysisScaleOut) {
    (void)analysisScaleOut;
    const std::size_t blocks = x.size() / 32;             // 32-sample slots
    const std::size_t granules = (blocks + 17) / 18;       // whole granules, zero-padded
    std::vector<double> padded(granules * 18 * 32, 0.0);
    std::copy(x.begin(), x.end(), padded.begin());

    PolyphaseAnalysis ana;
    std::vector<float> sub(granules * 18 * 32);  // sub[slot * 32 + k]
    for (std::size_t t = 0; t < granules * 18; ++t) {
        double out[32];
        ana.process(&padded[t * 32], out);
        for (int k = 0; k < 32; ++k) sub[t * 32 + k] = static_cast<float>(out[k]);
    }

    float qmf[15 * 64];
    std::memset(qmf, 0, sizeof(qmf));
    std::vector<double> y;
    y.reserve(granules * 576);
    for (std::size_t g = 0; g < granules; ++g) {
        float grbuf[576];
        for (int k = 0; k < 32; ++k) {
            for (int s = 0; s < 18; ++s) grbuf[k * 18 + s] = sub[(g * 18 + s) * 32 + k];
        }
        float lins[(15 + 18) * 64];
        float pcm[576];
        std::memset(pcm, 0, sizeof(pcm));
        mp3d_synth_granule(qmf, grbuf, 18, 1, pcm, lins);
        for (int n = 0; n < 576; ++n) y.push_back(static_cast<double>(pcm[n]));
    }
    return y;
}

// Best delay d (output index = input index + d), searched over 0..1199, scored by SNR
// over the input span that the delayed output covers (200-sample guard at each end).
// Returns the SNR at the best delay with no gain fit, and the least-squares gain there.
double bestSnr(const std::vector<double>& x, const std::vector<double>& y, int& bestDelay, double& gainFit) {
    double bestSnrDb = -1e9;
    bestDelay = 0;
    for (int d = 0; d < 1200; ++d) {
        const std::size_t end = std::min(x.size(), y.size() - static_cast<std::size_t>(d));
        if (end <= 400) continue;
        double err = 0.0, sig = 0.0;
        for (std::size_t i = 200; i + 200 < end; ++i) {
            const double e = x[i] - y[i + d];
            err += e * e;
            sig += x[i] * x[i];
        }
        const double snr = 10.0 * std::log10(sig / err);
        if (snr > bestSnrDb) {
            bestSnrDb = snr;
            bestDelay = d;
        }
    }
    const std::size_t end = std::min(x.size(), y.size() - static_cast<std::size_t>(bestDelay));
    double sxy = 0, syy = 0;
    for (std::size_t i = 200; i + 200 < end; ++i) {
        sxy += x[i] * y[i + bestDelay];
        syy += y[i + bestDelay] * y[i + bestDelay];
    }
    gainFit = sxy / syy;
    return bestSnrDb;
}

}  // namespace

int main() {
    const std::size_t n = 576 * 100;
    std::vector<double> noise(n), sine(n);
    std::mt19937 rng(2026);
    std::uniform_real_distribution<double> u(-0.5, 0.5);
    for (std::size_t i = 0; i < n; ++i) noise[i] = u(rng);
    for (std::size_t i = 0; i < n; ++i) sine[i] = 0.5 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / 44100.0);

    int red = 0;
    // Delay from white noise (a 1 kHz sine repeats every 44.1 samples, so its best delay is
    // ambiguous by multiples of 441). The same delay is then applied to both signals.
    double dummy = 0;
    std::vector<double> yNoise = roundTrip(noise, dummy);
    int delay = 0;
    double gainNoise = 0;
    const double snrNoise = bestSnr(noise, yNoise, delay, gainNoise);
    std::printf("white noise : delay %d samples, SNR %.2f dB (no gain fit), gain fit %.9f\n",
                delay, snrNoise, gainNoise);
    if (snrNoise < 60.0) ++red;

    std::vector<double> ySine = roundTrip(sine, dummy);
    const std::size_t end = std::min(sine.size(), ySine.size() - static_cast<std::size_t>(delay));
    double err = 0.0, sig = 0.0, sxy = 0.0, syy = 0.0;
    for (std::size_t i = 200; i + 200 < end; ++i) {
        const double e = sine[i] - ySine[i + delay];
        err += e * e;
        sig += sine[i] * sine[i];
        sxy += sine[i] * ySine[i + delay];
        syy += ySine[i + delay] * ySine[i + delay];
    }
    const double snrSine = 10.0 * std::log10(sig / err);
    std::printf("1 kHz sine  : delay %d samples, SNR %.2f dB (no gain fit), gain fit %.9f\n",
                delay, snrSine, sxy / syy);
    if (snrSine < 60.0) ++red;
    const int reds = red;
    red = reds;
    std::printf("%s polyphase_proof (mark SNR >= 60 dB), %d signals below\n", red ? "RED" : "GREEN", red);
    return red ? 1 : 0;
}
