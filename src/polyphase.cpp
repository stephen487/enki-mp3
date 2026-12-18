#include "polyphase.h"

#include <cmath>

#include "window_generated.h"

namespace enki_mp3::detail {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Analysis window C[i] = kWindowD[i] * kAnalysisScale. kAnalysisScale = 1/64 makes
// analysis -> minimp3 synthesis return the input at unity gain (measured in
// tests/polyphase_proof.cpp: gain 64 * scale; minimp3 float units are twice the stored ISO table).
constexpr double kAnalysisScale = 1.0 / 64.0;
}  // namespace

PolyphaseAnalysis::PolyphaseAnalysis() {
    for (int i = 0; i < 512; ++i) c_[i] = gen::kWindowD[i] * kAnalysisScale;
    for (int k = 0; k < 32; ++k) {
        for (int i = 0; i < 64; ++i) {
            m_[k][i] = std::cos((2 * k + 1) * (i - 16) * kPi / 64.0);
        }
    }
}

void PolyphaseAnalysis::reset() { x_.fill(0.0); }

void PolyphaseAnalysis::process(const double in[32], double out[32]) {
    // Shift the history by 32 and insert the new block, newest sample at x_[0].
    for (int i = 511; i >= 32; --i) x_[i] = x_[i - 32];
    for (int i = 0; i < 32; ++i) x_[i] = in[31 - i];

    // Z[i] = C[i] X[i]; Y[i] = sum_j Z[i + 64 j]; S[k] = sum_i M[k][i] Y[i].
    double y[64];
    for (int i = 0; i < 64; ++i) {
        double acc = 0.0;
        for (int j = 0; j < 8; ++j) acc += c_[i + 64 * j] * x_[i + 64 * j];
        y[i] = acc;
    }
    for (int k = 0; k < 32; ++k) {
        double acc = 0.0;
        for (int i = 0; i < 64; ++i) acc += m_[k][i] * y[i];
        out[k] = acc;
    }
}

}  // namespace enki_mp3::detail
