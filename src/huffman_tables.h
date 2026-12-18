// Huffman code tables used by the encoder.
//
// Written from the ISO/IEC 11172-3 table layout. Every table listed here must
// also pass the decode proof in tests/test_bitstream.cpp (Media Foundation
// referee), otherwise it does not ship.
#pragma once

#include <cstdint>

namespace enki_mp3::detail {

struct HuffCode {
    uint8_t length;  // number of bits
    uint8_t code;    // code value, MSB first
};

// Big-values table 1: 2x2 pairs, magnitudes 0..1, no linbits.
// Index = x * 2 + y.
extern const HuffCode kTable1[4];

// Count1 table B: quadruples of magnitudes 0..1, fixed 4-bit code.
// Index = v<<3 | w<<2 | x<<1 | y (magnitudes), value = code for that index.
uint8_t count1TableBCode(int v, int w, int x, int y);

}  // namespace enki_mp3::detail
