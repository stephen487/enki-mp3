// Quantiser for one granule/channel of long-block spectra.
//
// Dequantisation (decoder side, ISO/IEC 11172-3):
//   xr = sign(q) * |q|^(4/3) * 2^((gg - 210) / 4) * 2^(-sf / 2)     (scalefac_scale 0)
// The encoder inverts it: |q| = nint((|xr| / step)^(3/4) + 0.4054) (own rounding rule).
//
// Search (own design, documented in README):
//   outer loop, per gain: raise the scalefactor of every band whose quantisation
//     noise exceeds its allowed noise, until none does or sf reaches 15;
//   rate loop, binary search: the largest global gain whose bits (scalefactors +
//     Huffman) fit the budget.
#pragma once

#include <cstdint>

#include "layer3_frame.h"

namespace enki_mp3::detail {

struct QuantResult {
    GranuleSpec spec;     // gain, scalefactors, quantised lines
    int bits = 0;         // part2 + part3 bits of this granule/channel
    bool withinBudget = false;
    int bandsOverNoise = 0;  // bands still above allowed noise after the outer loop
    bool scalefactorsHeld = false;  // true when the fallback (scalefactors at 0) was used
};

// xr: 576 spectral values. allowedNoise: per band (22 entries), in xr^2 units.
// budgetBits: maximum part2_3 length. Returns false if no gain produces a codable
// spectrum at all; otherwise `out` holds the best result (withinBudget tells if the
// budget held).
// blockType 0 (long, 22 bands) or 2 (short, 39 bands in bitstream order): sfbWidths and allowedNoise
// follow sfbWidthsFor(rate, blockType) and the band count of bandCountFor(blockType).
bool quantiseGranule(const float* xr, const uint8_t* sfbWidths, const double* allowedNoise,
                     int budgetBits, QuantResult& out, int blockType = 0);

// Test hook: false = never use scalefactors (the held-at-zero path only).
void setScalefactorsEnabledForTesting(bool on);

// Quantised magnitudes are limited by the largest linbits table (8206).
constexpr int kMaxQuantMagnitude = 8206;

}  // namespace enki_mp3::detail
