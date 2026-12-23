#include "config.hpp"
#include "fold.hpp"
#include <cctype>
#include <cwctype>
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

bool parse_double(std::string_view s, double& out) {
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && p == s.data() + s.size();
}

bool parse_onoff(std::string_view v, bool& out) {
    if (v == "on" || v == "yes" || v == "true") { out = true; return true; }
    if (v == "off" || v == "no" || v == "false") { out = false; return true; }
    return false;
}

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

size_t find_space(std::string_view s) {
    for (size_t i = 0; i < s.size(); ++i)
        if (is_space(s[i])) return i;
    return std::string_view::npos;
}

std::vector<std::string> parse_exts(std::string_view val) {
    std::vector<std::string> out;
    std::string_view rest = val;
    while (!rest.empty()) {
        const size_t sp = find_space(rest);
        std::string e(trim(rest.substr(0, sp)));
        rest = sp == std::string_view::npos ? std::string_view{} : trim(rest.substr(sp + 1));
        if (e.empty()) continue;
        for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (e != "*" && e.front() != '.') e.insert(e.begin(), '.');
        out.push_back(std::move(e));
    }
    return out;
}

std::wstring norm_key(const std::filesystem::path& p) {
    std::wstring w = p.lexically_normal().wstring();
    for (wchar_t& c : w) {
        if (c == L'/') c = L'\\';
        else c = static_cast<wchar_t>(std::towlower(c));
    }
    while (w.size() > 1 && w.back() == L'\\' && !(w.size() == 3 && w[1] == L':')) w.pop_back();
    return w;
}

}  // namespace

bool is_safe_relative(const std::filesystem::path& p) {
    if (p.empty() || p.has_root_name() || p.has_root_directory()) return false;
    for (const auto& part : p) {
        const std::wstring w = part.wstring();
        if (w == L"." || w == L"..") return false;
    }
    return true;
}

bool path_within(const std::filesystem::path& inner, const std::filesystem::path& outer) {
    const std::wstring i = norm_key(inner), o = norm_key(outer);
    if (o.empty() || i.size() < o.size() || i.compare(0, o.size(), o) != 0) return false;
    return i.size() == o.size() || o.back() == L'\\' || i[o.size()] == L'\\';
}

std::string check_folders(const Config& cfg) {
    if (cfg.downloads.empty()) return "downloads folder unknown";
    for (const Subject& s : cfg.subjects)
        if (!s.keep && path_within(cfg.downloads, cfg.root / s.dest))
            return "[" + s.code + "] dest contains the downloads folder";
    for (const Subject& s : cfg.subjects)
        if (!s.keep && path_within(cfg.root / s.dest, cfg.downloads))
            return "[" + s.code + "] dest is inside the downloads folder";
    if (cfg.non_academic != NonAcademic::Desktop) return {};
    if (cfg.desktop.empty()) return "desktop folder unknown";
    for (const Category& c : cfg.categories) {
        const std::filesystem::path dir = cfg.desktop / c.dest;
        if (path_within(dir, cfg.downloads) || path_within(cfg.downloads, dir))
            return "[category " + c.name + "] dest overlaps the downloads folder";
    }
    return {};
}

