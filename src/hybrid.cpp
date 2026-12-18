#include "hybrid.h"

#include <cmath>

namespace enki_mp3::detail {
namespace {

constexpr double kPi = 3.14159265358979323846;

// ISO/IEC 11172-3 anti-alias coefficients c_i. cs = 1/sqrt(1+c^2), ca = c/sqrt(1+c^2).
constexpr double kAaC[8] = {-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037};

struct AaTable {
    float cs[8];
    float ca[8];
    AaTable() {
        for (int i = 0; i < 8; i++) {
            const double root = std::sqrt(1.0 + kAaC[i] * kAaC[i]);
            // Sign convention of the decoder's butterfly (minimp3 g_aa[1] = -c/sqrt(1+c^2)).
            cs[i] = static_cast<float>(1.0 / root);
            ca[i] = static_cast<float>(-kAaC[i] / root);
        }
    }
};

const AaTable& aaTable() {
    static const AaTable table;
    return table;
}

}  // namespace

void frequencyInversionEncode(float* subbandTime) {
    for (int sb = 1; sb < 32; sb += 2) {
        for (int t = 1; t < 18; t += 2) {
            subbandTime[sb * 18 + t] = -subbandTime[sb * 18 + t];
        }
    }
}

namespace {

// ISO/IEC 11172-3 long-block windows (36 points) for block types 0, 1 and 3.
void longWindow(int blockType, double w[36]) {
    for (int n = 0; n < 36; n++) {
        if (blockType == kBlockNormal) {
            w[n] = std::sin(kPi / 36.0 * (n + 0.5));
        } else if (blockType == kBlockStart) {
            if (n < 18) w[n] = std::sin(kPi / 36.0 * (n + 0.5));
            else if (n < 24) w[n] = 1.0;
            else if (n < 30) w[n] = std::sin(kPi / 12.0 * (n - 18 + 0.5));
            else w[n] = 0.0;
        } else {  // stop
            if (n < 6) w[n] = 0.0;
            else if (n < 12) w[n] = std::sin(kPi / 12.0 * (n - 6 + 0.5));
            else if (n < 18) w[n] = 1.0;
            else w[n] = std::sin(kPi / 36.0 * (n + 0.5));
        }
    }
}

}  // namespace

void mdctLong36(const float in[36], float out[18]) { mdctBlock36(in, out, kBlockNormal); }

void mdctBlock36(const float in[36], float out[18], int blockType) {
    if (blockType == kBlockShort) {
        // Three 12-point MDCTs, window j starting at sample 6 + 6j. Scale N/4 = 3.
        for (int j = 0; j < 3; j++) {
            for (int k = 0; k < 6; k++) {
                double acc = 0.0;
                for (int n = 0; n < 12; n++) {
                    const double w = std::sin(kPi / 12.0 * (n + 0.5));
                    acc += w * in[6 + 6 * j + n] * std::cos(kPi / 24.0 * (2 * n + 1 + 6) * (2 * k + 1));
                }
                out[3 * k + j] = static_cast<float>(acc / 3.0);
            }
        }
        return;
    }
    double w[36];
    longWindow(blockType, w);
    // Scale N/4 = 9 (the decoder IMDCT returns 9x the kernel; measured against minimp3).
    for (int k = 0; k < 18; k++) {
        double acc = 0.0;
        for (int n = 0; n < 36; n++) {
            acc += w[n] * in[n] * std::cos(kPi / 72.0 * (2 * n + 1 + 18) * (2 * k + 1));
        }
        out[k] = static_cast<float>(acc / 9.0);
    }
}

bool blockSuccessionLegal(int previous, int next) {
    switch (previous) {
        case kBlockNormal: return next == kBlockNormal || next == kBlockStart;
        case kBlockStart: return next == kBlockShort;
        case kBlockShort: return next == kBlockShort || next == kBlockStop;
        case kBlockStop: return next == kBlockNormal || next == kBlockStart;
        default: return false;
    }
}

void antialiasEncode(float* lines) {
    // Decoder: u' = u*cs - d*ca, d' = u*ca + d*cs, with u = upper subband line i, d = lower subband line 17-i.
    // Inverse rotation: u = u'*cs + d'*ca, d = -u'*ca + d'*cs.
    const AaTable& t = aaTable();
    for (int sb = 0; sb < 31; sb++) {
        float* upper = lines + (sb + 1) * 18;
        float* lower = lines + sb * 18;
        for (int i = 0; i < 8; i++) {
            const float u = upper[i];
            const float d = lower[17 - i];
            upper[i] = u * t.cs[i] + d * t.ca[i];
            lower[17 - i] = -u * t.ca[i] + d * t.cs[i];
        }
    }
}

}  // namespace enki_mp3::detail
