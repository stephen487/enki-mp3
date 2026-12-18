// Huffman coding of one granule/channel of quantised long-block spectra:
// the big_values region (pairs, region split, table per region, linbits) and
// the count1 region (quadruples of magnitudes 0/1, table A or B).
#pragma once

#include <cstdint>

#include "bit_writer.h"

namespace enki_mp3::detail {

struct HuffPlan {
    int bigValues = 0;        // number of pairs in the big_values region
    int region0Count = 0;     // ISO region0_count: scalefactor bands in region 0 minus 1
    int region1Count = 0;     // ISO region1_count: scalefactor bands in region 1 minus 1
    int tableSelect[3] = {0, 0, 0};
    int count1Table = 1;      // 1 = count1 table B, 0 = count1 table A
    int bits = 0;             // Huffman bits written (this granule/channel's part2_3_length)
};

// Test hook: never choose this table slot (-1 = none).
void setExcludedTableForTesting(int slot);
// Test hook: force the count1 table (1 = B, 0 = A; -1 = by minimum bits).
void setCount1ForTesting(int table);

// Plans and writes the Huffman data of one granule/channel.
// q: 576 signed quantised lines. sfbWidths: 22 long-block band widths (sum 576).
// The region split and table choice minimise the bit count over all feasible
// choices. Returns false if a magnitude cannot be coded by any table.
// blockType 0: long, 22 bands, region split by the region counts of the plan.
// blockType 1 or 3 (start, stop): 22 long bands, region 0 = first 36 lines (8 bands), region 1 = the rest.
// blockType 2 (short): q in short-block bitstream order, 39 bands, region 0 = first 36 lines.
// For window-switched blocks no region counts are sent and region 2 is unused.
bool writeHuffmanGranule(BitWriter& bw, const int* q, const uint8_t* sfbWidths, HuffPlan& plan,
                         int blockType = 0);

}  // namespace enki_mp3::detail
