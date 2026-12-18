// Round 6 step 3 referee: minimp3's Huffman output (L3_huffman, before stereo processing) per granule,
// compared with the quantised lines the encoder wrote (the MP3_SPECDUMP file). minimp3 is the CC0 test referee
// (tests/third_party/minimp3); its internal layer III functions are called here in the same order as
// mp3dec_decode_frame, and nothing is synthesised.
// Usage: granule_referee <in.mp3> <dump.txt>
// Dump format: per granule, "frame gc ms blockType globalGain part23 bigValues sf0..sf20" then 576 values.
// Frame k of the stream (k = 0 is the Info frame) is the dump frame k - 1.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "third_party/minimp3/minimp3.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Granule {
    int gg = 0;
    int bt = 0;
    int ms = 0;
    std::vector<int> q;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: granule_referee in.mp3 dump.txt\n");
        return 1;
    }
    // Read the stream.
    std::FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> buf(static_cast<std::size_t>(size));
    if (std::fread(buf.data(), 1, buf.size(), f) != buf.size()) return 3;
    std::fclose(f);

    // Read the dump: granules[frame][gc].
    std::map<std::pair<int, int>, Granule> dump;
    {
        std::ifstream in(argv[2]);
        if (!in) return 4;
        std::string header;
        while (std::getline(in, header)) {
            std::istringstream hs(header);
            Granule g;
            int fr = 0, gc = 0, bv = 0, p23 = 0;
            hs >> fr >> gc >> g.ms >> g.bt >> g.gg >> p23 >> bv;
            int sfDummy = 0;
            for (int b = 0; b < 21; ++b) hs >> sfDummy;
            std::string values;
            std::getline(in, values);
            std::istringstream vs(values);
            g.q.resize(576);
            for (int k = 0; k < 576; ++k) vs >> g.q[static_cast<std::size_t>(k)];
            dump[{fr, gc}] = g;
        }
    }
    std::printf("dump granules: %zu\n", dump.size());

    // Walk the frames the way mp3dec_decode_frame does (CBR, no CRC, layer III, MPEG-1).
    static mp3dec_t dec;
    static mp3dec_scratch_t scratch;
    mp3dec_init(&dec);
    std::memset(&scratch, 0, sizeof(scratch));
    // Count the frames by header alone first, so a stream the walk below cannot finish is a failure, not a pass.
    int frameCount = 0;
    for (std::size_t p = 0; p + 4 <= buf.size();) {
        if (!hdr_valid(&buf[p])) break;
        const int fs = hdr_frame_bytes(&buf[p], 0) + hdr_padding(&buf[p]);
        if (fs <= 4 || p + static_cast<std::size_t>(fs) > buf.size()) break;
        p += static_cast<std::size_t>(fs);
        ++frameCount;
    }
    std::size_t pos = 0;
    int frameIndex = 0;
    long granulesCompared = 0, granulesBad = 0, linesBad = 0, linesTotal = 0;
    double cSum = 0.0;
    long cCount = 0;
    long blockTypesCompared = 0, blockTypesBad = 0;
    int printed = 0;
    while (pos + 4 <= buf.size()) {
        const uint8_t* hdr = &buf[pos];
        if (!hdr_valid(hdr)) break;
        const int frameSize = hdr_frame_bytes(hdr, 0) + hdr_padding(hdr);
        if (frameSize <= 4 || pos + static_cast<std::size_t>(frameSize) > buf.size()) break;
        bs_t bsFrame[1];
        bs_init(bsFrame, hdr + 4, frameSize - 4);
        memset(scratch.ist_pos, 0, sizeof(scratch.ist_pos));
        const int mainDataBegin = L3_read_side_info(bsFrame, scratch.gr_info, hdr);
        if (mainDataBegin < 0 || bsFrame->pos > bsFrame->limit) break;
        const int success = L3_restore_reservoir(&dec, bsFrame, &scratch, mainDataBegin);
        if (success && frameIndex >= 1) {
            const int fr = frameIndex - 1;
            for (int igr = 0; igr < 2; ++igr) {
                std::memset(scratch.grbuf, 0, sizeof(scratch.grbuf));
                L3_gr_info_t* gi = scratch.gr_info + igr * 2;
                for (int ch = 0; ch < 2; ++ch) {
                    const int limit = scratch.bs.pos + gi[ch].part_23_length;
                    L3_decode_scalefactors(hdr, scratch.ist_pos[ch], &scratch.bs, gi + ch, scratch.scf, ch);
                    L3_huffman(scratch.grbuf[ch], &scratch.bs, gi + ch, scratch.scf, limit);
                }
                const int gc = igr * 2;
                for (int ch = 0; ch < 2; ++ch) {
                    const auto it = dump.find({fr, gc + ch});
                    if (it == dump.end()) continue;
                    const Granule& g = it->second;
                    const double scale = std::pow(2.0, (g.gg - 210) / 4.0);
                    // Calibrate the constant between minimp3's float units and the ISO formula on |q| = 1 lines.
                    for (int k = 0; k < 576; ++k) {
                        if (std::abs(g.q[static_cast<std::size_t>(k)]) == 1) {
                            cSum += std::fabs(scratch.grbuf[ch][k]) / scale;
                            ++cCount;
                        }
                    }
                }
                for (int ch = 0; ch < 2; ++ch) {
                    const auto it = dump.find({fr, gc + ch});
                    if (it == dump.end()) continue;
                    const Granule& g = it->second;
                    const double c = cCount > 0 ? cSum / static_cast<double>(cCount) : 0.5;
                    const double scale = c * std::pow(2.0, (g.gg - 210) / 4.0);
                    ++granulesCompared;
                    // Side info check: the block type minimp3 reads from the stream must be the intended one.
                    // (The Huffman check below cannot see a short block flagged as long: M8 stayed green without this.)
                    ++blockTypesCompared;
                    if (gi[ch].block_type != g.bt) ++blockTypesBad;
                    int bad = 0;
                    for (int k = 0; k < 576; ++k) {
                        const float v = scratch.grbuf[ch][k];
                        const int want = g.q[static_cast<std::size_t>(k)];
                        int got = 0;
                        if (v != 0.0f) {
                            const double mag = std::pow(std::fabs(v) / scale, 0.75);
                            got = static_cast<int>(std::lround(mag));
                            if (v < 0.0f) got = -got;
                        }
                        ++linesTotal;
                        if (got != want) {
                            ++bad;
                            ++linesBad;
                            if (printed < 25) {
                                std::printf("  frame %d gc %d line %d: dump %d minimp3 %d (value %.6g)\n", fr, gc + ch, k, want, got, v);
                                ++printed;
                            }
                        }
                    }
                    if (bad) ++granulesBad;
                }
            }
        }
        L3_save_reservoir(&dec, &scratch);
        pos += static_cast<std::size_t>(frameSize);
        ++frameIndex;
    }
    // Frames the walk could not decode count as wrong: every line of every unread granule is a mismatch.
    const int unread = frameCount - frameIndex;
    if (unread > 0) linesBad += static_cast<long>(unread) * 1152;
    std::printf("frames in stream %d, frames read %d, granule-channels compared %ld, with mismatches %ld\n", frameCount, frameIndex, granulesCompared, granulesBad);
    std::printf("block types compared %ld, mismatched %ld (side info block_type vs intended)\n", blockTypesCompared, blockTypesBad);
    std::printf("lines compared %ld, mismatched %ld, calibration constant C = %.6f (from %ld lines)\n", linesTotal, linesBad,
                cCount > 0 ? cSum / static_cast<double>(cCount) : 0.0, cCount);
    return 0;
}
