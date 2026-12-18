// Bit-level writer used by the MPEG-1 Layer III bitstream code.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace enki_mp3::detail {

class BitWriter {
public:
    // Writes the low `bits` bits of `value`, most significant bit first.
    void put(uint32_t value, int bits) {
        for (int i = bits - 1; i >= 0; --i) {
            putBit((value >> i) & 1u);
        }
    }

    void putBit(uint32_t bit) {
        if (bitPos_ % 8 == 0) {
            buf_.push_back(0);
        }
        if (bit) {
            buf_.back() = static_cast<uint8_t>(buf_.back() | (0x80u >> (bitPos_ % 8)));
        }
        ++bitPos_;
    }

    // Reads back bit `i` (0 = first bit written).
    uint32_t bitAt(std::size_t i) const {
        return (buf_[i / 8] >> (7 - (i % 8))) & 1u;
    }

    std::size_t bitCount() const { return bitPos_; }
    const std::vector<uint8_t>& bytes() const { return buf_; }

private:
    std::vector<uint8_t> buf_;
    std::size_t bitPos_ = 0;
};

}  // namespace enki_mp3::detail
