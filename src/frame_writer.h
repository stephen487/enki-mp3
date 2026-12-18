// MPEG-1 Layer III frame layout: header, side information, main data,
// padding for exact CBR averages, and the Xing/Info header frame.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace enki_mp3::detail {

// Test hook: enables the real-audio path in Encoder::flush (default off until the audio marks pass).
void setAudioEnabledForTesting(bool on);

// Test hook: joint stereo policy. 0 = per frame by perceptual entropy (default),
// 1 = mid/side on every frame, -1 = never mid/side.
void setMidSidePolicyForTesting(int policy);

// Test hook: allowed-noise model. 1 = psychoacoustic threshold (default), 0 = fixed 20 dB.
void setThresholdModelForTesting(int model);

// Test hook: block switching. 1 = attack detection (default), 0 = long blocks only, 2 = all granules short.
void setBlockModeForTesting(int mode);

// Test hook: encoder lowpass in Hz (0 = none). Lines whose centre frequency lies above it are zeroed before quantisation.
void setLowpassForTesting(int hz);

// Test hook: writes every granule's quantised spectrum (one header line, then 576 values) to this path in flush.
// Empty string = off (default).
void setSpecDumpForTesting(const char* path);

// Test hook (step 3): zeroes quantised lines [lo, hi) of every granule before coding. 0, 0 = off.
void setZeroLinesForTesting(int lo, int hi);

constexpr int kGranuleLines = 576;
constexpr int kGranulesPerFrame = 2;
constexpr int kSamplesPerFrame = 1152;

struct StreamConfig {
    int sampleRate = 44100;  // 44100 or 48000
    int channels = 2;        // 1 or 2
    int bitrateKbps = 128;   // 128..320 (MPEG-1 Layer III CBR table)
};

// Returns the MPEG-1 Layer III bitrate index for a CBR rate, or -1.
int bitrateIndexFor(int kbps);

// Byte length of audio frame `frameIndex` including its padding slot.
// The padding rule keeps the running average exactly at the CBR rate.
std::size_t audioFrameBytes(const StreamConfig& cfg, uint64_t frameIndex);

// Quantised spectra for one frame, index = ((gr * channels) + ch) * 576 + k.
// Magnitudes must currently be 0 or 1 (see kMaxMagnitudeSupported).
constexpr int kMaxMagnitudeSupported = 1;

// Writes one audio frame. Returns false if the spectra cannot be coded
// (magnitude too large for the tables that are proven so far).
// `bigValues` pairs use table 1; the rest of the non-zero lines use count1 table B.
bool writeAudioFrame(const StreamConfig& cfg, uint64_t frameIndex,
                     const int* spectra, std::vector<uint8_t>& out, int bigValues = 0);

// Writes the Info header frame (silent audio, Xing tag "Info" with the
// audio frame count and total stream size). Byte length is frame 0's length.
void writeInfoFrame(const StreamConfig& cfg, uint32_t audioFrames,
                    uint32_t totalBytes, std::vector<uint8_t>& out);

}  // namespace enki_mp3::detail
