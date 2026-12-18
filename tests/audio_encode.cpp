// Audio test driver: generates a test signal in code (no samples), encodes it with the
// real encoder path, writes the mp3 and the exact input as raw float32 (interleaved).
//
// Usage: audio_encode <out.mp3> <in.f32> <kind> <rate> <channels> <kbps> <seconds> [amplitude]
//   kind: sine (1 kHz) | sweep (20 Hz..20 kHz log) | pink | noise (white) | fullscale (1 kHz, 0 dBFS square)
//         | corr (stereo, right = 0.8 left + 0.002 noise: mid/side territory)
#define _USE_MATH_DEFINES
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "enki_mp3.h"
#include "frame_writer.h"
#include "quantiser.h"
#include "huffman_writer.h"

int main(int argc, char** argv) {
    if (argc < 8) {
        std::fprintf(stderr, "usage: audio_encode out.mp3 in.f32 kind rate channels kbps seconds [amplitude]\n");
        return 1;
    }
    const std::string kind = argv[3];
    const int rate = std::atoi(argv[4]);
    const int ch = std::atoi(argv[5]);
    const int kbps = std::atoi(argv[6]);
    const double seconds = std::atof(argv[7]);
    const double amp = argc > 8 ? std::atof(argv[8]) : 0.5;
    const std::size_t n = static_cast<std::size_t>(seconds * rate);

    std::vector<float> pcm(n * static_cast<std::size_t>(ch));
    std::mt19937 rng(20261217u);
    std::uniform_real_distribution<double> u(-1.0, 1.0);

    // Pink noise: Paul Kellet's filter (test signal only, not used by the encoder).
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    double corrLeft_ = 0.0;
    const bool q16 = std::getenv("MP3_Q16") != nullptr;
    for (std::size_t i = 0; i < n; ++i) {
        for (int c = 0; c < ch; ++c) {
            double v = 0.0;
            if (kind == "sine") {
                v = amp * std::sin(2.0 * M_PI * 1000.0 * static_cast<double>(i) / rate);
            } else if (kind == "fullscale") {
                v = (std::sin(2.0 * M_PI * 1000.0 * static_cast<double>(i) / rate) >= 0.0) ? 1.0 : -1.0;
            } else if (kind == "sweep") {
                const double t = static_cast<double>(i) / rate;
                const double f0 = 20.0, f1 = 20000.0, T = seconds;
                const double k = std::log(f1 / f0) / T;
                const double phase = 2.0 * M_PI * f0 * (std::exp(k * t) - 1.0) / k;
                v = amp * std::sin(phase);
            } else if (kind == "corr") {
                // Strongly correlated stereo: right = 0.8 * left + a small independent part (0.002 full scale).
                // Left is a 1 kHz tone with a 440 Hz tone; the independent part is white noise.
                const double t = static_cast<double>(i) / rate;
                const double left = amp * (std::sin(2.0 * M_PI * 1000.0 * t) + 0.5 * std::sin(2.0 * M_PI * 440.0 * t));
                if (c == 0) {
                    v = left;
                    corrLeft_ = left;
                } else {
                    v = 0.8 * corrLeft_ + 0.002 * u(rng);
                }
            } else if (kind == "click") {
                // Click train: one-sample impulses every 0.25 s (pre-echo probe).
                const std::size_t period = static_cast<std::size_t>(0.25 * rate);
                v = (i > 0 && i % period == 0) ? amp : 0.0;
            } else if (kind == "band") {
                // Synthetic band mix, generated in code: decaying noise bursts every 0.5 s (drums),
                // plus three harmonic tones (220, 330, 440 Hz, 3 harmonics each) with 5.5 Hz vibrato.
                const double t = static_cast<double>(i) / rate;
                const double dt = std::fmod(t, 0.5);
                const double drum = 0.25 * std::exp(-dt / 0.03) * u(rng);
                double tones = 0.0;
                const double base[3] = {220.0, 330.0, 440.0};
                for (int j = 0; j < 3; ++j) {
                    const double f = base[j];
                    const double phi = 2.0 * M_PI * f * t + 0.5 * std::sin(2.0 * M_PI * 5.5 * t);
                    for (int h = 1; h <= 3; ++h) tones += (0.06 / h) * std::sin(h * phi);
                }
                v = drum + tones;
            } else if (kind == "noise") {
                v = amp * u(rng);
            } else if (kind == "pink") {
                const double w = u(rng);
                b0 = 0.99886 * b0 + w * 0.0555179;
                b1 = 0.99332 * b1 + w * 0.0750759;
                b2 = 0.96900 * b2 + w * 0.1538520;
                b3 = 0.86650 * b3 + w * 0.3104856;
                b4 = 0.55000 * b4 + w * 0.5329522;
                b5 = -0.7616 * b5 - w * 0.0168980;
                const double p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
                b6 = w * 0.115926;
                v = amp * 0.11 * p;
            } else {
                std::fprintf(stderr, "unknown kind %s\n", kind.c_str());
                return 1;
            }
            if (v > 1.0) v = 1.0;
            if (v < -1.0) v = -1.0;
            if (q16) {
                // Round 5: snap to the 16-bit grid (int16 = round(v * 32768), clamped) so the same values feed Windows' MFT.
                long q = std::lround(v * 32768.0);
                if (q > 32767) q = 32767;
                if (q < -32768) q = -32768;
                v = static_cast<double>(q) / 32768.0;
            }
            pcm[i * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] = static_cast<float>(v);
        }
    }

    {
        std::FILE* f = std::fopen(argv[2], "wb");
        if (!f) return 2;
        std::fwrite(pcm.data(), sizeof(float), pcm.size(), f);
        std::fclose(f);
    }

    enki_mp3::detail::setAudioEnabledForTesting(true);
    if (const char* bm = std::getenv("MP3_BLOCKMODE")) {
        enki_mp3::detail::setBlockModeForTesting(std::atoi(bm));  // 0 long only (the encoder default), 1 attack detection, 2 all short
    }
    if (const char* zl = std::getenv("MP3_ZERO")) {  // "lo,hi": zero those quantised lines in every granule (step 3)
        int lo = 0, hi = 0;
        if (std::sscanf(zl, "%d,%d", &lo, &hi) == 2) enki_mp3::detail::setZeroLinesForTesting(lo, hi);
    }
    if (const char* sd = std::getenv("MP3_SPECDUMP")) {
        enki_mp3::detail::setSpecDumpForTesting(sd);  // writes every granule's quantised lines to this path
    }
    if (const char* lp = std::getenv("MP3_LOWPASS")) {
        enki_mp3::detail::setLowpassForTesting(std::atoi(lp));  // cutoff in Hz; 0 = none; unset = default table
    }
    if (const char* th = std::getenv("MP3_THRESH")) {
        enki_mp3::detail::setThresholdModelForTesting(std::atoi(th));  // 1 psychoacoustic (default), 0 fixed 20 dB
    }
    if (const char* c1 = std::getenv("MP3_COUNT1")) {
        enki_mp3::detail::setCount1ForTesting(std::atoi(c1));  // 1 = table B, 0 = table A
    }
    if (const char* ex = std::getenv("MP3_EXCL_SLOT")) {
        enki_mp3::detail::setExcludedTableForTesting(std::atoi(ex));  // never choose this table slot
    }
    if (const char* sf = std::getenv("MP3_NOSF")) {
        enki_mp3::detail::setScalefactorsEnabledForTesting(std::atoi(sf) == 0);  // MP3_NOSF=1: no scalefactors
    }
    if (const char* ms = std::getenv("MP3_MIDSIDE")) {
        enki_mp3::detail::setMidSidePolicyForTesting(std::atoi(ms));  // 1 force, -1 never, 0 auto
    }
    enki_mp3::Encoder enc(rate, ch, kbps);
    if (!enc.valid()) {
        std::fprintf(stderr, "unsupported configuration\n");
        return 3;
    }
    enc.encode(pcm.data(), n);
    const std::vector<uint8_t> mp3 = enc.flush();
    std::FILE* g = std::fopen(argv[1], "wb");
    if (!g) return 4;
    std::fwrite(mp3.data(), 1, mp3.size(), g);
    std::fclose(g);
    std::printf("encoded %zu bytes, %zu samples per channel, %s %d Hz %d ch %d kbps\n", mp3.size(), n, kind.c_str(), rate, ch, kbps);
    return 0;
}
