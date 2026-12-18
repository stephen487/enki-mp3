// Round 6 step 3 probe: one granule pair from a real encoder dump, repeated for every frame, with only the
// lines in [lo, hi) kept. Used to find which lines make minimp3 and MF disagree (see MP3_LOG.md, Round 6).
// Usage: step3_probe <dump.txt> <frame> <out.mp3> <lo> <hi> [frames=120]
// The dump is the MP3_SPECDUMP file of tools/encode run: per granule, a header line
// "frame gc ms blockType globalGain part23 bigValues" and then 576 quantised values.
// Scalefactors are zero in this probe (the dump does not carry them), so only the lines and the global gain matter.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "frame_writer.h"
#include "layer3_frame.h"

using namespace enki_mp3::detail;

namespace {

struct DumpGranule {
    int sf[21] = {};
    int blockType = 0;
    int globalGain = 0;
    int q[kGranuleLines] = {};
};

// Finds the granule with frame `frame` and channel-granule index `gc` in the dump.
bool readGranule(const char* path, int frame, int gc, DumpGranule& out) {
    std::ifstream in(path);
    if (!in) return false;
    std::string header;
    while (std::getline(in, header)) {
        std::istringstream hs(header);
        int fr = 0, g = 0, ms = 0, bt = 0, gg = 0, p23 = 0, bv = 0;
        hs >> fr >> g >> ms >> bt >> gg >> p23 >> bv;
        for (int b = 0; b < 21; ++b) hs >> out.sf[b];
        std::string values;
        std::getline(in, values);
        if (fr == frame && g == gc) {
            out.blockType = bt;
            out.globalGain = gg;
            std::istringstream vs(values);
            for (int k = 0; k < kGranuleLines; ++k) vs >> out.q[k];
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 6) {
        std::fprintf(stderr, "usage: step3_probe dump.txt frame out.mp3 lo hi [frames]\n");
        return 1;
    }
    const int frame = std::atoi(argv[2]);
    const int lo = std::atoi(argv[4]);
    const int hi = std::atoi(argv[5]);
    const int frames = argc > 6 ? std::atoi(argv[6]) : 120;
    // Optional second kept range [lo2, hi2) (argv 7, 8).
    const int lo2 = argc > 8 ? std::atoi(argv[7]) : 0;
    const int hi2 = argc > 8 ? std::atoi(argv[8]) : 0;
    const StreamConfig cfg{44100, 2, 320};

    GranuleSpec specs[4];
    for (int gc = 0; gc < 4; ++gc) {
        DumpGranule d;
        if (!readGranule(argv[1], frame, gc, d)) {
            std::fprintf(stderr, "granule %d of frame %d not found\n", gc, frame);
            return 2;
        }
        GranuleSpec& s = specs[gc];
        s.globalGain = d.globalGain;
        s.blockType = 0;  // the probe is for long blocks; the pink stream has no short blocks
        // Scalefactors from the dump (bands 0-20; band 21 has none). MP3_PROBE_NOSF=1 forces zero.
        const bool noSf = std::getenv("MP3_PROBE_NOSF") != nullptr;
        for (int b = 0; b < 21; ++b) s.sf[b] = static_cast<uint8_t>(noSf ? 0 : d.sf[b]);
        s.scalefacCompress = chooseScalefacCompress(s.sf);
        for (int k = 0; k < kGranuleLines; ++k) s.q[k] = ((k >= lo && k < hi) || (k >= lo2 && k < hi2)) ? d.q[k] : 0;
    }

    std::vector<uint8_t> out, frameBytes, info;
    std::size_t total = 0;
    for (int n = 0; n <= frames; ++n) total += audioFrameBytes(cfg, static_cast<uint64_t>(n));
    writeInfoFrame(cfg, static_cast<uint32_t>(frames), static_cast<uint32_t>(total), info);
    out.insert(out.end(), info.begin(), info.end());
    for (int n = 1; n <= frames; ++n) {
        if (!writeLayer3Frame(cfg, static_cast<uint64_t>(n), specs, frameBytes)) {
            std::fprintf(stderr, "frame %d could not be written\n", n);
            return 3;
        }
        out.insert(out.end(), frameBytes.begin(), frameBytes.end());
    }
    std::FILE* f = std::fopen(argv[3], "wb");
    if (!f) return 4;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    std::printf("wrote %s lines [%d,%d) frame %d\n", argv[3], lo, hi, frame);
    return 0;
}


