// Bitstream tests. Writes generated streams into the directory given as argv[1]
// so that tests/decode_mf.exe (Media Foundation referee) can decode them.
//
// Checks done here (no decoder needed):
//   - exact CBR size: file bytes == floor((frames+1) * 144000 * kbps / fs)
//   - every audio frame starts with a valid MPEG-1 Layer III header
//   - Info frame carries the frame count and total byte size
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "enki_mp3.h"
#include "../src/frame_writer.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

bool headerOk(const uint8_t* h, int sr, int ch, int kbps) {
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    if (((h[1] >> 3) & 3) != 3) return false;   // MPEG-1
    if (((h[1] >> 1) & 3) != 1) return false;   // Layer III
    if ((h[1] & 1) != 1) return false;          // no CRC
    const int srIdx = (h[2] >> 2) & 3;
    if (sr == 44100 && srIdx != 0) return false;
    if (sr == 48000 && srIdx != 1) return false;
    const int mode = (h[3] >> 6) & 3;
    if (ch == 1 && mode != 3) return false;
    if (ch == 2 && mode == 3) return false;
    static const int table[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    return table[(h[2] >> 4) & 15] == kbps;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int rates[] = {44100, 48000};
    const int chans[] = {1, 2};
    const int kbps[] = {128, 192, 256, 320};
    const double seconds = 30.0;

    for (int sr : rates) {
        for (int ch : chans) {
            for (int br : kbps) {
                const size_t frames = static_cast<size_t>(seconds * sr);
                std::vector<float> silence(frames * static_cast<size_t>(ch), 0.0f);
                enki_mp3::Encoder enc(sr, ch, br);
                enc.encode(silence.data(), frames);
                const std::vector<uint8_t> out = enc.flush();

                // Encoder tail: two extra granules for the filterbank and hybrid delay (see Encoder::flush).
                const uint64_t granulesIn = (frames + 575) / 576;
                const uint64_t audioFrames = (granulesIn + 2 + 1) / 2;
                const uint64_t expectBytes = (audioFrames + 1) * 144000ull * static_cast<uint64_t>(br) / sr;
                char name[256];
                std::snprintf(name, sizeof name, "%s/silent_%d_%dch_%dk.mp3", dir.c_str(), sr, ch, br);
                std::FILE* f = std::fopen(name, "wb");
                if (f) {
                    std::fwrite(out.data(), 1, out.size(), f);
                    std::fclose(f);
                }
                char what[256];
                std::snprintf(what, sizeof what, "CBR size exact %d Hz %dch %d kbps (%zu bytes)", sr, ch, br, out.size());
                check(out.size() == expectBytes, what);

                // Frame-by-frame header scan.
                bool allHeaders = true;
                size_t pos = 0;
                uint64_t n = 0;
                while (pos + 4 <= out.size()) {
                    if (!headerOk(&out[pos], sr, ch, br)) { allHeaders = false; break; }
                    const bool padded = (out[pos + 2] >> 1) & 1;
                    const size_t base = 144000ull * static_cast<size_t>(br) / static_cast<size_t>(sr);
                    pos += base + (padded ? 1 : 0);
                    ++n;
                }
                std::snprintf(what, sizeof what, "all %llu frame headers valid %d Hz %dch %d kbps",
                              static_cast<unsigned long long>(n), sr, ch, br);
                check(allHeaders && pos == out.size(), what);

                // Info frame: tag at 4 + side info bytes; frame count excludes the Info frame.
                const size_t at = 4 + (ch == 2 ? 32 : 17);
                const bool tagOk = out.size() > at + 16 && std::memcmp(&out[at], "Info", 4) == 0;
                const uint32_t infoFrames = tagOk ? (uint32_t(out[at + 8]) << 24 | uint32_t(out[at + 9]) << 16 |
                                                     uint32_t(out[at + 10]) << 8 | out[at + 11]) : 0;
                const uint32_t infoBytes = tagOk ? (uint32_t(out[at + 12]) << 24 | uint32_t(out[at + 13]) << 16 |
                                                    uint32_t(out[at + 14]) << 8 | out[at + 15]) : 0;
                std::snprintf(what, sizeof what, "Info tag frames=%llu bytes=%zu %d Hz %dch %d kbps",
                              static_cast<unsigned long long>(audioFrames), out.size(), sr, ch, br);
                check(tagOk && infoFrames == audioFrames && infoBytes == out.size(), what);
            }
        }
    }
    // Determinism: identical input gives byte-identical output.
    {
        std::vector<float> silence(44100 * 2, 0.0f);
        enki_mp3::Encoder a(44100, 2, 192), b(44100, 2, 192);
        a.encode(silence.data(), 44100);
        b.encode(silence.data(), 44100);
        check(a.flush() == b.flush(), "determinism: identical input, identical bytes");
    }
    // Real audio is accepted by default (guard lifted 18 Dec after every audio mark passed): a tone
    // gives a stream as long as silence of the same length gives. The refusal path still works when
    // switched back on for testing, so the guard cannot silently turn audio into nothing.
    {
        std::vector<float> tone(44100 * 2), quiet(44100 * 2, 0.0f);
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * std::sin(0.1f * static_cast<float>(i));
        enki_mp3::Encoder e(44100, 2, 192), z(44100, 2, 192);
        e.encode(tone.data(), 44100);
        z.encode(quiet.data(), 44100);
        const auto te = e.flush();
        check(!te.empty() && te.size() == z.flush().size(), "real audio accepted: same CBR stream length as silence");
        enki_mp3::detail::setAudioEnabledForTesting(false);
        enki_mp3::Encoder r(44100, 2, 192);
        r.encode(tone.data(), 44100);
        check(r.flush().empty(), "refusal path still refuses when switched on for testing");
        enki_mp3::detail::setAudioEnabledForTesting(true);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
