#include "config.hpp"
#include "fold.hpp"
#include <cctype>
#include <charconv>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fsolve {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool parse_int(std::string_view s, int& out) {
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && p == s.data() + s.size();
}

}  // namespace

std::string read_text_file(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path_utf8(file));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Config parse_config(std::string_view text) {
    Config cfg;
    Subject* cur = nullptr;
    int lineno = 0;
    size_t pos = text.starts_with("\xEF\xBB\xBF") ? 3 : 0;  // UTF-8 BOM
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        const std::string_view line = trim(text.substr(pos, nl - pos));
        pos = nl + 1;
        ++lineno;
        if (line.empty() || line.front() == '#') continue;
        auto fail = [&](const std::string& msg) {
            throw std::runtime_error("line " + std::to_string(lineno) + ": " + msg);
        };

        if (line.front() == '[') {
            if (line.back() != ']' || line.size() < 3) fail("bad section header");
            cfg.subjects.emplace_back();
            cur = &cfg.subjects.back();
            cur->code = std::string(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(line.front())) || line.starts_with("name ")) {
            if (!cur) fail("keyword outside a [SUBJECT] section");
            Keyword kw;
            std::string_view rest = line;
            if (rest.starts_with("name ")) {
                kw.name_only = true;
                rest = trim(rest.substr(5));
            }
            const size_t sp = rest.find(' ');
            if (sp == std::string_view::npos) fail("expected '<weight> <pattern>'");
            if (!parse_int(rest.substr(0, sp), kw.weight) || kw.weight <= 0) fail("bad weight");
            std::string pat = fold(trim(rest.substr(sp + 1)));
            if (!pat.empty() && pat.back() == '*') {
                kw.prefix = true;
                pat.pop_back();
            }
            pat = std::string(trim(pat));
            if (pat.empty()) fail("empty pattern");
            kw.pattern = std::move(pat);
            cur->keywords.push_back(std::move(kw));
            continue;
        }

        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) fail("expected 'key = value'");
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view val = trim(line.substr(eq + 1));
        if (cur) {
            if (key == "dest") {
                cur->dest = utf8_path(val);
            } else if (key == "ext") {
                std::string_view rest = val;
                while (!rest.empty()) {
                    const size_t sp = rest.find(' ');
                    std::string e(trim(rest.substr(0, sp)));
                    rest = sp == std::string_view::npos ? std::string_view{} : trim(rest.substr(sp + 1));
                    if (e.empty()) continue;
                    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (e.front() != '.') e.insert(e.begin(), '.');
                    cur->exts.push_back(std::move(e));
                }
            } else {
                fail("unknown subject key '" + std::string(key) + "'");
            }
        } else {
            if (key == "root") cfg.root = utf8_path(val);
            else if (key == "downloads") cfg.downloads = utf8_path(val);
            else if (key == "pdftotext") cfg.pdftotext = utf8_path(val);
            else if (key == "min_score") { if (!parse_int(val, cfg.min_score)) fail("bad min_score"); }
            else if (key == "ext_weight") { if (!parse_int(val, cfg.ext_weight)) fail("bad ext_weight"); }
            else if (key == "min_margin") {
                try { cfg.min_margin = std::stod(std::string(val)); } catch (...) { fail("bad min_margin"); }
            } else {
                fail("unknown key '" + std::string(key) + "'");
            }
        }
    }
    if (cfg.root.empty()) throw std::runtime_error("config: 'root' is required");
    for (const auto& s : cfg.subjects)
        if (s.dest.empty()) throw std::runtime_error("config: [" + s.code + "] has no dest");
    return cfg;
}

}  // namespace fsolve
