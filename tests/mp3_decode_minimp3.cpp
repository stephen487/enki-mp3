// Second referee: decodes an MP3 with minimp3 (CC0, test referee only) to raw float32
// interleaved PCM at full scale 1.0. Usage: mp3_decode_minimp3 in.mp3 out.f32
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "third_party/minimp3/minimp3.h"

#include <cstdio>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    std::FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    std::size_t got;
    while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + got);
    std::fclose(f);

    std::FILE* out = std::fopen(argv[2], "wb");
    if (!out) return 3;
    mp3dec_t dec;
    mp3dec_init(&dec);
    mp3dec_frame_info_t info;
    std::vector<float> pcm(MINIMP3_MAX_SAMPLES_PER_FRAME);
    std::size_t pos = 0;
    long frames = 0, samples = 0, errors = 0;
    int rate = 0, channels = 0;
    while (pos < data.size()) {
        const int n = mp3dec_decode_frame(&dec, data.data() + pos, static_cast<int>(data.size() - pos), pcm.data(), &info);
        if (info.frame_bytes == 0) break;
        pos += static_cast<std::size_t>(info.frame_bytes);
        if (n > 0) {
            std::fwrite(pcm.data(), sizeof(float), static_cast<std::size_t>(n) * info.channels, out);
            samples += n;
            frames++;
            rate = info.hz;
            channels = info.channels;
        } else {
            errors++;
        }
    }
    std::fclose(out);
    std::printf("rate=%d channels=%d frames=%ld samples=%ld errors=%ld\n", rate, channels, frames, samples, errors);
    return 0;
}