std::string read_text_file(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path_utf8(file));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Config parse_config(std::string_view text) {
    Config cfg;
    Subject* cur = nullptr;
    Category* cat = nullptr;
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
            const std::string_view inner = trim(line.substr(1, line.size() - 2));
            if (inner.starts_with("category") && (inner.size() == 8 || is_space(inner[8]))) {
                cur = nullptr;
                cfg.categories.emplace_back();
                cat = &cfg.categories.back();
                cat->name = std::string(trim(inner.substr(8)));
                if (cat->name.empty()) fail("empty category name");
                for (size_t k = 0; k + 1 < cfg.categories.size(); ++k)
                    if (cfg.categories[k].name == cat->name) fail("duplicate [category " + cat->name + "]");
                continue;
            }
            cat = nullptr;
            cfg.subjects.emplace_back();
            cur = &cfg.subjects.back();
            cur->code = std::string(trim(line.substr(1, line.size() - 2)));
            if (cur->code.empty()) fail("empty section code");
            for (size_t k = 0; k + 1 < cfg.subjects.size(); ++k)
                if (cfg.subjects[k].code == cur->code) fail("duplicate section [" + cur->code + "]");
            continue;
        }

        if (cat) {
            if (line.starts_with("name") && line.size() > 4 && is_space(line[4])) {
                Keyword kw;
                std::string pat = fold(trim(line.substr(4)));
                if (!pat.empty() && pat.front() == '*') {
                    kw.suffix = true;
                    pat.erase(pat.begin());
                }
                if (!pat.empty() && pat.back() == '*') {
                    kw.prefix = true;
                    pat.pop_back();
                }
                pat = std::string(trim(pat));
                if (pat.empty()) fail("empty pattern");
                kw.pattern = std::move(pat);
                kw.name_only = true;
                cat->names.push_back(std::move(kw));
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string_view::npos) fail("expected 'key = value' or 'name <pattern>' in a category");
            const std::string_view key = trim(line.substr(0, eq));
            const std::string_view val = trim(line.substr(eq + 1));
            if (key == "dest") {
                cat->dest = utf8_path(val);
                if (!is_safe_relative(cat->dest)) fail("category dest must be a relative folder without '.' or '..'");
            } else if (key == "ext") {
                for (auto& e : parse_exts(val)) cat->exts.push_back(std::move(e));
            } else {
                fail("unknown category key '" + std::string(key) + "'");
            }
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(line.front())) || line.front() == '!' ||
            (line.starts_with("name") && line.size() > 4 && is_space(line[4]))) {
            if (!cur) fail("keyword outside a [SUBJECT] section");
            Keyword kw;
            std::string_view rest = line;
            if (rest.starts_with("name") && rest.size() > 4 && is_space(rest[4])) {
                kw.name_only = true;
                rest = trim(rest.substr(4));
            }
            if (rest.starts_with('!')) {
                kw.anchor = true;
                rest.remove_prefix(1);
            }
            const size_t sp = find_space(rest);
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
                cur->keep = val == "keep";
                cur->dest = cur->keep ? std::filesystem::path{} : utf8_path(val);
                if (!cur->keep && val.empty()) fail("empty dest");
                if (!cur->keep && !is_safe_relative(cur->dest))
                    fail("dest must be a folder relative to root, without '.' or '..'");
            } else if (key == "ext") {
                for (auto& e : parse_exts(val)) {
                    if (e == "*") fail("'ext = *' is only allowed in a [category]");
                    cur->exts.push_back(std::move(e));
                }
            } else {
                fail("unknown subject key '" + std::string(key) + "'");
            }
        } else {
            if (key == "root") cfg.root = utf8_path(val);
            else if (key == "downloads") cfg.downloads = utf8_path(val);
            else if (key == "desktop") cfg.desktop = utf8_path(val);
            else if (key == "pdfinfo") cfg.pdfinfo = utf8_path(val);
            else if (key == "semantic") { if (!parse_onoff(val, cfg.semantic)) fail("semantic must be on or off"); }
            else if (key == "semantic_auto_move") {
                // off: review everything; confident: move only high-confidence proposals; on: move every proposal
                if (val == "confident") { cfg.semantic_auto_confident = true; cfg.semantic_auto_move = false; }
                else if (parse_onoff(val, cfg.semantic_auto_move)) cfg.semantic_auto_confident = false;
                else fail("semantic_auto_move must be off, confident or on");
            } else if (key == "semantic_auto_confidence") {
                if (!parse_double(val, cfg.semantic_auto_confidence) || cfg.semantic_auto_confidence <= 0 ||
                    cfg.semantic_auto_confidence > 1)
                    fail("semantic_auto_confidence must be between 0 and 1");
            } else if (key == "semantic_min_similarity") {
                if (!parse_double(val, cfg.semantic_min_similarity) || cfg.semantic_min_similarity <= 0 ||
                    cfg.semantic_min_similarity >= 1)
                    fail("semantic_min_similarity must be between 0 and 1");
            } else if (key == "semantic_min_margin") {
                if (!parse_double(val, cfg.semantic_min_margin) || cfg.semantic_min_margin < 0 || cfg.semantic_min_margin >= 1)
                    fail("semantic_min_margin must be between 0 and 1");
            } else if (key == "semantic_docs_per_subject") {
                if (!parse_int(val, cfg.semantic_docs_per_subject) || cfg.semantic_docs_per_subject < 1)
                    fail("bad semantic_docs_per_subject");
            } else if (key == "ai_provider") {
                if (val != "none" && val != "openai") fail("ai_provider must be none or openai");
                cfg.ai_provider = std::string(val);
            } else if (key == "ai_endpoint") cfg.ai_endpoint = std::string(val);
            else if (key == "ai_model") cfg.ai_model = std::string(val);
            else if (key == "ai_api_key_env") cfg.ai_api_key_env = std::string(val);
            else if (key == "ai_api_key") fail("never put an API key in the config: use ai_api_key_env = VARIABLE_NAME");
            else if (key == "ai_timeout_ms") {
                int v = 0;
                if (!parse_int(val, v) || v < 1000 || v > 300000) fail("ai_timeout_ms must be 1000..300000");
                cfg.ai_timeout_ms = static_cast<unsigned>(v);
            } else if (key == "ai_max_input_chars") {
                int v = 0;
                if (!parse_int(val, v) || v < 200 || v > 200000) fail("ai_max_input_chars must be 200..200000");
                cfg.ai_max_input_chars = static_cast<size_t>(v);
            } else if (key == "ai_allow_remote") {
                if (!parse_onoff(val, cfg.ai_allow_remote)) fail("ai_allow_remote must be yes or no");
            }
            else if (key == "non_academic") {
                if (val == "keep") cfg.non_academic = NonAcademic::Keep;
                else if (val == "desktop") cfg.non_academic = NonAcademic::Desktop;
                else fail("non_academic must be 'keep' or 'desktop'");
            }
            else if (key == "pdftotext") cfg.pdftotext = utf8_path(val);
            else if (key == "min_score") { if (!parse_int(val, cfg.min_score)) fail("bad min_score"); }
            else if (key == "ext_weight") { if (!parse_int(val, cfg.ext_weight)) fail("bad ext_weight"); }
            else if (key == "min_margin") {
                if (!parse_double(val, cfg.min_margin)) fail("bad min_margin");
            } else {
                fail("unknown key '" + std::string(key) + "'");
            }
        }
    }
    if (cfg.root.empty()) throw std::runtime_error("config: 'root' is required");
    for (const auto& s : cfg.subjects)
        if (s.dest.empty() && !s.keep) throw std::runtime_error("config: [" + s.code + "] has no dest");
    for (const auto& c : cfg.categories) {
        if (c.dest.empty()) throw std::runtime_error("config: [category " + c.name + "] has no dest");
        if (c.exts.empty() && c.names.empty())
            throw std::runtime_error("config: [category " + c.name + "] needs 'ext' or 'name' rules");
    }
    if (cfg.ai_provider != "none" && (cfg.ai_endpoint.empty() || cfg.ai_model.empty()))
        throw std::runtime_error("config: ai_provider needs ai_endpoint and ai_model");
    if (cfg.non_academic == NonAcademic::Desktop && cfg.categories.empty())
        throw std::runtime_error("config: non_academic = desktop needs at least one [category]");
    return cfg;
}

}  // namespace fsolve
