#include "frame_writer.h"

#include <cstdlib>
#include <cstring>

#include "bit_writer.h"
#include "huffman_tables.h"

namespace enki_mp3::detail {
namespace {

// 210 would be step 1.0: a single unit line already reaches full scale and the
// decoder clips, which made multi-line streams look non-linear. 194 = step 1/16.
constexpr int kGlobalGain = 194;

struct GranuleInfo {
    int part23Length = 0;  // bits of Huffman data for this granule/channel
    int bigValues = 0;     // number of coefficient pairs in the big_values region
};

// MPEG-1 Layer III bitrate table, indexed 1..14 (kbps).
constexpr int kBitrateTable[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};

int sampleRateIndex(int sampleRate) {
    return sampleRate == 44100 ? 0 : (sampleRate == 48000 ? 1 : -1);
}

// Writes the Huffman data of one granule/channel. Returns bits written, or -1
// if a magnitude is outside what the proven tables can carry.
int writeGranuleHuffman(BitWriter& bw, const int* q, int bigValues) {
    for (int k = 0; k < kGranuleLines; ++k) {
        if (std::abs(q[k]) > kMaxMagnitudeSupported) {
            return -1;
        }
    }
    const std::size_t startBits = bw.bitCount();
    const int bvLines = 2 * bigValues;

    // big_values region: pairs with table 1.
    for (int k = 0; k < bvLines; k += 2) {
        const int x = q[k];
        const int y = q[k + 1];
        const HuffCode code = kTable1[std::abs(x) * 2 + std::abs(y)];
        bw.put(code.code, code.length);
        if (x) bw.putBit(x < 0 ? 1u : 0u);
        if (y) bw.putBit(y < 0 ? 1u : 0u);
    }

    // count1 region: quadruples with table B, from bvLines up to the last
    // non-zero line (rounded up to a quadruple). Lines past that are zero and
    // are implied by the part2_3 length.
    int last = -1;
    for (int k = 0; k < kGranuleLines; ++k) {
        if (q[k] != 0) last = k;
    }
    if (last >= bvLines) {
        for (int k = bvLines; k <= last; k += 4) {
            int v[4];
            for (int i = 0; i < 4; ++i) {
                v[i] = (k + i < kGranuleLines) ? q[k + i] : 0;
            }
            const int m[4] = {std::abs(v[0]), std::abs(v[1]), std::abs(v[2]), std::abs(v[3])};
            bw.put(count1TableBCode(m[0], m[1], m[2], m[3]), 4);
            for (int i = 0; i < 4; ++i) {
                if (m[i]) bw.putBit(v[i] < 0 ? 1u : 0u);
            }
        }
    }
    return static_cast<int>(bw.bitCount() - startBits);
}

// Assembles a complete frame: header, side information, main data, padding.
// `mainBits` holds the granule/channel Huffman data in stream order.
bool assembleFrame(const StreamConfig& cfg, uint64_t frameIndex,
                   const GranuleInfo* info,  // [gr * channels + ch]
                   const BitWriter& mainBits, std::vector<uint8_t>& out) {
    const std::size_t frameBytes = audioFrameBytes(cfg, frameIndex);
    const std::size_t sideBytes = cfg.channels == 2 ? 32 : 17;
    const std::size_t headerBytes = 4;
    const std::size_t capacityBits = (frameBytes - headerBytes - sideBytes) * 8;
    if (mainBits.bitCount() > capacityBits) {
        return false;
    }

    const bool padded = frameBytes != (static_cast<std::size_t>(144000) * cfg.bitrateKbps / cfg.sampleRate);
    const uint32_t mode = cfg.channels == 2 ? 0u : 3u;
    const uint32_t header = (0x7FFu << 21) | (3u << 19) | (1u << 17) | (1u << 16) |
                            (static_cast<uint32_t>(bitrateIndexFor(cfg.bitrateKbps)) << 12) |
                            (static_cast<uint32_t>(sampleRateIndex(cfg.sampleRate)) << 10) |
                            ((padded ? 1u : 0u) << 9) | (mode << 6) | (1u << 2);

    BitWriter bw;
    bw.put(header, 32);

    // Side information (MPEG-1).
    bw.put(0, 9);                                  // main_data_begin: no reservoir
    bw.put(0, cfg.channels == 2 ? 3 : 5);          // private bits
    for (int ch = 0; ch < cfg.channels; ++ch) {
        bw.put(0, 4);                              // scfsi
    }
    for (int gr = 0; gr < kGranulesPerFrame; ++gr) {
        for (int ch = 0; ch < cfg.channels; ++ch) {
            const GranuleInfo& gi = info[gr * cfg.channels + ch];
            bw.put(static_cast<uint32_t>(gi.part23Length), 12);
            bw.put(static_cast<uint32_t>(gi.bigValues), 9);
            bw.put(kGlobalGain, 8);
            bw.put(0, 4);                          // scalefac_compress: no scalefactor bits
            bw.putBit(0);                          // window_switching_flag: long blocks
            const uint32_t tsel = gi.bigValues > 0 ? 1u : 0u;
            bw.put(tsel, 5);                       // table_select region 0
            bw.put(tsel, 5);                       // table_select region 1
            bw.put(tsel, 5);                       // table_select region 2
            bw.put(0, 4);                          // region0_count
            bw.put(0, 3);                          // region1_count
            bw.putBit(0);                          // preflag
            bw.putBit(0);                          // scalefac_scale
            bw.putBit(1);                          // count1table_select: table B
        }
    }
    // Side information must now be exactly sideBytes long.
    if (bw.bitCount() != (headerBytes + sideBytes) * 8) {
        return false;
    }

    // Main data, then zero fill to the frame length.
    for (std::size_t i = 0; i < mainBits.bitCount(); ++i) {
        bw.putBit(mainBits.bitAt(i));
    }
    while (bw.bytes().size() < frameBytes) {
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
        bw.putBit(0);
    }
    out.assign(bw.bytes().begin(), bw.bytes().begin() + static_cast<std::ptrdiff_t>(frameBytes));
    return true;
}

}  // namespace

int bitrateIndexFor(int kbps) {
    for (int i = 1; i <= 14; ++i) {
        if (kBitrateTable[i] == kbps) return i;
    }
    return -1;
}

std::size_t audioFrameBytes(const StreamConfig& cfg, uint64_t frameIndex) {
    // Exact CBR slot accounting: frame n ends at floor((n+1) * 144000 * kbps / fs) bytes.
    const uint64_t num = static_cast<uint64_t>(144000) * static_cast<uint64_t>(cfg.bitrateKbps);
    const uint64_t fs = static_cast<uint64_t>(cfg.sampleRate);
    const uint64_t end = (frameIndex + 1) * num / fs;
    const uint64_t start = frameIndex * num / fs;
    return static_cast<std::size_t>(end - start);
}

bool writeAudioFrame(const StreamConfig& cfg, uint64_t frameIndex,
                     const int* spectra, std::vector<uint8_t>& out, int bigValues) {
    GranuleInfo info[kGranulesPerFrame * 2] = {};
    BitWriter mainBits;
    for (int gr = 0; gr < kGranulesPerFrame; ++gr) {
        for (int ch = 0; ch < cfg.channels; ++ch) {
            const int idx = gr * cfg.channels + ch;
            const int* q = spectra + static_cast<std::size_t>(idx) * kGranuleLines;
            const int bits = writeGranuleHuffman(mainBits, q, bigValues);
            if (bits < 0 || bits > 4095) {
                return false;
            }
            info[idx].part23Length = bits;
            info[idx].bigValues = bigValues;
        }
    }
    return assembleFrame(cfg, frameIndex, info, mainBits, out);
}

void writeInfoFrame(const StreamConfig& cfg, uint32_t audioFrames,
                    uint32_t totalBytes, std::vector<uint8_t>& out) {
    // Info frame occupies slot 0 of the CBR accounting. Silent: no Huffman data.
    GranuleInfo info[kGranulesPerFrame * 2] = {};
    BitWriter empty;
    assembleFrame(cfg, 0, info, empty, out);

    // Xing/Info tag sits right after the side information.
    const std::size_t sideBytes = cfg.channels == 2 ? 32 : 17;
    const std::size_t at = 4 + sideBytes;
    const uint8_t tag[4] = {'I', 'n', 'f', 'o'};
    std::memcpy(out.data() + at, tag, 4);
    const uint8_t flags[4] = {0x00, 0x00, 0x00, 0x03};  // frames + bytes present
    std::memcpy(out.data() + at + 4, flags, 4);
    const uint32_t f = audioFrames;
    const uint8_t fb[4] = {static_cast<uint8_t>(f >> 24), static_cast<uint8_t>(f >> 16),
                           static_cast<uint8_t>(f >> 8), static_cast<uint8_t>(f)};
    std::memcpy(out.data() + at + 8, fb, 4);
    const uint32_t b = totalBytes;
    const uint8_t bb[4] = {static_cast<uint8_t>(b >> 24), static_cast<uint8_t>(b >> 16),
                           static_cast<uint8_t>(b >> 8), static_cast<uint8_t>(b)};
    std::memcpy(out.data() + at + 12, bb, 4);
}

}  // namespace enki_mp3::detail
