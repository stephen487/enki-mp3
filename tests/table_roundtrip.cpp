// Round trip of the Huffman big_values tables through minimp3's own decoder.
//
// Each magnitude pair (x, y) is written with the generated code word
// (src/tables_generated.h), then the linbits extension for an escape (15), and
// the sign bit for each non-zero value, in the order the decoder reads them.
// minimp3's L3_huffman (the CC0 decoder, used here as a test referee only)
// decodes the bit string. The decoded values must equal minimp3's own
// dequantised value for the magnitude, bit for bit.
//
// Tables 16..23 share the table-16 code words with their own linbits, and 24..31
// share the table-24 code words, as in minimp3.
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/tables_generated.h"

namespace {

using enki_mp3::gen::Code;

struct BitSink {
    std::vector<uint8_t> bytes;
    int bits = 0;
    void putBit(int b) {
        if ((bits & 7) == 0) bytes.push_back(0);
        if (b) bytes.back() |= static_cast<uint8_t>(0x80 >> (bits & 7));
        bits++;
    }
    void put(uint32_t value, int len) {
        for (int i = len - 1; i >= 0; i--) putBit((value >> i) & 1);
    }
};

struct TableRef {
    int slot;            // minimp3 table number used for linbits (16..31 or plain)
    const Code* code;    // code words
    int dim;             // magnitude range of the code table
};

// Generated code tables used by the encoder.
const Code* codeFor(int slot, int& dim) {
    if (slot == 1) { dim = enki_mp3::gen::kHuff1Dim; return enki_mp3::gen::kHuff1; }
    if (slot == 2) { dim = enki_mp3::gen::kHuff2Dim; return enki_mp3::gen::kHuff2; }
    if (slot == 3) { dim = enki_mp3::gen::kHuff3Dim; return enki_mp3::gen::kHuff3; }
    if (slot == 5) { dim = enki_mp3::gen::kHuff5Dim; return enki_mp3::gen::kHuff5; }
    if (slot == 6) { dim = enki_mp3::gen::kHuff6Dim; return enki_mp3::gen::kHuff6; }
    if (slot == 7) { dim = enki_mp3::gen::kHuff7Dim; return enki_mp3::gen::kHuff7; }
    if (slot == 8) { dim = enki_mp3::gen::kHuff8Dim; return enki_mp3::gen::kHuff8; }
    if (slot == 9) { dim = enki_mp3::gen::kHuff9Dim; return enki_mp3::gen::kHuff9; }
    if (slot == 10) { dim = enki_mp3::gen::kHuff10Dim; return enki_mp3::gen::kHuff10; }
    if (slot == 11) { dim = enki_mp3::gen::kHuff11Dim; return enki_mp3::gen::kHuff11; }
    if (slot == 12) { dim = enki_mp3::gen::kHuff12Dim; return enki_mp3::gen::kHuff12; }
    if (slot == 13) { dim = enki_mp3::gen::kHuff13Dim; return enki_mp3::gen::kHuff13; }
    if (slot == 15) { dim = enki_mp3::gen::kHuff15Dim; return enki_mp3::gen::kHuff15; }
    if (slot >= 16 && slot <= 23) { dim = enki_mp3::gen::kHuff16Dim; return enki_mp3::gen::kHuff16; }
    if (slot >= 24 && slot <= 31) { dim = enki_mp3::gen::kHuff24Dim; return enki_mp3::gen::kHuff24; }
    dim = 0;
    return nullptr;
}

// Decodes one pair through minimp3's L3_huffman. Returns the two dequantised values.
void decodeWithMinimp3(int slot, const std::vector<uint8_t>& bytes, int totalBits, float out[2]) {
    static const uint8_t sfb[23] = {4, 4, 4, 4, 4, 4, 6, 6, 8, 8, 10, 12, 16, 20, 24, 28, 34, 42, 50, 54, 76, 158, 0};
    std::vector<uint8_t> buf(bytes);
    buf.resize(bytes.size() + 16, 0);
    bs_t bs;
    bs.buf = buf.data();
    bs.pos = 0;
    bs.limit = (int)(buf.size() * 8);  // minimp3: limit is bits of buffer; layer3gr_limit cuts the granule
    L3_gr_info_t gr;
    std::memset(&gr, 0, sizeof(gr));
    gr.sfbtab = sfb;
    gr.big_values = 1;             // one pair
    gr.table_select[0] = (uint8_t)slot;
    gr.region_count[0] = 1;
    gr.count1_table = 1;
    float scf[1] = {1.0f};
    float dst[576];
    std::memset(dst, 0, sizeof(dst));
    L3_huffman(dst, &bs, &gr, scf, totalBits);
    out[0] = dst[0];
    out[1] = dst[1];
}

}  // namespace

