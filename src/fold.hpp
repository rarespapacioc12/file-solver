#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace fsolve {

// Normalizes UTF-8 text for keyword matching and appends it to `out`, never
// letting `out` grow past `max_out` bytes:
//  - ASCII letters are lowercased; '-' and '_' become spaces;
//  - Romanian letters (ă â î ș ț, also the cedilla forms ş ţ) become a a i s t;
//  - combining marks U+0300-036F and soft hyphen are dropped; fi/fl ligatures expand;
//  - every other non-ASCII code point and every control char becomes a space;
//  - runs of spaces collapse to one, and leading spaces of `out` are dropped.
void fold_append(std::string_view utf8, std::string& out, size_t max_out);

inline std::string fold(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    fold_append(utf8, out, static_cast<size_t>(-1));
    return out;
}

inline std::string path_utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

inline std::filesystem::path utf8_path(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

}  // namespace fsolve
