// Probe: does the decoder apply a scalefactor of band 20 to band 21? Band 21 (lines
// 418..575 at 44.1 kHz) has no scalefactor in MPEG-1, so it must use the global gain
// only. Two streams carry the same granules; they differ only in sf[20].
// Stream A: sf[20] = 0. Stream B: sf[20] = 4. Band 20 has no non-zero lines, so a
// decoder that follows the standard gives identical output for A and B.
// Usage: band21_probe <out_a.mp3> <out_b.mp3> <magnitude> [global_gain=170] [mode=0]
// mode 1: stream A has no scalefactors, stream B has sf = b % 5 on all bands and lines in all bands.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "frame_writer.h"
#include "layer3_frame.h"

using namespace enki_mp3::detail;

namespace {

bool writeStream(const char* path, int sfMode, int mag, int gg) {
    const StreamConfig cfg{44100, 1, 128};
    const int frames = 120;
    GranuleSpec spec;
    spec.globalGain = gg;
    for (int b = 0; b < 21; ++b) spec.sf[b] = 0;
    if (sfMode == 1) {
        // Scalefactors on every band, and non-zero lines in every band (mode 1 only).
        for (int b = 0; b < 21; ++b) spec.sf[b] = static_cast<uint8_t>(b % 5);
    } else {
        spec.sf[20] = static_cast<uint8_t>(sfMode);  // mode 0 (A) = 0, mode 4 (B) = 4
    }
    spec.scalefacCompress = chooseScalefacCompress(spec.sf);
    if (spec.scalefacCompress < 0) return false;
    // Magnitudes: a repeating pattern of mag, -mag, 0 over lines 418..439 (band 21 only).
    for (int k = 418; k < 440; ++k) spec.q[k] = (k % 3 == 0) ? mag : ((k % 3 == 1) ? -mag : 0);
    if (sfMode == 1) {
        for (int k = 0; k < 418; k += 2) spec.q[k] = (k % 4 == 0) ? 2 : -1;
    }

    std::vector<uint8_t> out, frame, info;
    std::size_t total = 0;
    for (int n = 0; n <= frames; ++n) total += audioFrameBytes(cfg, static_cast<uint64_t>(n));
    writeInfoFrame(cfg, frames, static_cast<uint32_t>(total), info);
    out.insert(out.end(), info.begin(), info.end());
    GranuleSpec specs[2] = {spec, spec};
    for (int n = 1; n <= frames; ++n) {
        if (!writeLayer3Frame(cfg, static_cast<uint64_t>(n), specs, frame)) return false;
        out.insert(out.end(), frame.begin(), frame.end());
    }
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    const int gg = argc > 4 ? std::atoi(argv[4]) : 170;  // quiet enough to stay under full scale
    const int mag = std::atoi(argv[3]);
    const int mode = argc > 5 ? std::atoi(argv[5]) : 0;  // 0: sf20 0 vs 4; 1: sf on all bands
    if (!writeStream(argv[1], mode == 1 ? 0 : 0, mag, gg) || !writeStream(argv[2], mode == 1 ? 1 : 4, mag, gg)) return 2;
    std::printf("wrote two probe streams\n");
    return 0;
}
