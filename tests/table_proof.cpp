// Table proof: every code word of Huffman table 1 (pairs) and count1 table B
// (quadruples), with every sign pattern, is written into an MP3 stream, decoded
// by Windows Media Foundation (tests/decode_mf), and checked against the
// intended quantised values.
//
// Method: each case stream holds the same granule in every frame, so the
// decoded PCM is stationary. The case is compared with an all-zero stream of
// equal length: d = decoded(case) - decoded(zero). The decoder is linear, so
// d is the sum of the contributions of the non-zero lines of the case. Each
// line k has a basis (cos and sin at (k+0.5)*fs/1152). Complex projections of
// d onto the bases of the case lines are compared with the projection of a
// one-line calibration stream (value +1 at that line only).
//
// Usage: table_proof <work dir> <path to decode_mf.exe>
#define _USE_MATH_DEFINES
#include <cmath>
#include <algorithm>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "frame_writer.h"

using namespace enki_mp3::detail;

namespace {

const int kFs = 44100;
const int kKbps = 128;
const int kFrames = 120;     // audio frames per case (~3 s)
const int kLineA = 200;      // pattern lines live here (subband 11)

// Writes a mono stream of kFrames audio frames (+ Info), every frame carrying `q`.
bool writeStream(const std::string& path, const int* granule, int bigValues) {
    StreamConfig cfg{kFs, 1, kKbps};
    // Mono: spectra index = gr * 1 + 0, so both granules carry the same 576 lines.
    std::vector<int> q(2 * kGranuleLines);
    for (int gr = 0; gr < 2; ++gr)
        for (int k = 0; k < kGranuleLines; ++k) q[gr * kGranuleLines + k] = granule[k];
    std::vector<uint8_t> out, frame;
    std::vector<uint8_t> info;
    std::size_t total = 0;
    for (int n = 0; n <= kFrames; ++n) total += audioFrameBytes(cfg, static_cast<uint64_t>(n));
    writeInfoFrame(cfg, kFrames, static_cast<uint32_t>(total), info);
    out.insert(out.end(), info.begin(), info.end());
    for (int n = 1; n <= kFrames; ++n) {
        if (!writeAudioFrame(cfg, static_cast<uint64_t>(n), q.data(), frame, bigValues)) return false;
        out.insert(out.end(), frame.begin(), frame.end());
    }
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return true;
}

bool decode(const std::string& decoder, const std::string& mp3, const std::string& pcm, std::vector<double>& x) {
    // cmd.exe needs the whole command line wrapped in one extra pair of quotes.
    std::string cmd = "\"\"" + decoder + "\" \"" + mp3 + "\" \"" + pcm + "\" > \"" + pcm + ".log\" 2>&1\"";
    if (std::system(cmd.c_str()) != 0) return false;
    std::FILE* f = std::fopen(pcm.c_str(), "rb");
    if (!f) return false;
    std::vector<int16_t> s;
    int16_t v;
    while (std::fread(&v, 2, 1, f) == 1) s.push_back(v);
    std::fclose(f);
    x.resize(s.size());
    for (size_t i = 0; i < s.size(); ++i) x[i] = s[i] / 32768.0;
    return true;
}

// Solves A x = b for a 4x4 complex matrix (Gaussian elimination, partial pivoting).
void solve4(std::complex<double> A[4][4], std::complex<double> b[4], std::complex<double> x[4]) {
    for (int c = 0; c < 4; ++c) {
        int piv = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
        for (int j = 0; j < 4; ++j) std::swap(A[c][j], A[piv][j]);
        std::swap(b[c], b[piv]);
        for (int r = c + 1; r < 4; ++r) {
            const std::complex<double> f = A[r][c] / A[c][c];
            for (int j = c; j < 4; ++j) A[r][j] -= f * A[c][j];
            b[r] -= f * b[c];
        }
    }
    for (int r = 3; r >= 0; --r) {
        std::complex<double> s = b[r];
        for (int j = r + 1; j < 4; ++j) s -= A[r][j] * x[j];
        x[r] = s / A[r][r];
    }
}

// Complex projection of d onto the line-k basis, normalised so a unit cosine gives 1.
std::complex<double> project(const std::vector<double>& d, int k) {
    const double w = 2.0 * M_PI * (k + 0.5) / 1152.0;
    double c = 0, s = 0;
    for (size_t n = 0; n < d.size(); ++n) {
        c += d[n] * std::cos(w * static_cast<double>(n));
        s += d[n] * std::sin(w * static_cast<double>(n));
    }
    const double norm = 2.0 / static_cast<double>(d.size());
    return {c * norm, -s * norm};
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: table_proof <work dir> <decode_mf.exe>\n");
        return 64;
    }
    const std::string dir = argv[1];
    const std::string dec = argv[2];

