// gen_tables: derives ENCODE Huffman tables, count1 table B and sfb widths from the
// public-domain (CC0) minimp3 decoder at commit 71eb11b5cd7c22f33204188610ace5fdcb92e6c3.
//
// Usage: gen_tables <path/to/minimp3.h> <out_dir>
//   writes <out_dir>/tables_generated.h (Huffman encode tables, count1 table B, sfb widths).
//   The polyphase window is NOT generated here: see MP3_LOG.md (blocked, unproven).
//
// Method for Huffman tables: minimp3 stores decode tables as a packed tree.
// This tool runs a bit-exact copy of minimp3's pair decode step (the same
// PEEK/FLUSH arithmetic as L3_huffman) over every bit prefix, depth first.
// A prefix is a code word once the decode step consumes no more bits than the
// prefix holds. Each (x,y) leaf then yields the code word for that magnitude
// pair. Linbits escapes (15) are written after the code word, as the decoder reads them.
//

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <regex>
#include <algorithm>
#include <cmath>

namespace {

const double kPi = 3.14159265358979323846;

struct Code {
    uint32_t bits;
    uint8_t len;
};

std::string slurp(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Returns the numbers inside the brace initialiser that follows `name[...] =`.
std::vector<double> arrayAfter(const std::string& src, const std::string& name) {
    std::regex re("\\b" + name + "(\\s*\\[[^\\]]*\\])+\\s*=\\s*\\{");
    std::smatch m;
    if (!std::regex_search(src, m, re)) {
        std::fprintf(stderr, "gen_tables: array %s not found\n", name.c_str());
        std::exit(2);
    }
    size_t start = m.position(0) + m.length(0);
    size_t end = src.find("};", start);
    std::string body = src.substr(start, end - start);
    // strip // comments
    std::string clean;
    std::istringstream lines(body);
    std::string ln;
    while (std::getline(lines, ln)) {
        size_t c = ln.find("//");
        clean += (c == std::string::npos ? ln : ln.substr(0, c)) + "\n";
    }
    std::vector<double> out;
    std::string tok;
    for (char ch : clean + ",") {
        if (ch == ',' || ch == '\n' || ch == '}' || ch == '{' || std::isspace((unsigned char)ch)) {
            if (!tok.empty()) {
                std::string t = tok;
                if (!t.empty() && (t.back() == 'f' || t.back() == 'F')) t.pop_back();
                out.push_back(std::strtod(t.c_str(), nullptr));
                tok.clear();
            }
        } else {
            tok += ch;
        }
    }
    return out;
}

// Bit-exact emulation of minimp3 L3_huffman pair leaf decoding.
// bits: zero-padded bit vector starting at the code word. Returns consumed Huffman bits.
int decodeLeaf(const std::vector<int16_t>& cb, const std::vector<int>& bits, int& xlsb, int& ylsb) {
    auto peek = [&](int at, int w) {
        int r = 0;
        for (int i = 0; i < w; i++) r = (r << 1) | bits[at + i];
        return r;
    };
    int pos = 0, w = 5;
    int leaf = cb[peek(0, 5)];
    while (leaf < 0) {
        pos += w;
        int nw = leaf & 7;
        int off = leaf >> 3;
        leaf = cb[peek(pos, nw) - off];
        w = nw;
    }
    pos += leaf >> 8;
    xlsb = leaf & 0x0F;
    ylsb = (leaf >> 4) & 0x0F;
    return pos;
}

struct Entry {
    std::string code;
    int x, y;
};

// Enumerates every code word of a table by depth-first search over prefixes.
std::vector<Entry> enumerateTable(const std::vector<int16_t>& cb, const std::string& name) {
    std::vector<Entry> out;
    std::vector<std::string> stack{""};
    while (!stack.empty()) {
        std::string p = stack.back();
        stack.pop_back();
        if (p.size() > 32) {
            std::fprintf(stderr, "gen_tables: %s has a code longer than 32 bits\n", name.c_str());
            std::exit(3);
        }
        std::vector<int> bits(128, 0);
        for (size_t i = 0; i < p.size(); i++) bits[i] = p[i] == '1';
        int x, y;
        int c = decodeLeaf(cb, bits, x, y);
        if ((size_t)c <= p.size()) {
            if (c == 0) {
                std::fprintf(stderr, "gen_tables: %s zero-length code\n", name.c_str());
                std::exit(3);
            }
            out.push_back({p.substr(0, c), x, y});
        } else {
            stack.push_back(p + "0");
            stack.push_back(p + "1");
        }
    }
    return out;
}

std::string bitString(uint32_t v, int len) {
    std::string s;
    for (int i = len - 1; i >= 0; i--) s += ((v >> i) & 1) ? '1' : '0';
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: gen_tables <minimp3.h> <out_dir>\n");
        return 1;
    }
    const std::string src = slurp(argv[1]);
    const std::string outDir = argv[2];
    const char* commit = "71eb11b5cd7c22f33204188610ace5fdcb92e6c3";

    std::vector<int16_t> tabs;
    for (double d : arrayAfter(src, "tabs")) tabs.push_back((int16_t)d);
    auto tabindex = arrayAfter(src, "tabindex");
    auto linbitsArr = arrayAfter(src, "g_linbits");
    auto win = arrayAfter(src, "g_win");

    // Table start offsets from minimp3 tabindex; table dims by enumeration.
    std::ostringstream h;
    h << "// AUTO-GENERATED by tools/gen_tables.cpp from minimp3 commit " << commit << " (CC0-1.0).\n"
      << "// Do not edit by hand. Regenerate with tools/gen_tables.cpp.\n"
      << "// Huffman code words: value = bits (MSB first), len = bit count.\n"
      << "// Index for big_values tables: [x * dim + y], magnitudes; 15 = linbits escape.\n"
      << "#pragma once\n#include <cstdint>\n\nnamespace enki_mp3::gen {\n\n"
      << "struct Code { uint32_t bits; uint8_t len; };\n\n";

    const int tablesUsed[] = {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 24};
    std::map<int, std::vector<Entry>> enumerated;
    int fail = 0;
    for (int t : tablesUsed) {
        std::vector<int16_t> cb(tabs.begin() + (int)tabindex[t], tabs.end());
        auto entries = enumerateTable(cb, "table" + std::to_string(t));
        // Prefix-free check and Kraft sum.
        double kraft = 0;
        for (auto& e : entries) kraft += std::pow(2.0, -(double)e.code.size());
        std::vector<std::string> codes;
        for (auto& e : entries) codes.push_back(e.code);
        std::sort(codes.begin(), codes.end());
        for (size_t i = 1; i < codes.size(); i++)
            if (codes[i].compare(0, codes[i - 1].size(), codes[i - 1]) == 0) {
                std::fprintf(stderr, "table %d: not prefix-free\n", t);
                fail = 1;
            }
        int maxLsb = 0;
        for (auto& e : entries) maxLsb = std::max({maxLsb, e.x, e.y});
        int dim = 16;
        if (t == 1) dim = 2;
        else if (t == 2 || t == 3) dim = 3;
        else if (t == 5 || t == 6) dim = 4;
        else if (t == 7 || t == 8 || t == 9) dim = 6;
        else if (t == 10 || t == 11 || t == 12) dim = 8;
        std::printf("table %2d: %3zu code words, dim %d, max lsb %d, Kraft %.6f, linbits %d\n",
                    t, entries.size(), dim, maxLsb, kraft, (int)linbitsArr[t]);
        std::vector<Code> dense(dim * dim, Code{0, 0});
        std::vector<int> seen(dim * dim, 0);
        for (auto& e : entries) {
            if (e.x >= dim || e.y >= dim) {
                std::fprintf(stderr, "table %d: value out of dim\n", t);
                fail = 1;
                continue;
            }
            int idx = e.x * dim + e.y;
            if (seen[idx]) {
                std::fprintf(stderr, "table %d: duplicate pair (%d,%d)\n", t, e.x, e.y);
                fail = 1;
            }
            seen[idx] = 1;
            uint32_t v = 0;
            for (char c : e.code) v = (v << 1) | (c == '1');
            dense[idx] = Code{v, (uint8_t)e.code.size()};
        }
        for (int i = 0; i < dim * dim; i++)
            if (!seen[i]) std::printf("  table %d: pair (%d,%d) has no code\n", t, i / dim, i % dim);
        enumerated[t] = entries;
        h << "inline constexpr int kHuff" << t << "Dim = " << dim << ";\n";
        h << "inline constexpr int kHuff" << t << "Linbits = " << (int)linbitsArr[t] << ";\n";
        h << "inline constexpr Code kHuff" << t << "[" << dim * dim << "] = {";
        for (int i = 0; i < dim * dim; i++) {
            if (i % 8 == 0) h << "\n    ";
            h << "{" << dense[i].bits << "u," << (int)dense[i].len << "},";
        }
        h << "\n};\n\n";
    }

    // linbits for every minimp3 table slot (16..23 share the table-16 codes, 24..31 share table 24).
    h << "inline constexpr uint8_t kLinbits[32] = {";
    for (int t = 0; t < 32; t++) h << (int)linbitsArr[t] << ",";
    h << "};\n\n";

    // count1 table B: 4 magnitudes of 0/1, index = v*8 + w*4 + x*2 + y.
    std::vector<int16_t> dummy;
    auto tab33 = arrayAfter(src, "tab33");
    std::vector<Code> countB(16, Code{0, 0});
    for (int p = 0; p < 16; p++) {
        int leaf = (int)tab33[p];
        int len = leaf & 7;
        int pattern = (leaf >> 4) & 0xF;  // bit 7 = v, bit 6 = w, bit 5 = x, bit 4 = y
        // Map to index v*8+w*4+x*2+y.
        int idx = ((pattern >> 3) & 1) * 8 + ((pattern >> 2) & 1) * 4 + ((pattern >> 1) & 1) * 2 + (pattern & 1);
        if (len == 0 || len > 4) continue;
        countB[idx] = Code{(uint32_t)(p >> (4 - len)), (uint8_t)len};
    }
    h << "// count1 table B (fixed table in minimp3 tab33): index v*8+w*4+x*2+y, magnitudes 0/1.\n";
    h << "inline constexpr Code kCount1B[16] = {";
    for (int i = 0; i < 16; i++) h << "{" << countB[i].bits << "u," << (int)countB[i].len << "},";
    h << "};\n\n";

    // count1 table A (minimp3 tab32): enumerated by the same prefix search as the pair tables.
    // The leaf walk is minimp3's: 4 peek bits, optional second level of (leaf&3) bits,
    // consumed = leaf&7, magnitude pattern = leaf bits 7..4 (v,w,x,y).
    auto tab32 = arrayAfter(src, "tab32");
    std::vector<Code> countA(16, Code{0, 0});
    std::vector<int> seenA(16, 0);
    {
        std::vector<std::string> stack{""};
        while (!stack.empty()) {
            std::string p = stack.back();
            stack.pop_back();
            if (p.size() > 16) {
                std::fprintf(stderr, "gen_tables: count1 A code longer than 16 bits\n");
                return 3;
            }
            auto bitAt = [&](size_t i) { return i < p.size() ? (p[i] == '1' ? 1 : 0) : 0; };
            auto peek = [&](size_t at, int w) {
                int r = 0;
                for (int i = 0; i < w; i++) r = (r << 1) | bitAt(at + i);
                return r;
            };
            int leaf = (int)tab32[peek(0, 4)];
            if (!(leaf & 8)) leaf = (int)tab32[(leaf >> 3) + peek(4, leaf & 3)];
            size_t consumed = (size_t)(leaf & 7);
            if (consumed <= p.size()) {
                if (consumed == 0) {
                    std::fprintf(stderr, "gen_tables: count1 A zero-length code\n");
                    return 3;
                }
                int pattern = (leaf >> 4) & 0xF;  // bit3 = v, bit2 = w, bit1 = x, bit0 = y
                int idx = ((pattern >> 3) & 1) * 8 + ((pattern >> 2) & 1) * 4 + ((pattern >> 1) & 1) * 2 + (pattern & 1);
                if (seenA[idx]) {
                    std::fprintf(stderr, "gen_tables: count1 A duplicate pattern %d\n", idx);
                    return 3;
                }
                seenA[idx] = 1;
                uint32_t v = 0;
                for (size_t i = 0; i < consumed; i++) v = (v << 1) | (uint32_t)bitAt(i);
                countA[idx] = Code{v, (uint8_t)consumed};
            } else {
                stack.push_back(p + "0");
                stack.push_back(p + "1");
            }
        }
    }
    for (int i = 0; i < 16; i++) {
        if (!seenA[i]) {
            std::fprintf(stderr, "gen_tables: count1 A pattern %d has no code\n", i);
            return 3;
        }
    }
    h << "// count1 table A (minimp3 tab32), same index as table B. Enumerated, not hand-written.\n";
    h << "inline constexpr Code kCount1A[16] = {";
    for (int i = 0; i < 16; i++) h << "{" << countA[i].bits << "u," << (int)countA[i].len << "},";
    h << "};\n\n";

    // scalefactor band widths (long blocks) for 44.1 kHz and 48 kHz.
    auto sfbAll = arrayAfter(src, "g_scf_long");
    h << "// Long-block scalefactor band widths in lines, from minimp3 g_scf_long.\n";
    h << "inline constexpr uint8_t kSfbLong44100[23] = {";
    for (int i = 0; i < 23; i++) h << (int)sfbAll[5 * 23 + i] << ",";
    h << "};\n";
    h << "inline constexpr uint8_t kSfbLong48000[23] = {";
    for (int i = 0; i < 23; i++) h << (int)sfbAll[6 * 23 + i] << ",";
    h << "};\n\n}  // namespace enki_mp3::gen\n";

    std::ofstream(outDir + "/tables_generated.h") << h.str();

    std::printf("%s\n", fail ? "FAILED" : "ok");
    return fail;
}
