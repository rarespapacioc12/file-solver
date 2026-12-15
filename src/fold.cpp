#include "fold.hpp"

namespace fsolve {
namespace {

// Returns the folded form of a code point: one char, "" (dropped) or a
// multi-char expansion (ligatures). A single ' ' means "separator".
std::string_view fold_cp(char32_t cp) {
    static const char kAscii[] = "abcdefghijklmnopqrstuvwxyz";
    if (cp < 0x80) {
        static thread_local char buf[1];
        char c = static_cast<char>(cp);
        if (c >= 'A' && c <= 'Z') c = kAscii[c - 'A'];
        else if (c == '-' || c == '_' || cp < 0x20 || cp == 0x7F) c = ' ';
        buf[0] = c;
        return std::string_view(buf, 1);
    }
    if ((cp >= 0x0300 && cp <= 0x036F) || cp == 0x00AD) return {};
    switch (cp) {
        case 0x0102: case 0x0103: case 0x00C2: case 0x00E2: return "a";  // Ă ă Â â
        case 0x00CE: case 0x00EE: return "i";                            // Î î
        case 0x0218: case 0x0219: case 0x015E: case 0x015F: return "s";  // Ș ș Ş ş
        case 0x021A: case 0x021B: case 0x0162: case 0x0163: return "t";  // Ț ț Ţ ţ
        case 0xFB01: return "fi";
        case 0xFB02: return "fl";
        default: return " ";
    }
}

}  // namespace

void fold_append(std::string_view s, std::string& out, size_t max_out) {
    const size_t n = s.size();
    size_t i = 0;
    char prev = out.empty() ? ' ' : out.back();
    auto is_cont = [&](size_t k) {
        return i + k < n && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
    };
    auto cont = [&](size_t k) { return static_cast<char32_t>(static_cast<unsigned char>(s[i + k]) & 0x3F); };
    while (i < n && out.size() < max_out) {
        const auto b0 = static_cast<unsigned char>(s[i]);
        char32_t cp;
        size_t len;
        if (b0 < 0x80) {
            cp = b0; len = 1;
        } else if ((b0 >> 5) == 0x6 && is_cont(1)) {
            cp = (static_cast<char32_t>(b0 & 0x1F) << 6) | cont(1); len = 2;
        } else if ((b0 >> 4) == 0xE && is_cont(1) && is_cont(2)) {
            cp = (static_cast<char32_t>(b0 & 0x0F) << 12) | (cont(1) << 6) | cont(2); len = 3;
        } else if ((b0 >> 3) == 0x1E && is_cont(1) && is_cont(2) && is_cont(3)) {
            cp = (static_cast<char32_t>(b0 & 0x07) << 18) | (cont(1) << 12) | (cont(2) << 6) | cont(3); len = 4;
        } else {
            cp = 0xFFFD; len = 1;  // invalid or truncated sequence
        }
        i += len;
        for (const char c : fold_cp(cp)) {
            if (out.size() >= max_out) break;
            if (c == ' ' && prev == ' ') continue;
            out.push_back(c);
            prev = c;
        }
    }
}

}  // namespace fsolve