    int zero[kGranuleLines] = {0};
    std::vector<double> zeroPcm;
    if (!writeStream(dir + "/zero.mp3", zero, 0) || !decode(dec, dir + "/zero.mp3", dir + "/zero.pcm16", zeroPcm)) {
        std::printf("FAIL  zero reference stream did not decode\n");
        return 1;
    }

    // Calibration: +1 on one line, table 1 pair (bigValues covers it).
    auto calib = [&](int line, int bigValues, std::complex<double>& g) {
        int q[kGranuleLines] = {0};
        q[line] = 1;
        std::string p = dir + "/calib_" + std::to_string(line) + ".mp3";
        std::vector<double> x;
        if (!writeStream(p, q, bigValues) || !decode(dec, p, p + ".pcm16", x)) return false;
        std::vector<double> d(x.size());
        for (size_t i = 0; i < x.size(); ++i) d[i] = x[i] - zeroPcm[i];
        g = project(d, line);
        return true;
    };

    // Calibration matrix G[k][j] for lines 200..203, measured with table 1 pairs.
    const int L0 = kLineA, NL = 4;
    std::complex<double> G[4][4];
    for (int j = 0; j < NL; ++j) {
        int q[kGranuleLines] = {0};
        q[L0 + j] = 1;
        std::string p = dir + "/cal_" + std::to_string(L0 + j) + ".mp3";
        std::vector<double> x, d;
        if (!writeStream(p, q, L0 / 2 + 2) || !decode(dec, p, p + ".pcm16", x)) {
            std::printf("FAIL  calibration %d did not decode\n", j);
            return 1;
        }
        d.resize(x.size());
        for (size_t i = 0; i < x.size(); ++i) d[i] = x[i] - zeroPcm[i];
        for (int k = 0; k < NL; ++k) G[k][j] = project(d, L0 + k);
    }
    std::printf("calibration matrix |G| (rows = measured line, cols = driven line):\n");
    for (int k = 0; k < NL; ++k) {
        for (int j = 0; j < NL; ++j) std::printf(" %9.6f", std::abs(G[k][j]));
        std::printf("\n");
    }

    // Runs one case and reports the worst relative error against the linear prediction.
    auto runCase = [&](const char* name, const int* v4, int bigValues, const char* lineLabel) {
        int q[kGranuleLines] = {0};
        for (int j = 0; j < NL; ++j) q[L0 + j] = v4[j];
        std::string p = dir + "/case.mp3";
        std::vector<double> x, d;
        if (!writeStream(p, q, bigValues) || !decode(dec, p, p + ".pcm16", x)) {
            std::printf("FAIL  %s did not decode\n", name);
            return false;
        }
        d.resize(x.size());
        for (size_t i = 0; i < x.size(); ++i) d[i] = x[i] - zeroPcm[i];
        double worst = 0;
        std::complex<double> meas[4], pred[4];
        for (int k = 0; k < NL; ++k) {
            pred[k] = 0;
            for (int j = 0; j < NL; ++j) pred[k] += static_cast<double>(v4[j]) * G[k][j];
            meas[k] = project(d, L0 + k);
            worst = std::max(worst, std::abs(meas[k] - pred[k]) / std::abs(G[k][k]));
        }
        // Black-box decode: solve G c = measured for the values the decoder actually produced.
        std::complex<double> A[4][4], b[4], c[4];
        for (int k = 0; k < NL; ++k) {
            for (int j = 0; j < NL; ++j) A[k][j] = G[k][j];
            b[k] = meas[k];
        }
        solve4(A, b, c);
        std::printf("      decoder produced [%+.3f %+.3f %+.3f %+.3f]\n", c[0].real(), c[1].real(), c[2].real(), c[3].real());
        const bool pass = worst <= 0.10;
        std::printf("%s  %s [%d %d %d %d] %s worst rel err %.4f\n", pass ? "PASS" : "FAIL", name,
                    v4[0], v4[1], v4[2], v4[3], lineLabel, worst);
        return pass;
    };

    int pass = 0, total = 0;
    // Table 1: pairs at lines 200,201 (pair index 100). Lines 202+ are not coded.
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) {
            if (std::abs(x) > 1 || std::abs(y) > 1) continue;
            const int v[4] = {x, y, 0, 0};
            total++;
            pass += runCase("table1", v, 101, "pair") ? 1 : 0;
        }
    // Count1 table B: every quadruple in {-1,0,1}^4 at lines 200..203.
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            for (int c = -1; c <= 1; ++c)
                for (int e = -1; e <= 1; ++e) {
                    const int v[4] = {a, b, c, e};
                    total++;
                    pass += runCase("tableB", v, 0, "quad") ? 1 : 0;
                }
    std::printf("%d / %d cases pass\n", pass, total);
    return pass == total ? 0 : 1;
}