int main() {
    const int slots[] = {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 24,
                         17, 18, 19, 20, 21, 22, 23, 25, 26, 27, 28, 29, 30, 31};
    long cases = 0, pass = 0;
    int failedSlots = 0;
    for (int slot : slots) {
        int dim = 0;
        const Code* code = codeFor(slot, dim);
        const int lb = enki_mp3::gen::kLinbits[slot];
        // magnitudes to test along each axis: every table value, plus escape values
        // (15 + linbits range) when the table has linbits.
        std::vector<int> mags;
        for (int m = 0; m < dim && m < 15; m++) mags.push_back(m);
        if (lb > 0) {
            for (int v : {0, 1, (1 << lb) - 1, (1 << lb) / 2}) mags.push_back(15 + v);
        }
        int slotPass = 0, slotCases = 0;
        for (int mx : mags) {
            for (int my : mags) {
                // Only the table's own lsb range can be coded by the table itself.
                const int lx = mx >= 15 ? 15 : mx;
                const int ly = my >= 15 ? 15 : my;
                if (lx >= dim || ly >= dim) continue;
                if ((mx >= 15 && lb == 0) || (my >= 15 && lb == 0)) continue;
                for (int sx = 0; sx < ((mx) ? 2 : 1); sx++) {
                    for (int sy = 0; sy < ((my) ? 2 : 1); sy++) {
                        BitSink bs;
                        const Code c = code[lx * dim + ly];
                        bs.put(c.bits, c.len);
                        if (lx == 15) bs.put((uint32_t)(mx - 15), lb);
                        if (mx) bs.putBit(sx);
                        if (ly == 15) bs.put((uint32_t)(my - 15), lb);
                        if (my) bs.putBit(sy);

                        float got[2];
                        decodeWithMinimp3(slot, bs.bytes, bs.bits, got);
                        // Expected = minimp3's own dequantiser L3_pow_43 (exact same float path).
                        float ex = mx ? (sx ? -1.f : 1.f) * L3_pow_43(mx) : 0.f;
                        float ey = my ? (sy ? -1.f : 1.f) * L3_pow_43(my) : 0.f;
                        const bool okx = got[0] == ex;
                        const bool oky = got[1] == ey;
                        cases++;
                        slotCases++;
                        if (okx && oky) { pass++; slotPass++; }
                        else if (slotPass == slotCases - 1) {
                            std::printf("  slot %2d mags (%d,%d) signs (%d,%d): got (%g,%g) want (%g,%g)\n",
                                        slot, mx, my, sx, sy, got[0], got[1], ex, ey);
                        }
                    }
                }
            }
        }
        if (slotPass != slotCases) failedSlots++;
        std::printf("table %2d (dim %2d, linbits %2d): %4d / %4d pairs round-trip\n", slot, dim, lb, slotPass, slotCases);
    }
    std::printf("TOTAL %ld / %ld pairs round-trip through minimp3 L3_huffman\n", pass, cases);
    return (pass == cases) ? 0 : 1;
}
