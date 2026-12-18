// MPEG-1 Layer III frame writer for long blocks with scalefactors.
// Per granule/channel: part2 (scalefactor bits), then part3 (Huffman data from
// huffman_writer.cpp). Main data may start in earlier frames (bit reservoir),
// and a frame may use mid/side joint stereo.
#pragma once

#include <cstdint>
#include <vector>

#include "bit_writer.h"
#include "frame_writer.h"
#include "huffman_writer.h"

namespace enki_mp3::detail {

// Scalefactor layout: long blocks use sf[0..20] (22 bands, band 21 has none). Short blocks use
// sf[3 * sfb + w] for sfb 0..11 and window w (36 values, sfb 12 has none). Short-block lines are
// in bitstream order (scalefactor band, then window, then line), see sfbWidthsFor.
struct GranuleSpec {
    int globalGain = 0;          // 0..255, step = 2^((gg - 210) / 4)
    int scalefacCompress = 0;    // 0..15, chooses slen1 / slen2
    int blockType = 0;           // 0 normal, 1 start, 2 short, 3 stop (ISO block_type)
    uint8_t sf[36] = {};         // scalefactors 0..15, step = 2^(-sf / 2) (scalefac_scale 0)
    int q[kGranuleLines] = {};   // signed quantised lines
};

// Band widths in bitstream order for a block type: long 22 bands (sum 576), short 39 bands
// (13 scalefactor bands x 3 windows, sum 576). Index for short: 3 * sfb + w.
const uint8_t* sfbWidthsFor(int sampleRate, int blockType);
// Number of bands sfbWidthsFor returns (22 or 39) and of scalefactors (21 or 36).
int bandCountFor(int blockType);
int scalefactorCountFor(int blockType);

// Scalefactor field widths for scalefac_compress c (MPEG-1 table).
void scalefacSlen(int c, int& slen1, int& slen2);

// Scalefactor bits for a granule/channel with scalefac_compress c.
int scalefacBits(int c);
int scalefacBitsFor(int c, bool shortBlock);

// Smallest-cost scalefac_compress that can carry sf[]. Returns -1 if none can.
int chooseScalefacCompress(const uint8_t sf[21]);
int chooseScalefacCompressFor(const uint8_t* sf, bool shortBlock);

// Bits of part2 + part3 for one granule/channel. Returns part2_3_length, or -1
// if the spectrum cannot be coded. `plan` receives the Huffman side information.
int writeGranuleData(BitWriter& bw, const uint8_t* sfbWidths, const GranuleSpec& g, HuffPlan& plan);

// Writes one full audio frame. specs[gr * channels + ch]. Returns false if a
// granule cannot be coded or the main data does not fit the CBR frame.
// (No reservoir, no joint stereo: main_data_begin = 0.)
bool writeLayer3Frame(const StreamConfig& cfg, uint64_t frameIndex, const GranuleSpec* specs,
                      std::vector<uint8_t>& out);

// Everything the frame header and side information need for one frame.
struct FramePlan {
    uint32_t mainDataBegin = 0;  // main_data_begin: bytes of reservoir before this frame's area
    bool midSide = false;        // joint stereo, mid/side (stereo only)
    GranuleSpec spec[4] = {};    // [gr * channels + ch]; with mid/side, ch 0 = M, ch 1 = S
    int part23[4] = {};          // part2_3_length per granule/channel
    HuffPlan huff[4] = {};
};

// Writes one frame from a plan. The main data bits are copied from `mainStream`,
// starting at bit `areaStartBit` (the first bit of this frame's own main-data area).
// The reservoir bytes come from the same stream, so earlier frames must already be
// present in the bit stream the caller built. Returns false if the plan does not fit.
bool writeFramePlanned(const StreamConfig& cfg, uint64_t frameIndex, const FramePlan& plan,
                       const BitWriter& mainStream, std::size_t areaStartBit, std::vector<uint8_t>& out);

// Writes one granule/channel's part2_3 into `mainStream` (appending), returns bits or -1.
int appendGranuleMain(BitWriter& mainStream, const GranuleSpec& g, const uint8_t* sfbWidths, HuffPlan& plan);

// Main-data bytes of one frame's own area (header and side information excluded).
std::size_t frameAreaBytes(const StreamConfig& cfg, uint64_t frameIndex);

// Sample-rate dependent long-block band widths (22 bands).
const uint8_t* sfbLongFor(int sampleRate);
// Sample-rate dependent short-block band widths per window (13 bands, sum 192).
const uint8_t* sfbShortFor(int sampleRate);

}  // namespace enki_mp3::detail
