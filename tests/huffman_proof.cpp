// Huffman big_values + count1 writer proof.
//
// Random quantised granules (and hand-picked edge cases) are written by
// src/huffman_writer.cpp, then decoded by minimp3's L3_huffman (CC0 decoder,
// used here as a test referee only). The decoder is driven with the side
// information our writer produced: big_values, region0/region1 counts, the
// table per region, count1 table A or B, and part2_3_length as the bit limit.
// Every one of the 576 decoded lines must equal the expected value exactly:
// sign * L3_pow_43(|q|) for every line (scale factors 1.0).
//
// Coverage: 44.1 kHz and 48 kHz band tables, all table slots the writer can
// choose (1..31 incl. linbits), magnitudes 0..8206, count1 A and B.
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include "bit_writer.h"
#include "huffman_writer.h"
#include "tables_generated.h"

using namespace enki_mp3::detail;

namespace {

int failures = 0;
long granulesRun = 0, granulesPass = 0;
long slotUse[32] = {};
long count1Use[2] = {};

void decodeAndCheck(const int* q, const uint8_t* sfb, const char* label) {
    BitWriter bw;
    HuffPlan plan;
    if (!writeHuffmanGranule(bw, q, sfb, plan)) {
        std::printf("FAIL %s: writer refused a codable granule\n", label);
        ++failures;
        return;
    }
    ++granulesRun;
    for (int r = 0; r < 3; ++r) slotUse[plan.tableSelect[r]]++;
    count1Use[plan.count1Table]++;

    // Byte buffer for minimp3, zero-padded past the granule.
    std::vector<uint8_t> buf(bw.bytes());
    buf.resize(buf.size() + 16, 0);
    bs_t bs;
    bs.buf = buf.data();
    bs.pos = 0;
    bs.limit = static_cast<int>(buf.size() * 8);

    L3_gr_info_t gr;
    std::memset(&gr, 0, sizeof(gr));
    gr.sfbtab = sfb;
    gr.big_values = static_cast<uint16_t>(plan.bigValues);
    gr.table_select[0] = static_cast<uint8_t>(plan.tableSelect[0]);
    gr.table_select[1] = static_cast<uint8_t>(plan.tableSelect[1]);
    gr.table_select[2] = static_cast<uint8_t>(plan.tableSelect[2]);
    gr.region_count[0] = static_cast<uint8_t>(plan.region0Count);
    gr.region_count[1] = static_cast<uint8_t>(plan.region1Count);
    gr.region_count[2] = 255;
    gr.count1_table = static_cast<uint8_t>(plan.count1Table);

    float scf[32];
    for (float& s : scf) s = 1.0f;
    float dst[576];
    std::memset(dst, 0, sizeof(dst));
    L3_huffman(dst, &bs, &gr, scf, plan.bits);

    int bad = -1;
    for (int k = 0; k < 576 && bad < 0; ++k) {
        const int a = q[k] < 0 ? -q[k] : q[k];
        const float want = a ? (q[k] < 0 ? -1.f : 1.f) * L3_pow_43(a) : 0.f;
        if (dst[k] != want) bad = k;
    }
    if (bad >= 0) {
        std::printf("FAIL %s: line %d q=%d got %g want %g (bigValues %d, tables %d/%d/%d, count1 %s, bits %d)\n",
                    label, bad, q[bad], dst[bad],
                    q[bad] ? (q[bad] < 0 ? -1.0 : 1.0) * L3_pow_43(std::abs(q[bad])) : 0.0,
                    plan.bigValues, plan.tableSelect[0], plan.tableSelect[1], plan.tableSelect[2],
                    plan.count1Table ? "B" : "A", plan.bits);
        ++failures;
        return;
    }
    ++granulesPass;
}

// Magnitude distribution: mostly small, with a tail that reaches the escape range.
int randomMagnitude(std::mt19937& rng, int lineIndex) {
    std::uniform_real_distribution<double> u(0.0, 1.0);
    // Higher lines are sparser, as in real spectra.
    const double pZero = 0.25 + 0.65 * (lineIndex / 576.0);
    if (u(rng) < pZero) return 0;
    const double r = u(rng);
    if (r < 0.55) return 1;
    if (r < 0.80) return 2 + static_cast<int>(u(rng) * 3);
    if (r < 0.93) return 5 + static_cast<int>(u(rng) * 11);
    if (r < 0.99) return 16 + static_cast<int>(u(rng) * 300);
    return 316 + static_cast<int>(u(rng) * (8206 - 316 + 1));
}

}  // namespace

int main() {
    const uint8_t* sfbTables[2] = {enki_mp3::gen::kSfbLong44100, enki_mp3::gen::kSfbLong48000};
    const char* sfbNames[2] = {"44.1k", "48k"};

    // Edge cases (fixed).
    for (int t = 0; t < 2; ++t) {
        int q[576];
        std::memset(q, 0, sizeof(q));
        decodeAndCheck(q, sfbTables[t], "all zero");
        std::memset(q, 0, sizeof(q));
        q[575] = -1;
        decodeAndCheck(q, sfbTables[t], "single one at line 575");
        std::memset(q, 0, sizeof(q));
        q[0] = 8206;
        q[1] = -8206;
        decodeAndCheck(q, sfbTables[t], "max magnitude pair at line 0");
        std::memset(q, 0, sizeof(q));
        for (int k = 0; k < 576; ++k) q[k] = (k % 3 == 0) ? 1 : ((k % 5 == 0) ? -1 : 0);
        decodeAndCheck(q, sfbTables[t], "ones and zeros, count1 only region");
        std::memset(q, 0, sizeof(q));
        for (int k = 0; k < 576; ++k) q[k] = 15 + (k % 7) - 3;
        decodeAndCheck(q, sfbTables[t], "values straddling the escape");
        std::printf("edge cases done for %s\n", sfbNames[t]);
    }

    // Random granules: a fixed seed for each rate, 3000 granules each.
    for (int t = 0; t < 2; ++t) {
        std::mt19937 rng(12345u + static_cast<unsigned>(t));
        for (int n = 0; n < 3000; ++n) {
            int q[576];
            for (int k = 0; k < 576; ++k) {
                int m = randomMagnitude(rng, k);
                if (m && (rng() & 1u)) m = -m;
                q[k] = m;
            }
            // Occasionally clear the top bands or a random block, to vary the last big line.
            if (n % 5 == 0) {
                const int cut = static_cast<int>(rng() % 576);
                for (int k = cut; k < 576; ++k) if (q[k] > 1 || q[k] < -1) q[k] = (q[k] > 0) ? 1 : -1;
            }
            decodeAndCheck(q, sfbTables[t], sfbNames[t]);
        }
        std::printf("random granules done for %s\n", sfbNames[t]);
    }

    std::printf("granules decoded and matched: %ld / %ld\n", granulesPass, granulesRun);
    std::printf("count1 table A granules: %ld, table B granules: %ld\n", count1Use[0], count1Use[1]);
    int slotsUsed = 0;
    for (int s = 0; s < 32; ++s) if (slotUse[s]) ++slotsUsed;
    std::printf("table slots used by regions: %d distinct\n", slotsUsed);
    std::printf("%s huffman_proof (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
