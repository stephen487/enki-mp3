// enki_mp3: a small, dependency-free MPEG-1 Layer III (MP3) encoder.
// Constant bitrate only. See README.md for the scope and the measured quality.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace enki_mp3 {

class Encoder {
public:
    // sampleRate: 44100 or 48000. channels: 1 or 2. bitrateKbps: 128..320 (CBR table).
    Encoder(int sampleRate, int channels, int bitrateKbps);

    // Buffers interleaved float PCM in [-1, 1]. Nothing is returned until flush().
    void encode(const float* interleaved, std::size_t frames);

    // Encodes everything buffered and returns the complete MP3 file.
    // The encoder is then spent; create a new one for another file.
    std::vector<uint8_t> flush();

    // Returns false if the configuration is not supported.
    bool valid() const { return valid_; }

private:
    int sampleRate_;
    int channels_;
    int bitrateKbps_;
    bool valid_;
    std::vector<float> pcm_;  // interleaved, buffered until flush()
};

}  // namespace enki_mp3
