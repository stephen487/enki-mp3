#include "enki_mp3.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame_writer.h"
#include "hybrid.h"
#include "layer3_frame.h"
#include "polyphase.h"
#include "quantiser.h"

namespace enki_mp3 {

using namespace detail;

namespace {
// Real audio is on: every pre-registered audio mark passed (MP3_LOG.md, round 8 + ops ruling 18 Dec).
// The refusal path is kept behind detail::setAudioEnabledForTesting(false) for the test that proves it.
bool gAudioEnabled = true;

// Joint-stereo policy: 0 = choose per frame by perceptual entropy, 1 = always mid/side,
// -1 = never. The test driver sets it; the default is 0.
int gMidSidePolicy = 0;

// Allowed-noise model: 1 = psychoacoustic threshold (masking + absolute threshold),
// 0 = fixed noise target 20 dB below each band's energy (the first encoder).
int gThresholdModel = 1;

// Block switching: 0 = long blocks only (default: attack mode is not yet proven, see MP3_LOG.md),
// 1 = attack detection, 2 = every granule short (test of the short path).
int gBlockMode = 0;

// Encoder lowpass in Hz: -1 = the default table (lowpassHzFor), 0 = none, >0 = that cutoff (test driver, MP3_LOWPASS).
int gLowpassHz = -1;

// Test hook: path of the granule spectrum dump (empty = off).
std::string gSpecDumpPath;

// Test hook (step 3): quantised lines in [gZeroLo, gZeroHi) are zeroed before coding. 0,0 = off.
int gZeroLo = 0;
int gZeroHi = 0;

// Default lowpass per configuration. Round 7 ops ruling ("ops ruling, 18 Dec 02:20", MP3_LOG.md):
// the lowpass is needed only for stereo 128 kbps (the round 5 M-A failures). Stereo 192/256/320 and
// all mono configs: no cutoff. The round 6 sweep rule had chosen 15.5 kHz at every bitrate; that was
// an ops brief error and is superseded by the ruling.
int lowpassHzFor(int channels, int kbps) {
    return (channels == 2 && kbps == 128) ? 15500 : 0;
}
}  // namespace

namespace detail {
void setAudioEnabledForTesting(bool on) { gAudioEnabled = on; }
void setMidSidePolicyForTesting(int policy) { gMidSidePolicy = policy; }
void setThresholdModelForTesting(int model) { gThresholdModel = model; }
void setBlockModeForTesting(int mode) { gBlockMode = mode; }
void setLowpassForTesting(int hz) { gLowpassHz = hz; }
void setSpecDumpForTesting(const char* path) { gSpecDumpPath = path ? path : ""; }
void setZeroLinesForTesting(int lo, int hi) {
    gZeroLo = lo;
    gZeroHi = hi;
}
}  // namespace detail

namespace {

// Per-band noise target (dB below band energy) used for the distortion loop.
constexpr double kNoiseTargetDb = 20.0;

// minimp3's dequantised value is 2^-1 times the ISO formula of the quantiser (its
// BITS_DEQUANTIZER_OUT = -1; measured in tests/quant_proof.cpp: C = 0.5 exactly). The
// hybrid and synthesis stages are in minimp3's units, so the quantiser input is the
// spectrum times 2 to decode back at unity gain.
constexpr double kQuantInputScale = 2.0;

// Reservoir limit of MPEG-1 Layer III: main_data_begin is a 9-bit byte count.
constexpr std::size_t kMaxReservoirBytes = 511;

// One granule/channel ready for quantisation: the quantiser input (scaled spectrum),
// the allowed noise per band, and its perceptual entropy (bits of demand). The pool of
// the frame is shared out in proportion to the entropy.
struct GranuleQuantInput {
    float qin[kGranuleLines];   // bitstream order (short blocks: sfb, window, line)
    double allowed[39];         // per bitstream band
    double pe;
    int blockType = 0;
};

// Bits of demand: sum over bands of width * log2(1 + energy / allowed noise).
double perceptualEntropy(const float* x, const uint8_t* widths, int nBands, const double* allowed) {
    double pe = 0.0;
    int start = 0;
    for (int b = 0; b < nBands; ++b) {
        double e = 0.0;
        for (int k = start; k < start + widths[b]; ++k) e += static_cast<double>(x[k]) * x[k];
        const double n = allowed[b] > 0.0 ? allowed[b] : 1e-30;
        pe += widths[b] * std::log2(1.0 + e / n);
        start += widths[b];
    }
    return pe;
}

// Psychoacoustic model constants. The threshold is per line in quantiser units.
constexpr double kMaskingOffsetDb = 5.5;      // noise-like masker: masked when 5.5 dB below it
constexpr double kWhiteNoisePerLine = 0.003462;  // measured (scratch probe): per-line energy of unit-variance white noise
constexpr double kFullScaleDbSpl = 96.0;      // 0 dBFS sine is taken as 96 dB SPL

// Per band: Bark centre, absolute threshold per line, and the spreading matrix.
struct BandModel {
    double absThreshold[22];          // per line, quantiser units
    double spread[22][22];            // linear power spreading from masker band i to band b
};

double barkOf(double f) {
    return 13.0 * std::atan(0.00076 * f) + 3.5 * std::atan((f / 7500.0) * (f / 7500.0));
}

// Terhardt's absolute threshold of hearing, dB SPL.
double athDbSpl(double f) {
    const double k = f / 1000.0;
    return 3.64 * std::pow(k, -0.8) - 6.5 * std::exp(-0.6 * (k - 3.3) * (k - 3.3)) + 0.001 * std::pow(k, 4.0);
}

// Schroeder spreading function (dB) from a masker dz Bark away.
double spreadingDb(double dz) {
    const double u = dz + 0.474;
    return 15.81 + 7.5 * u - 17.5 * std::sqrt(1.0 + u * u);
}

// Model over `n` bands of widths `sfb` on a spectrum of `linesTotal` lines (576 long, 192 per short window).
BandModel makeBandModel(const uint8_t* sfb, int n, int linesTotal, int sampleRate) {
    BandModel m{};
    double z[22];
    int start = 0;
    for (int b = 0; b < n; ++b) {
        const double centre = start + sfb[b] / 2.0;                       // line index
        const double f = (centre + 0.5) * (sampleRate / 2.0) / linesTotal;  // Hz
        z[b] = barkOf(f);
        m.absThreshold[b] = kWhiteNoisePerLine * std::pow(10.0, (athDbSpl(f) - kFullScaleDbSpl) / 10.0);
        start += sfb[b];
    }
    for (int b = 0; b < n; ++b) {
        for (int i = 0; i < n; ++i) {
            m.spread[b][i] = std::pow(10.0, spreadingDb(z[b] - z[i]) / 10.0);
        }
    }
    return m;
}

// The two band models of one sample rate: index 0 long (22 bands), 1 short (13 scalefactor bands per window).
struct Models {
    BandModel model[2];
    int sampleRate = 44100;
    explicit Models(int rate) : sampleRate(rate) {
        model[0] = makeBandModel(sfbLongFor(rate), 22, kGranuleLines, rate);
        model[1] = makeBandModel(sfbShortFor(rate), 13, kGranuleLines / 3, rate);
    }
};

// Fills one granule/channel: allowed noise per bitstream band and its perceptual entropy.
// Long blocks: model band = band. Short blocks: the 39 bands (sfb x window) use the model of their
// scalefactor band, with energies summed over the three windows.
void fillAllowed(GranuleQuantInput& q, const Models& models) {
    const bool shortBlock = q.blockType == 2;
    const uint8_t* widths = sfbWidthsFor(models.sampleRate, q.blockType);
    const int nBands = bandCountFor(q.blockType);
    const int nModel = shortBlock ? 13 : 22;
    const BandModel& model = models.model[shortBlock ? 1 : 0];
    // Model band of each bitstream band.
    int modelOf[39];
    for (int b = 0; b < nBands; ++b) modelOf[b] = shortBlock ? b / 3 : b;
    double energy[22] = {};
    double lines[22] = {};
    int start = 0;
    for (int b = 0; b < nBands; ++b) {
        double e = 0.0;
        for (int k = start; k < start + widths[b]; ++k) e += static_cast<double>(q.qin[k]) * q.qin[k];
        energy[modelOf[b]] += e;
        lines[modelOf[b]] += widths[b];
        start += widths[b];
    }
    double threshold[22];
    // Per model band: energy per line, then the threshold (masking and absolute, or the fixed target).
    double perLine[22];
    for (int m = 0; m < nModel; ++m) perLine[m] = lines[m] > 0.0 ? energy[m] / lines[m] : 0.0;
    for (int m = 0; m < nModel; ++m) {
        if (gThresholdModel == 0) {
            threshold[m] = perLine[m] * std::pow(10.0, -kNoiseTargetDb / 10.0);
            continue;
        }
        // Masking threshold from every model band's energy, spread across the Bark scale.
        double masked = 0.0;
        for (int i = 0; i < nModel; ++i) masked += perLine[i] * model.spread[m][i];
        masked *= std::pow(10.0, -kMaskingOffsetDb / 10.0);
        threshold[m] = std::max(masked, model.absThreshold[m]);
    }
    for (int b = 0; b < nBands; ++b) q.allowed[b] = threshold[modelOf[b]] * widths[b];
    q.pe = perceptualEntropy(q.qin, widths, nBands, q.allowed);
}

// Gathers the 2 granules x channels of frame n, index gr * ch + c (plain L/R).
std::vector<GranuleQuantInput> gatherGranules(const std::vector<float>& lines, const std::vector<int>& types,
                                              int ch, std::size_t n, const Models& models) {
    std::vector<GranuleQuantInput> out(static_cast<std::size_t>(kGranulesPerFrame * ch));
    for (int gr = 0; gr < kGranulesPerFrame; ++gr) {
        for (int c = 0; c < ch; ++c) {
            const std::size_t g = n * kGranulesPerFrame + static_cast<std::size_t>(gr);
            const float* src = &lines[(g * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)) * kGranuleLines];
            GranuleQuantInput& q = out[static_cast<std::size_t>(gr * ch + c)];
            q.blockType = types[g];
            std::memcpy(q.qin, src, sizeof(q.qin));
            fillAllowed(q, models);
        }
    }
    return out;
}

// Mid/side candidate for a stereo frame (in[gr * 2 + 0] = L, in[gr * 2 + 1] = R):
// M = (L + R) / sqrt2 and S = (L - R) / sqrt2. Both are orthonormal, so the noise
// left in L and R is the mean of the noise in M and S. Each of M and S therefore
// gets the smaller of the L and R allowances.
std::vector<GranuleQuantInput> midSideCandidate(const std::vector<GranuleQuantInput>& lr, const Models& models) {
    const double r2 = std::sqrt(0.5);
    std::vector<GranuleQuantInput> ms(lr.size());
    for (int gr = 0; gr < kGranulesPerFrame; ++gr) {
        const GranuleQuantInput& l = lr[static_cast<std::size_t>(gr * 2)];
        const GranuleQuantInput& r = lr[static_cast<std::size_t>(gr * 2 + 1)];
        GranuleQuantInput& m = ms[static_cast<std::size_t>(gr * 2)];
        GranuleQuantInput& s = ms[static_cast<std::size_t>(gr * 2 + 1)];
        // Both channels of a granule share the block type (the encoder decides it per granule).
        m.blockType = l.blockType;
        s.blockType = l.blockType;
        for (int k = 0; k < kGranuleLines; ++k) {
            m.qin[k] = static_cast<float>((l.qin[k] + r.qin[k]) * r2);
            s.qin[k] = static_cast<float>((l.qin[k] - r.qin[k]) * r2);
        }
        fillAllowed(m, models);
        fillAllowed(s, models);
        const int nBands = bandCountFor(l.blockType);
        for (int b = 0; b < nBands; ++b) {
            const double allowed = std::min(l.allowed[b], r.allowed[b]);
            m.allowed[b] = allowed;
            s.allowed[b] = allowed;
        }
        const uint8_t* widths = sfbWidthsFor(models.sampleRate, l.blockType);
        m.pe = perceptualEntropy(m.qin, widths, nBands, m.allowed);
        s.pe = perceptualEntropy(s.qin, widths, nBands, s.allowed);
    }
    return ms;
}

double totalPe(const std::vector<GranuleQuantInput>& in) {
    double t = 0.0;
    for (const GranuleQuantInput& q : in) t += q.pe;
    return t;
}

// Attack detection (block switching). Slot energies are summed over the subbands and channels. Granule g is
// short when one of its 18 time slots has at least kAttackRatio times the mean slot energy of the 8 slots
// before it, and at least kAttackFloor.
constexpr double kAttackRatio = 10.0;
constexpr double kAttackFloor = 1e-7;

// Block type per granule, shared by both channels. Short granules are bracketed by start and stop
// granules: a start (1) precedes each short run, a stop (3) follows it. A single normal granule between
// two short ones is made short, so that every succession is legal (blockSuccessionLegal).
std::vector<int> decideBlockTypes(const std::vector<std::vector<double>>& sub, std::size_t granules) {
    if (gBlockMode == 0) return std::vector<int>(granules, 0);
    if (gBlockMode == 2) return std::vector<int>(granules, 2);
    const std::size_t slots = granules * 18;
    std::vector<double> energy(slots, 0.0);
    for (const std::vector<double>& ch : sub) {
        for (std::size_t t = 0; t < slots; ++t) {
            for (int k = 0; k < 32; ++k) energy[t] += ch[t * 32 + static_cast<std::size_t>(k)] * ch[t * 32 + static_cast<std::size_t>(k)];
        }
    }
    std::vector<int> shortFlag(granules, 0);
    for (std::size_t g = 0; g < granules; ++g) {
        for (std::size_t t = g * 18; t < g * 18 + 18; ++t) {
            const std::size_t from = t >= 8 ? t - 8 : 0;
            double before = 0.0;
            for (std::size_t s = from; s < t; ++s) before += energy[s];
            const double mean = t > from ? before / static_cast<double>(t - from) : 0.0;
            if (energy[t] >= kAttackFloor && energy[t] >= kAttackRatio * mean) shortFlag[g] = 1;
        }
    }
    for (std::size_t g = 1; g + 1 < granules; ++g) {
        if (!shortFlag[g] && shortFlag[g - 1] && shortFlag[g + 1]) shortFlag[g] = 1;
    }
    std::vector<int> types(granules, 0);
    for (std::size_t g = 0; g < granules; ++g) {
        if (shortFlag[g]) types[g] = 2;
        else if (g + 1 < granules && shortFlag[g + 1]) types[g] = 1;
        else if (g > 0 && shortFlag[g - 1]) types[g] = 3;
        else types[g] = 0;
    }
    return types;
}

// Lowpass: zeroes every line whose centre frequency lies above fc. Long line k centres at (k + 0.5) * sr / 1152;
// short line f (index 3 * f + w in the hybrid layout) centres at (f + 0.5) * sr / 384.
void applyLowpass(float* post, int type, int sampleRate, int fc) {
    if (type == kBlockShort) {
        for (int f = 0; f < kGranuleLines / 3; ++f) {
            if ((f + 0.5) * sampleRate / 384.0 > fc) {
                for (int w = 0; w < 3; ++w) post[3 * f + w] = 0.0f;
            }
        }
    } else {
        for (int k = 0; k < kGranuleLines; ++k) {
            if ((k + 0.5) * sampleRate / 1152.0 > fc) post[k] = 0.0f;
        }
    }
}

// Short-block lines leave the hybrid stage in the decoder's reorder layout (index 3 * f + w, f = frequency
// line 0..191). The bitstream carries them band by band: sfb, then window, then line.
void toBitstreamOrder(const float* post, int sampleRate, float* bs) {
    const uint8_t* widths = sfbShortFor(sampleRate);
    int f0 = 0, pos = 0;
    for (int sfb = 0; sfb < 13; ++sfb) {
        const int len = widths[sfb];
        for (int w = 0; w < 3; ++w) {
            for (int i = 0; i < len; ++i) bs[pos++] = post[3 * (f0 + i) + w];
        }
        f0 += len;
    }
}

}  // namespace

