#include "layer3_frame.h"

#include <cstring>

#include "tables_generated.h"

namespace enki_mp3::detail {
namespace {

// MPEG-1 scalefac_compress table: (slen1, slen2) for index 0..15.
constexpr int kBlockShortType = 2;

constexpr uint8_t kSlenTable[16][2] = {
    {0, 0}, {0, 1}, {0, 2}, {0, 3}, {3, 0}, {1, 1}, {1, 2}, {1, 3},
    {2, 1}, {2, 2}, {2, 3}, {3, 1}, {3, 2}, {3, 3}, {4, 2}, {4, 3},
};

constexpr int kBitrateTable[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};

int sampleRateIndex(int sampleRate) {
    return sampleRate == 44100 ? 0 : (sampleRate == 48000 ? 1 : -1);
}

// ISO/IEC 11172-3 short-block scalefactor band widths per window (13 bands, sum 192).
// Values as in the decoder band tables of minimp3 (CC0, rows 5 and 6, the same rows as the long tables).
constexpr uint8_t kSfbShort44100[13] = {4, 4, 4, 4, 6, 8, 10, 12, 14, 18, 22, 30, 56};
constexpr uint8_t kSfbShort48000[13] = {4, 4, 4, 4, 6, 6, 10, 12, 14, 16, 20, 26, 66};

// Bitstream-order widths: band 3 * sfb + w has the width of scalefactor band sfb.
struct ShortWidths {
    uint8_t w[39];
    explicit ShortWidths(const uint8_t (&perWindow)[13]) : w{} {
        for (int sfb = 0; sfb < 13; ++sfb)
            for (int win = 0; win < 3; ++win) w[3 * sfb + win] = perWindow[sfb];
    }
};
const ShortWidths kShort44100(kSfbShort44100);
const ShortWidths kShort48000(kSfbShort48000);

}  // namespace

int bandCountFor(int blockType) { return blockType == kBlockShortType ? 39 : 22; }

int scalefactorCountFor(int blockType) { return blockType == kBlockShortType ? 36 : 21; }

const uint8_t* sfbShortFor(int sampleRate) {
    return sampleRate == 48000 ? kSfbShort48000 : kSfbShort44100;
}

const uint8_t* sfbWidthsFor(int sampleRate, int blockType) {
    if (blockType == kBlockShortType) return sampleRate == 48000 ? kShort48000.w : kShort44100.w;
    return sfbLongFor(sampleRate);
}

void scalefacSlen(int c, int& slen1, int& slen2) {
    slen1 = kSlenTable[c][0];
    slen2 = kSlenTable[c][1];
}

int scalefacBits(int c) { return scalefacBitsFor(c, false); }

int scalefacBitsFor(int c, bool shortBlock) {
    int s1 = 0, s2 = 0;
    scalefacSlen(c, s1, s2);
    // Long: bands 0..10 use slen1, bands 11..20 slen2. Short: 18 values (sfb 0..5 x 3) slen1, 18 (sfb 6..11 x 3) slen2.
    return shortBlock ? 18 * s1 + 18 * s2 : 11 * s1 + 10 * s2;
}

int chooseScalefacCompress(const uint8_t sf[21]) { return chooseScalefacCompressFor(sf, false); }

int chooseScalefacCompressFor(const uint8_t* sf, bool shortBlock) {
    const int split = shortBlock ? 18 : 11;
    const int count = scalefactorCountFor(shortBlock ? kBlockShortType : 0);
    int max1 = 0, max2 = 0;
    for (int b = 0; b < split; ++b) max1 = sf[b] > max1 ? sf[b] : max1;
    for (int b = split; b < count; ++b) max2 = sf[b] > max2 ? sf[b] : max2;
    int best = -1;
    for (int c = 0; c < 16; ++c) {
        int s1 = 0, s2 = 0;
        scalefacSlen(c, s1, s2);
        if (max1 >= (1 << s1) || max2 >= (1 << s2)) continue;
        if (best < 0 || scalefacBitsFor(c, shortBlock) < scalefacBitsFor(best, shortBlock)) best = c;
    }
    return best;
}

const uint8_t* sfbLongFor(int sampleRate) {
    return sampleRate == 48000 ? gen::kSfbLong48000 : gen::kSfbLong44100;
}

int writeGranuleData(BitWriter& bw, const uint8_t* sfbWidths, const GranuleSpec& g, HuffPlan& plan) {
    const int c = g.scalefacCompress;
    const bool shortBlock = g.blockType == kBlockShortType;
    int s1 = 0, s2 = 0;
    scalefacSlen(c, s1, s2);
    const int nSf = scalefactorCountFor(g.blockType);
    const int split = shortBlock ? 18 : 11;
    // Scalefactor check: each value must fit its field.
    for (int b = 0; b < nSf; ++b) {
        const int slen = b < split ? s1 : s2;
        if (g.sf[b] >= (1 << slen)) return -1;
    }
    BitWriter tmp;
    for (int b = 0; b < nSf; ++b) {
        const int slen = b < split ? s1 : s2;
        tmp.put(g.sf[b], slen);
    }
    const int part2 = static_cast<int>(tmp.bitCount());
    if (!writeHuffmanGranule(tmp, g.q, sfbWidths, plan, g.blockType)) return -1;
    const int part23 = static_cast<int>(tmp.bitCount());
    // Append tmp to bw bit by bit (both are MSB-first streams).
    for (int i = 0; i < part23; ++i) bw.putBit(tmp.bitAt(static_cast<std::size_t>(i)));
    (void)part2;
    return part23;
}

int appendGranuleMain(BitWriter& mainStream, const GranuleSpec& g, const uint8_t* sfbWidths, HuffPlan& plan) {
    return writeGranuleData(mainStream, sfbWidths, g, plan);
}

std::size_t frameAreaBytes(const StreamConfig& cfg, uint64_t frameIndex) {
    const std::size_t sideBytes = cfg.channels == 2 ? 32 : 17;
    return audioFrameBytes(cfg, frameIndex) - 4 - sideBytes;
}

bool writeFramePlanned(const StreamConfig& cfg, uint64_t frameIndex, const FramePlan& plan,
                       const BitWriter& mainStream, std::size_t areaStartBit, std::vector<uint8_t>& out) {
    const int channels = cfg.channels;
    const int gcCount = kGranulesPerFrame * channels;
    const std::size_t frameBytes = audioFrameBytes(cfg, frameIndex);
    const std::size_t sideBytes = channels == 2 ? 32 : 17;
    const std::size_t headerBytes = 4;
    const std::size_t areaBits = (frameBytes - headerBytes - sideBytes) * 8;
    if (plan.midSide && channels != 2) return false;
    if (plan.mainDataBegin > 511) return false;
    if (plan.mainDataBegin * 8 > areaStartBit) return false;  // reservoir cannot reach before the stream

    for (int gc = 0; gc < gcCount; ++gc) {
        if (plan.part23[gc] < 0 || plan.part23[gc] > 4095) return false;
        if (plan.huff[gc].bigValues > 288) return false;  // 576 lines = at most 288 pairs
    }

    const int baseBytes = static_cast<int>(144000 * cfg.bitrateKbps / cfg.sampleRate);
    const bool padded = static_cast<int>(frameBytes) > baseBytes;
    // Joint stereo (mode 1) with mode_extension 2 = mid/side on, intensity off.
    const uint32_t mode = channels == 2 ? (plan.midSide ? 1u : 0u) : 3u;
    const uint32_t modeExt = plan.midSide ? 2u : 0u;
    const uint32_t header = (0x7FFu << 21) | (3u << 19) | (1u << 17) | (1u << 16) |
                            (static_cast<uint32_t>(bitrateIndexFor(cfg.bitrateKbps)) << 12) |
                            (static_cast<uint32_t>(sampleRateIndex(cfg.sampleRate)) << 10) |
                            ((padded ? 1u : 0u) << 9) | (mode << 6) | (modeExt << 4) | (1u << 2);

    BitWriter bw;
    bw.put(header, 32);

    // Side information (MPEG-1, long blocks, no scfsi).
    bw.put(plan.mainDataBegin, 9);             // main_data_begin
    bw.put(0, channels == 2 ? 3 : 5);          // private bits
    for (int ch = 0; ch < channels; ++ch) bw.put(0, 4);  // scfsi
    for (int gr = 0; gr < kGranulesPerFrame; ++gr) {
        for (int ch = 0; ch < channels; ++ch) {
            const int gc = gr * channels + ch;
            const GranuleSpec& g = plan.spec[gc];
            const HuffPlan& p = plan.huff[gc];
            bw.put(static_cast<uint32_t>(plan.part23[gc]), 12);
            bw.put(static_cast<uint32_t>(p.bigValues), 9);
            bw.put(static_cast<uint32_t>(g.globalGain), 8);
            bw.put(static_cast<uint32_t>(g.scalefacCompress), 4);
            if (g.blockType != 0) {
                // window_switching_flag = 1: block_type, mixed_block_flag = 0, two table selects
                // (region 0 = first 36 lines, region 1 = the rest), subblock gains 0.
                bw.putBit(1);
                bw.put(static_cast<uint32_t>(g.blockType), 2);
                bw.putBit(0);
                bw.put(static_cast<uint32_t>(p.tableSelect[0]), 5);
                bw.put(static_cast<uint32_t>(p.tableSelect[1]), 5);
                bw.put(0, 9);
            } else {
                bw.putBit(0);                  // window_switching_flag: long blocks
                bw.put(static_cast<uint32_t>(p.tableSelect[0]), 5);
                bw.put(static_cast<uint32_t>(p.tableSelect[1]), 5);
                bw.put(static_cast<uint32_t>(p.tableSelect[2]), 5);
                bw.put(static_cast<uint32_t>(p.region0Count), 4);
                bw.put(static_cast<uint32_t>(p.region1Count), 3);
            }
            bw.putBit(0);                      // preflag
            bw.putBit(0);                      // scalefac_scale: multiplier 0.5
            bw.putBit(static_cast<uint32_t>(p.count1Table));
        }
    }
    if (bw.bitCount() != (headerBytes + sideBytes) * 8) return false;

    // Main data area: the bits of the shared stream that belong to this frame's area.
    // Bits past the written end of the stream are zero.
    for (std::size_t i = 0; i < areaBits; ++i) {
        const std::size_t src = areaStartBit + i;
        const uint32_t bit = src < mainStream.bitCount() ? mainStream.bitAt(src) : 0u;
        bw.putBit(bit);
    }
    out.assign(bw.bytes().begin(), bw.bytes().begin() + static_cast<std::ptrdiff_t>(frameBytes));
    return true;
}

bool writeLayer3Frame(const StreamConfig& cfg, uint64_t frameIndex, const GranuleSpec* specs,
                      std::vector<uint8_t>& out) {
    const int channels = cfg.channels;
    const int gcCount = kGranulesPerFrame * channels;
    const uint8_t* sfb = sfbLongFor(cfg.sampleRate);
    FramePlan plan;
    BitWriter main;
    for (int gc = 0; gc < gcCount; ++gc) {
        plan.spec[gc] = specs[gc];
        const int bits = appendGranuleMain(main, specs[gc], sfb, plan.huff[gc]);
        if (bits < 0 || bits > 4095) return false;
        plan.part23[gc] = bits;
    }
    if (main.bitCount() > frameAreaBytes(cfg, frameIndex) * 8) return false;
    return writeFramePlanned(cfg, frameIndex, plan, main, 0, out);
}

}  // namespace enki_mp3::detail
