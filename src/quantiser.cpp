#include "quantiser.h"

#include <cmath>
#include <cstdlib>

#include "frame_writer.h"

namespace enki_mp3::detail {
namespace {
bool gScalefactorsEnabled = true;  // test hook, see setScalefactorsEnabledForTesting

constexpr int kMaxSf = 15;      // 4-bit scalefactor field (slen1 bands)
constexpr int kMaxSfHigh = 7;   // 3-bit field (slen2 bands, slen2 <= 3 in the table)
constexpr int kMaxOuter = 16;

// Band layout of one granule: long 22 bands (21 scalefactors, slen1 for bands 0..10), short 39 bands
// (36 scalefactors, slen1 for bands 0..17 = sfb 0..5 x 3 windows).
struct Layout {
    int bands;
    int sfCount;
    int slen1Bands;
    int maxSf[39];
};

Layout layoutFor(int blockType) {
    Layout l{};
    l.bands = bandCountFor(blockType);
    l.sfCount = scalefactorCountFor(blockType);
    l.slen1Bands = blockType == 2 ? 18 : 11;
    for (int b = 0; b < l.bands; ++b) l.maxSf[b] = b < l.slen1Bands ? kMaxSf : kMaxSfHigh;
    return l;
}

// Quantiser step for band b (amplitude domain, before |q|^(4/3)).
double stepFor(int gg, int sf) {
    return std::pow(2.0, (gg - 210) / 4.0) * std::pow(2.0, -0.5 * sf);
}

// Quantises every line with the current gain and scalefactors. Returns false if
// a magnitude exceeds the largest codable value.
bool quantiseAll(const float* xr, const uint8_t* sfb, const Layout& lay, int gg, const int* sf, int* q) {
    int start = 0;
    for (int b = 0; b < lay.bands; ++b) {
        const double step = stepFor(gg, b < lay.sfCount ? sf[b] : 0);
        for (int k = start; k < start + sfb[b]; ++k) {
            const double a = std::fabs(static_cast<double>(xr[k])) / step;
            const double m = std::floor(std::pow(a, 0.75) + 0.4054);
            if (m > kMaxQuantMagnitude) return false;
            const int mi = static_cast<int>(m);
            q[k] = xr[k] < 0 ? -mi : mi;
        }
        start += sfb[b];
    }
    return true;
}

struct Evaluation {
    GranuleSpec spec;
    int bits = 0;
    bool codable = false;
    int bandsOver = 0;
};

// One gain value: outer loop on scalefactors, then bit count.
Evaluation evaluate(const float* xr, const uint8_t* sfb, const double* allowedNoise, int gg, bool allowSf,
                    int blockType) {
    Evaluation ev;
    const Layout lay = layoutFor(blockType);
    int sf[36] = {};
    int q[kGranuleLines] = {};
    bool ok = true;
    for (int iter = 0; iter <= kMaxOuter; ++iter) {
        if (!quantiseAll(xr, sfb, lay, gg, sf, q)) {
            ok = false;
            break;
        }
        // Noise per band against the allowed noise.
        int start = 0;
        bool changed = false;
        ev.bandsOver = 0;
        for (int b = 0; b < lay.bands; ++b) {
            const double step = stepFor(gg, b < lay.sfCount ? sf[b] : 0);
            double noise = 0.0;
            for (int k = start; k < start + sfb[b]; ++k) {
                const double rec = (q[k] < 0 ? -1.0 : 1.0) * std::pow(std::abs(static_cast<double>(q[k])), 4.0 / 3.0) * step;
                const double e = static_cast<double>(xr[k]) - rec;
                noise += e * e;
            }
            if (noise > allowedNoise[b]) {
                // Raise the scalefactor (finer step) while the outer loop has rounds left.
                // Largest field the MPEG-1 table can carry: 4 bits for bands 0..10, 3 bits for 11..20.
                const int cap = lay.maxSf[b];
                if (allowSf && b < lay.sfCount && sf[b] < cap && iter < kMaxOuter) {
                    ++sf[b];
                    changed = true;
                } else {
                    ++ev.bandsOver;
                }
            }
            start += sfb[b];
        }
        if (!changed) break;
    }
    if (!ok) return ev;

    uint8_t sf8[36] = {};
    for (int b = 0; b < lay.sfCount; ++b) sf8[b] = static_cast<uint8_t>(sf[b]);
    const int c = chooseScalefacCompressFor(sf8, blockType == 2);
    if (c < 0) return ev;

    ev.spec.globalGain = gg;
    ev.spec.scalefacCompress = c;
    ev.spec.blockType = blockType;
    for (int b = 0; b < lay.sfCount; ++b) ev.spec.sf[b] = sf8[b];
    for (int k = 0; k < kGranuleLines; ++k) ev.spec.q[k] = q[k];

    BitWriter scratch;
    HuffPlan plan;
    const int bits = writeGranuleData(scratch, sfb, ev.spec, plan);
    if (bits < 0) return ev;
    ev.bits = bits;
    ev.codable = true;
    return ev;
}

}  // namespace

void setScalefactorsEnabledForTesting(bool on) { gScalefactorsEnabled = on; }

bool quantiseGranule(const float* xr, const uint8_t* sfbWidths, const double* allowedNoise,
                     int budgetBits, QuantResult& out, int blockType) {
    // Smallest gain whose bits (with the given scalefactor policy) fit the budget.
    auto fits = [&](int gg, bool allowSf, Evaluation& ev) {
        ev = evaluate(xr, sfbWidths, allowedNoise, gg, allowSf, blockType);
        return ev.codable && ev.bits <= budgetBits;
    };
    auto smallestFitting = [&](bool allowSf) {
        int lo = 0, hi = 255;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            Evaluation ev;
            if (fits(mid, allowSf, ev)) hi = mid;
            else lo = mid + 1;
        }
        return lo;
    };

    // Primary: outer distortion loop active, rate loop on top.
    Evaluation coarsest;
    if (gScalefactorsEnabled && fits(255, true, coarsest)) {
        const int g = smallestFitting(true);
        Evaluation best;
        fits(g, true, best);
        out.spec = best.spec;
        out.bits = best.bits;
        out.bandsOverNoise = best.bandsOver;
        out.withinBudget = true;
        out.scalefactorsHeld = false;
        return true;
    }

    // Fallback: scalefactors held at zero, so the bit count is minimal and the frame fits.
    Evaluation held;
    if (!fits(255, false, held)) {
        // Even the coarsest held result does not fit: report it, the writer will refuse.
        if (!held.codable) return false;
        out.spec = held.spec;
        out.bits = held.bits;
        out.bandsOverNoise = held.bandsOver;
        out.withinBudget = false;
        out.scalefactorsHeld = true;
        return true;
    }
    const int g = smallestFitting(false);
    Evaluation best;
    fits(g, false, best);
    out.spec = best.spec;
    out.bits = best.bits;
    out.bandsOverNoise = best.bandsOver;
    out.withinBudget = true;
    out.scalefactorsHeld = true;
    return true;
}

}  // namespace enki_mp3::detail