Encoder::Encoder(int sampleRate, int channels, int bitrateKbps)
    : sampleRate_(sampleRate),
      channels_(channels),
      bitrateKbps_(bitrateKbps),
      valid_((sampleRate == 44100 || sampleRate == 48000) && (channels == 1 || channels == 2) &&
             detail::bitrateIndexFor(bitrateKbps) >= 0) {}

void Encoder::encode(const float* interleaved, std::size_t frames) {
    if (!valid_) return;
    pcm_.insert(pcm_.end(), interleaved, interleaved + frames * static_cast<std::size_t>(channels_));
}

std::vector<uint8_t> Encoder::flush() {
    if (!valid_) return {};
    const StreamConfig cfg{sampleRate_, channels_, bitrateKbps_};
    const int ch = channels_;
    if (!gAudioEnabled) {
        for (float x : pcm_) {
            if (x != 0.0f) {
                pcm_.clear();
                valid_ = false;
                return {};
            }
        }
    }
    const std::size_t pcmFrames = pcm_.size() / static_cast<std::size_t>(ch);

    // Whole frames (2 granules of 576 lines). The tail covers the filterbank delay,
    // so the last input samples leave the synthesis.
    const std::size_t granulesIn = (pcmFrames + kGranuleLines - 1) / kGranuleLines;
    const std::size_t granules = granulesIn + 2;  // filterbank tail: 512-tap window
    const std::size_t audioFrames = (granules + kGranulesPerFrame - 1) / kGranulesPerFrame;
    const std::size_t totalGranules = audioFrames * kGranulesPerFrame;
    const std::size_t slots = totalGranules * 18;
    const std::size_t padded = slots * 32;
    const Models models(sampleRate_);

    // 1. Polyphase analysis per channel: subband samples sub[c][slot * 32 + k].
    std::vector<std::vector<double>> sub(static_cast<std::size_t>(ch), std::vector<double>(padded, 0.0));
    for (int c = 0; c < ch; ++c) {
        std::vector<double> x(padded, 0.0);
        for (std::size_t i = 0; i < pcmFrames; ++i) {
            x[i] = static_cast<double>(pcm_[i * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)]);
        }
        PolyphaseAnalysis ana;
        for (std::size_t t = 0; t < slots; ++t) {
            double out[32];
            ana.process(&x[t * 32], out);
            std::memcpy(&sub[static_cast<std::size_t>(c)][t * 32], out, sizeof(out));
        }
    }

    // 2. Hybrid stage per granule (frequency inversion, MDCT-36 with overlap, anti-alias).
    //    lines[(g * ch + c) * 576 + k], scaled to the quantiser input domain.
    const std::vector<int> types = decideBlockTypes(sub, totalGranules);
    const int lowpass = gLowpassHz >= 0 ? gLowpassHz : lowpassHzFor(ch, bitrateKbps_);
    std::vector<float> lines(totalGranules * static_cast<std::size_t>(ch) * kGranuleLines, 0.0f);
    std::vector<std::vector<float>> overlap(static_cast<std::size_t>(ch), std::vector<float>(576, 0.0f));
    for (std::size_t g = 0; g < totalGranules; ++g) {
        const int type = types[g];
        for (int c = 0; c < ch; ++c) {
            float subTime[576];
            for (int k = 0; k < 32; ++k) {
                for (int s = 0; s < 18; ++s) {
                    subTime[k * 18 + s] = static_cast<float>(sub[static_cast<std::size_t>(c)][(g * 18 + s) * 32 + k]);
                }
            }
            frequencyInversionEncode(subTime);
            float post[576];
            for (int k = 0; k < 32; ++k) {
                float in36[36];
                std::memcpy(in36, &overlap[static_cast<std::size_t>(c)][k * 18], 18 * sizeof(float));
                std::memcpy(in36 + 18, &subTime[k * 18], 18 * sizeof(float));
                mdctBlock36(in36, &post[k * 18], type);
            }
            if (type != kBlockShort) antialiasEncode(post);
            if (lowpass > 0) applyLowpass(post, type, sampleRate_, lowpass);
            float* out = &lines[(g * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)) * kGranuleLines];
            if (type == kBlockShort) toBitstreamOrder(post, sampleRate_, out);
            else std::memcpy(out, post, sizeof(post));
            std::memcpy(overlap[static_cast<std::size_t>(c)].data(), &subTime[0], 576 * sizeof(float));
            for (int k = 0; k < kGranuleLines; ++k) out[k] = static_cast<float>(kQuantInputScale * out[k]);
        }
    }

    // 3. Frames in order, with the bit reservoir. The main-data stream holds every granule's
    //    bits at its stream position: frame n owns the stream bits [absBits, absBits + area),
    //    and its granule data may start up to 511 bytes earlier, inside earlier frames' areas.
    BitWriter main;
    std::size_t endBits = 0;   // stream position just after the last written granule
    std::size_t absBits = 0;   // start of this frame's own main-data area
    std::vector<FramePlan> plans(audioFrames);
    std::vector<std::size_t> areaStart(audioFrames, 0);
    for (std::size_t n = 0; n < audioFrames; ++n) {
        const std::size_t area = frameAreaBytes(cfg, n + 1);
        const std::size_t areaBits = area * 8;
        areaStart[n] = absBits;
        const std::size_t reservoirBytes = std::min<std::size_t>(kMaxReservoirBytes, (absBits - endBits) / 8);
        const std::size_t startBit = absBits - 8 * reservoirBytes;
        while (main.bitCount() < startBit) main.putBit(0);
        const std::size_t avail = areaBits + 8 * reservoirBytes;
        FramePlan& fp = plans[n];
        fp.mainDataBegin = static_cast<uint32_t>(reservoirBytes);

        // Quantiser inputs for the two granules: plain L/R, or mid/side when it is cheaper.
        std::vector<GranuleQuantInput> in = gatherGranules(lines, types, ch, n, models);
        fp.midSide = false;
        if (ch == 2 && gMidSidePolicy != -1) {
            std::vector<GranuleQuantInput> ms = midSideCandidate(in, models);
            if (gMidSidePolicy == 1 || totalPe(ms) < totalPe(in)) {
                in = ms;
                fp.midSide = true;
            }
        }

        std::size_t pool = avail;
        double remainingPe = 0.0;
        for (const GranuleQuantInput& q : in) remainingPe += q.pe;
        for (int gc = 0; gc < kGranulesPerFrame * ch; ++gc) {
            const GranuleQuantInput& q = in[static_cast<std::size_t>(gc)];
            const int left = kGranulesPerFrame * ch - gc;
            const double share = remainingPe > 0.0 ? q.pe / remainingPe : 1.0 / left;
            long budget = static_cast<long>(static_cast<double>(pool) * share);
            budget = std::min<long>(budget, 4095);  // part2_3_length is a 12-bit field
            QuantResult res;
            const uint8_t* widths = sfbWidthsFor(sampleRate_, q.blockType);
            if (!quantiseGranule(q.qin, widths, q.allowed, static_cast<int>(budget), res, q.blockType)) {
                throw std::runtime_error("enki_mp3: granule could not be quantised");
            }
            for (int k = gZeroLo; k < gZeroHi && k < kGranuleLines; ++k) res.spec.q[k] = 0;  // test hook (step 3)
            const int bits = appendGranuleMain(main, res.spec, widths, fp.huff[gc]);
            if (bits < 0 || bits > 4095) throw std::runtime_error("enki_mp3: granule could not be coded");
            fp.spec[gc] = res.spec;
            fp.part23[gc] = bits;
            pool = bits <= static_cast<int>(pool) ? pool - static_cast<std::size_t>(bits) : 0;
            remainingPe -= q.pe;
        }
        endBits = main.bitCount();
        if (endBits > absBits + areaBits) throw std::runtime_error("enki_mp3: main data overflows the frame");
        absBits += areaBits;
    }

    if (!gSpecDumpPath.empty()) {
        std::FILE* d = std::fopen(gSpecDumpPath.c_str(), "w");
        if (d) {
            for (std::size_t n = 0; n < audioFrames; ++n) {
                for (int gc = 0; gc < kGranulesPerFrame * ch; ++gc) {
                    const GranuleSpec& g = plans[n].spec[gc];
                    std::fprintf(d, "%zu %d %d %d %d %d %d", n, gc, plans[n].midSide ? 1 : 0, g.blockType, g.globalGain,
                                 plans[n].part23[gc], plans[n].huff[gc].bigValues);
                    for (int b = 0; b < 21; ++b) std::fprintf(d, " %d", static_cast<int>(g.sf[b]));
                    std::fprintf(d, "\n");
                    for (int k = 0; k < kGranuleLines; ++k) std::fprintf(d, "%d%c", g.q[k], k + 1 < kGranuleLines ? ' ' : '\n');
                }
            }
            std::fclose(d);
        }
    }

    // 4. Frames: Info header in slot 0, audio frames in slots 1..N.
    std::vector<uint8_t> stream;
    std::vector<uint8_t> info;
    std::size_t total = audioFrameBytes(cfg, 0);  // the Info frame itself
    for (std::size_t n = 0; n < audioFrames; ++n) total += audioFrameBytes(cfg, n + 1);
    writeInfoFrame(cfg, static_cast<uint32_t>(audioFrames), static_cast<uint32_t>(total), info);
    stream.insert(stream.end(), info.begin(), info.end());

    std::vector<uint8_t> frame;
    for (std::size_t n = 0; n < audioFrames; ++n) {
        if (!writeFramePlanned(cfg, n + 1, plans[n], main, areaStart[n], frame)) {
            throw std::runtime_error("enki_mp3: frame could not be coded");
        }
        stream.insert(stream.end(), frame.begin(), frame.end());
    }
    pcm_.clear();
    valid_ = false;
    return stream;
}

}  // namespace enki_mp3
