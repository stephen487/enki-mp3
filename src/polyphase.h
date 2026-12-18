// MPEG-1 polyphase analysis filterbank: 32 subbands, 512-tap prototype window.
// Structure from ISO/IEC 11172-3 Annex C (own implementation); the window values are
// the standard constants in window_generated.h, measured through minimp3's synthesis.
#pragma once

#include <array>

namespace enki_mp3::detail {

class PolyphaseAnalysis {
public:
    PolyphaseAnalysis();

    // Consumes 32 new input samples (oldest first) and writes 32 subband samples.
    void process(const double in[32], double out[32]);

    // Clears the 512-sample input history.
    void reset();

private:
    std::array<double, 512> x_{};  // x_[0] newest
    std::array<double, 512> c_{};  // analysis window C[i]
    std::array<std::array<double, 64>, 32> m_{};  // cosine matrix M[k][i]
};

}  // namespace enki_mp3::detail
