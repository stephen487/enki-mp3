// enki-mp3 in.wav out.mp3 [--bitrate N]
// Reads a 16-bit PCM RIFF/WAVE file (mono or stereo, 44100 or 48000 Hz).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "enki_mp3.h"

namespace {

uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

bool readWav(const std::string& path, int& rate, int& channels, std::vector<float>& pcm) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return false;
    size_t p = 12;
    uint16_t bits = 0, fmt = 0;
    bool haveFmt = false;
    while (p + 8 <= d.size()) {
        const uint32_t sz = le32(&d[p + 4]);
        if (!std::memcmp(&d[p], "fmt ", 4)) {
            fmt = le16(&d[p + 8]);
            channels = le16(&d[p + 10]);
            rate = static_cast<int>(le32(&d[p + 12]));
            bits = le16(&d[p + 22]);
            haveFmt = true;
        } else if (!std::memcmp(&d[p], "data", 4)) {
            if (!haveFmt || (fmt != 1 && fmt != 0xFFFE) || bits != 16) return false;
            const size_t n = std::min<size_t>(sz, d.size() - (p + 8)) / 2;
            pcm.resize(n);
            for (size_t i = 0; i < n; ++i) pcm[i] = static_cast<int16_t>(le16(&d[p + 8 + 2 * i])) / 32768.0f;
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: enki-mp3 in.wav out.mp3 [--bitrate N]\n");
        return 64;
    }
    int bitrate = 192;
    for (int i = 3; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--bitrate")) bitrate = std::atoi(argv[i + 1]);
    }
    int rate = 0, channels = 0;
    std::vector<float> pcm;
    if (!readWav(argv[1], rate, channels, pcm)) {
        std::fprintf(stderr, "input must be 16-bit PCM WAV\n");
        return 1;
    }
    enki_mp3::Encoder enc(rate, channels, bitrate);
    if (!enc.valid()) {
        std::fprintf(stderr, "unsupported rate, channels or bitrate\n");
        return 1;
    }
    enc.encode(pcm.data(), pcm.size() / static_cast<size_t>(channels));
    const std::vector<uint8_t> out = enc.flush();
    if (out.empty()) {
        std::fprintf(stderr, "enki-mp3: encoding real audio is not built yet (analysis filterbank missing); no file written\n");
        return 2;
    }
    std::FILE* o = std::fopen(argv[2], "wb");
    if (!o) return 1;
    std::fwrite(out.data(), 1, out.size(), o);
    std::fclose(o);
    return 0;
}
