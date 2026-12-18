#include "huffman_tables.h"

namespace enki_mp3::detail {

// Index = x*2 + y.  (0,0)=1, (0,1)=001, (1,0)=01, (1,1)=000.
const HuffCode kTable1[4] = {
    {1, 1},  // (0,0)
    {3, 1},  // (0,1)
    {2, 1},  // (1,0)
    {3, 0},  // (1,1)
};

uint8_t count1TableBCode(int v, int w, int x, int y) {
    // Table B is a fixed 4-bit code; the code is the bitwise complement of
    // the magnitude pattern (all-zero quadruple -> 1111).
    const int bits = (v << 3) | (w << 2) | (x << 1) | y;
    return static_cast<uint8_t>((~bits) & 0x0F);
}

}  // namespace enki_mp3::detail
