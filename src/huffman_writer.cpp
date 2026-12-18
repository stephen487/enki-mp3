#include "huffman_writer.h"

#include <cstdlib>

#include "frame_writer.h"
#include "tables_generated.h"

namespace enki_mp3::detail {
namespace {

using gen::Code;

// Big-values table slots usable by the encoder. Slot 0 (empty region) is not
// used: an all-zero region is coded with table 1, whose (0,0) code costs 1 bit.
constexpr int kSlots[] = {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15,
                          16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
constexpr int kNumSlots = sizeof(kSlots) / sizeof(kSlots[0]);

const Code* codeFor(int slot, int& dim, int& linbits) {
    linbits = gen::kLinbits[slot];
    switch (slot) {
        case 1:  dim = gen::kHuff1Dim;  return gen::kHuff1;
        case 2:  dim = gen::kHuff2Dim;  return gen::kHuff2;
        case 3:  dim = gen::kHuff3Dim;  return gen::kHuff3;
        case 5:  dim = gen::kHuff5Dim;  return gen::kHuff5;
        case 6:  dim = gen::kHuff6Dim;  return gen::kHuff6;
        case 7:  dim = gen::kHuff7Dim;  return gen::kHuff7;
        case 8:  dim = gen::kHuff8Dim;  return gen::kHuff8;
        case 9:  dim = gen::kHuff9Dim;  return gen::kHuff9;
        case 10: dim = gen::kHuff10Dim; return gen::kHuff10;
        case 11: dim = gen::kHuff11Dim; return gen::kHuff11;
        case 12: dim = gen::kHuff12Dim; return gen::kHuff12;
        case 13: dim = gen::kHuff13Dim; return gen::kHuff13;
        case 15: dim = gen::kHuff15Dim; return gen::kHuff15;
        default: break;
    }
    if (slot >= 16 && slot <= 23) {
        dim = gen::kHuff16Dim;
        return gen::kHuff16;
    }
    if (slot >= 24 && slot <= 31) {
        dim = gen::kHuff24Dim;
        return gen::kHuff24;
    }
    dim = 0;
    return nullptr;
}

// Cost in bits of coding the pair (x, y) of magnitudes with `slot`, including
// linbits and sign bits. Returns -1 if the table cannot carry the pair.
int pairCost(int slot, int ax, int ay) {
    int dim = 0, lb = 0;
    const Code* code = codeFor(slot, dim, lb);
    // Without linbits a magnitude must index the table directly. With linbits,
    // 0..14 are direct and 15..(15 + 2^lb - 1) use the escape.
    const int maxMag = lb == 0 ? dim - 1 : 15 + (1 << lb) - 1;
    if (ax > maxMag || ay > maxMag) return -1;
    const int lx = ax >= 15 ? 15 : ax;
    const int ly = ay >= 15 ? 15 : ay;
    int bits = code[lx * dim + ly].len;
    if (lx == 15) bits += lb;
    if (ly == 15) bits += lb;
    if (ax) bits += 1;
    if (ay) bits += 1;
    return bits;
}

// Writes one pair. The bit order matches the decoder: code word, x linbits,
// x sign, y linbits, y sign. Caller guarantees the pair is codable by `slot`.
void writePair(BitWriter& bw, int slot, int x, int y) {
    int dim = 0, lb = 0;
    const Code* code = codeFor(slot, dim, lb);
    const int ax = std::abs(x), ay = std::abs(y);
    const int lx = ax >= 15 ? 15 : ax;
    const int ly = ay >= 15 ? 15 : ay;
    const Code c = code[lx * dim + ly];
    bw.put(c.bits, c.len);
    if (lx == 15) bw.put(static_cast<uint32_t>(ax - 15), lb);
    if (ax) bw.putBit(x < 0 ? 1u : 0u);
    if (ly == 15) bw.put(static_cast<uint32_t>(ay - 15), lb);
    if (ay) bw.putBit(y < 0 ? 1u : 0u);
}

// Quadruple of magnitudes 0/1 with count1 table A (minimp3 tab32) or B (tab33).
int quadBits(int tableB, const int* m) {
    const int idx = m[0] * 8 + m[1] * 4 + m[2] * 2 + m[3];
    const Code c = tableB ? gen::kCount1B[idx] : gen::kCount1A[idx];
    int bits = c.len;
    for (int i = 0; i < 4; ++i) bits += m[i] ? 1 : 0;
    return bits;
}

}  // namespace

int gExcludedSlot = -1;
int gForceCount1 = -1;

void setExcludedTableForTesting(int slot) { gExcludedSlot = slot; }
void setCount1ForTesting(int table) { gForceCount1 = table; }

bool writeHuffmanGranule(BitWriter& bw, const int* q, const uint8_t* sfbWidths, HuffPlan& plan, int blockType) {
    plan = HuffPlan{};
    const bool windowSwitched = blockType != 0;
    const int nBands = blockType == 2 ? 39 : 22;
    const std::size_t startBits = bw.bitCount();

    // Last line with magnitude > 1 decides big_values (count1 holds only 0/1).
    int lastBig = -1, lastNonzero = -1;
    for (int k = 0; k < kGranuleLines; ++k) {
        const int a = std::abs(q[k]);
        if (a > 1) lastBig = k;
        if (a != 0) lastNonzero = k;
    }
    const int bigValues = (lastBig + 2) / 2;  // pairs covering line lastBig
    const int bvLines = 2 * bigValues;
    plan.bigValues = bigValues;

    // Band boundaries, clipped to the big_values region.
    int bandStart[39], bandEnd[39];
    {
        int acc = 0;
        for (int b = 0; b < nBands; ++b) {
            bandStart[b] = acc;
            acc += sfbWidths[b];
            bandEnd[b] = acc;
        }
    }

    // Cost of each band under each slot; -1 if infeasible.
    int bandCost[39][kNumSlots];
    for (int b = 0; b < nBands; ++b) {
        const int s0 = bandStart[b];
        const int s1 = bandEnd[b] < bvLines ? bandEnd[b] : bvLines;
        for (int si = 0; si < kNumSlots; ++si) {
            int total = 0;
            if (kSlots[si] == gExcludedSlot) total = -1;  // test hook
            for (int k = s0; k < s1 && total >= 0; k += 2) {
                const int c = pairCost(kSlots[si], std::abs(q[k]), std::abs(q[k + 1]));
                if (c < 0) total = -1;
                else total += c;
            }
            bandCost[b][si] = total;
        }
    }

    // Best table for a run of bands [b0, b1): returns its slot index or -1, cost in *cost.
    auto bestTable = [&](int b0, int b1, long& cost) -> int {
        int best = -1;
        cost = 0;
        bool anyNonzero = false;
        for (int b = b0; b < b1; ++b) {
            for (int k = bandStart[b]; k < bandEnd[b] && k < bvLines; ++k) {
                if (q[k] != 0) anyNonzero = true;
            }
        }
        if (!anyNonzero) {
            // Zero region: any pairs cost 1 bit each with table 1.
            for (int b = b0; b < b1; ++b) {
                const int s1 = bandEnd[b] < bvLines ? bandEnd[b] : bvLines;
                if (s1 > bandStart[b]) cost += (s1 - bandStart[b]) / 2;
            }
            return 0;
        }
        long bestCost = -1;
        for (int si = 0; si < kNumSlots; ++si) {
            long total = 0;
            bool ok = true;
            for (int b = b0; b < b1 && ok; ++b) {
                if (bandCost[b][si] < 0) ok = false;
                else total += bandCost[b][si];
            }
            if (ok && (bestCost < 0 || total < bestCost)) {
                bestCost = total;
                best = si;
            }
        }
        cost = bestCost;
        return best;
    };

    // Region split: region 0 = bands [0, r0+1), region 1 = [r0+1, r0+r1+2), region 2 = rest.
    // Only bands that start inside big_values take part.
    int activeBands = 0;
    while (activeBands < nBands && bandStart[activeBands] < bvLines) ++activeBands;

    // Window-switched blocks: region 0 is the bands that lie within the first 36 lines.
    int shortE0 = 0;
    while (shortE0 < nBands && bandEnd[shortE0] <= 36) ++shortE0;

    long bestTotal = -1;
    HuffPlan best;
    bool found = false;
    int bestSlots[3] = {0, 0, 0};
    for (int r0 = 0; r0 < (windowSwitched ? 1 : 16); ++r0) {
        for (int r1 = 0; r1 < (windowSwitched ? 1 : 8); ++r1) {
            const int e0 = windowSwitched ? (shortE0 < activeBands ? shortE0 : activeBands)
                                          : (r0 + 1 < activeBands ? r0 + 1 : activeBands);
            const int e1 = windowSwitched ? activeBands
                                          : (r0 + r1 + 2 < activeBands ? r0 + r1 + 2 : activeBands);
            long c0 = 0, c1 = 0, c2 = 0;
            const int t0 = bestTable(0, e0, c0);
            if (e0 > 0 && t0 < 0) continue;
            const int t1 = bestTable(e0, e1, c1);
            if (e1 > e0 && t1 < 0) continue;
            const int t2 = windowSwitched ? 0 : bestTable(e1, activeBands, c2);
            if (!windowSwitched && activeBands > e1 && t2 < 0) continue;
            const long total = c0 + c1 + c2;
            if (!found || total < bestTotal) {
                found = true;
                bestTotal = total;
                best.region0Count = r0;
                best.region1Count = r1;
                bestSlots[0] = t0;
                bestSlots[1] = t1;
                bestSlots[2] = t2;
            }
        }
    }
    if (!found) return false;
    plan.region0Count = best.region0Count;
    plan.region1Count = best.region1Count;
    for (int r = 0; r < 3; ++r) {
        const int s = bestSlots[r];
        plan.tableSelect[r] = (s < 0) ? 1 : kSlots[s];
    }
    // Empty regions (no bands in big_values) keep table 1; they are never read.

    // Write big_values region by region.
    const int shortEnd = shortE0 < activeBands ? shortE0 : activeBands;
    const int regionEnd[3] = {
        windowSwitched ? shortEnd
                       : (plan.region0Count + 1 < activeBands ? plan.region0Count + 1 : activeBands),
        windowSwitched ? activeBands
                   : (plan.region0Count + plan.region1Count + 2 < activeBands
                          ? plan.region0Count + plan.region1Count + 2
                          : activeBands),
        activeBands};
    int b = 0;
    for (int r = 0; r < 3; ++r) {
        const int slot = plan.tableSelect[r];
        for (; b < regionEnd[r]; ++b) {
            const int s0 = bandStart[b];
            const int s1 = bandEnd[b] < bvLines ? bandEnd[b] : bvLines;
            for (int k = s0; k < s1; k += 2) {
                writePair(bw, slot, q[k], q[k + 1]);
            }
        }
    }

    // count1 region: quadruples of 0/1 magnitudes from bvLines up to the last non-zero line.
    if (lastNonzero >= bvLines) {
        // Quads are read until the last non-zero line is covered.
        const int quads = (lastNonzero - bvLines) / 4 + 1;
        int bitsA = 0, bitsB = 0;
        for (int qd = 0; qd < quads; ++qd) {
            int m[4];
            for (int i = 0; i < 4; ++i) {
                const int k = bvLines + qd * 4 + i;
                m[i] = (k < kGranuleLines) ? std::abs(q[k]) : 0;
            }
            bitsA += quadBits(0, m);
            bitsB += quadBits(1, m);
        }
        plan.count1Table = bitsB <= bitsA ? 1 : 0;
        if (gForceCount1 >= 0) plan.count1Table = gForceCount1;  // test hook
        for (int qd = 0; qd < quads; ++qd) {
            int v[4];
            for (int i = 0; i < 4; ++i) {
                const int k = bvLines + qd * 4 + i;
                v[i] = (k < kGranuleLines) ? q[k] : 0;
            }
            const int m[4] = {std::abs(v[0]), std::abs(v[1]), std::abs(v[2]), std::abs(v[3])};
            const int idx = m[0] * 8 + m[1] * 4 + m[2] * 2 + m[3];
            const Code c = plan.count1Table ? gen::kCount1B[idx] : gen::kCount1A[idx];
            bw.put(c.bits, c.len);
            for (int i = 0; i < 4; ++i) {
                if (m[i]) bw.putBit(v[i] < 0 ? 1u : 0u);
            }
        }
    }

    plan.bits = static_cast<int>(bw.bitCount() - startBits);
    return true;
}

}  // namespace enki_mp3::detail
