// Encoder side of the MPEG-1 Layer III hybrid filterbank, long blocks only:
// frequency inversion, the 36-point MDCT per subband, and the anti-alias
// butterflies. Each is the exact inverse of the decoder stage that undoes it, in
// reverse order:
//   decoder: anti-alias -> IMDCT with overlap -> frequency inversion
//   encoder: frequency inversion -> MDCT with overlap -> anti-alias inverse
// Layout for both spectra and subband samples: index = subband * 18 + line/time.
#pragma once

namespace enki_mp3::detail {

// Self-inverse: negates odd time samples of odd subbands (in place on [576]).
void frequencyInversionEncode(float* subbandTime);

// Forward MDCT for one subband. `in` holds 36 time samples: the previous granule's 18
// followed by the current granule's 18. Writes 18 coefficients.
void mdctLong36(const float in[36], float out[18]);

// Encoder inverse of the 31 anti-alias butterflies between adjacent subbands (in place on [576]).
void antialiasEncode(float* lines);

// Block types of ISO/IEC 11172-3 (block_type): 0 normal, 1 start, 2 short, 3 stop.
constexpr int kBlockNormal = 0;
constexpr int kBlockStart = 1;
constexpr int kBlockShort = 2;
constexpr int kBlockStop = 3;

// Forward transform of one subband for any block type, with the ISO windows. Long types
// (0, 1, 3) use the 36-point MDCT with their window. Short (2) uses three 12-point MDCTs at
// offsets 6, 12, 18 of the 36 samples, and the 18 outputs are interleaved as out[3k + w]
// (k = line in the subband, w = window), the layout the decoder holds after its reorder.
void mdctBlock36(const float in[36], float out[18], int blockType);

// Legal block-type successions (window shapes must overlap-add): 0 -> {0,1}, 1 -> {2},
// 2 -> {2,3}, 3 -> {0,1}.
bool blockSuccessionLegal(int previous, int next);

}  // namespace enki_mp3::detail
