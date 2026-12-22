#include "academic.hpp"
#include "evaluate.hpp"
#include "fold.hpp"
#include "seen_cache.hpp"
#include <windows.h>
#include <algorithm>
#include <cwctype>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

// "2", "ii" -> 2; anything else -> 0.
int number_word(std::string_view w) {
    static const std::string_view roman[] = {"i", "ii", "iii", "iv", "v", "vi"};
    for (int k = 0; k < 6; ++k)
        if (w == roman[k]) return k + 1;
    if (w.size() == 1 && w[0] >= '1' && w[0] <= '9') return w[0] - '0';
    return 0;
}

// "<prefix> <n>" with one of the given prefixes -> n.
int prefixed_number(std::string_view f, std::initializer_list<std::string_view> prefixes) {
    while (!f.empty() && f.back() == ' ') f.remove_suffix(1);
    for (std::string_view p : prefixes) {
        if (!f.starts_with(p)) continue;
        std::string_view rest = f.substr(p.size());
        if (rest.empty() || rest.front() != ' ') {
            // "sem1", "an2": allowed only when directly followed by the number
            if (rest.empty() || !(rest.front() >= '1' && rest.front() <= '9') || rest.size() != 1) continue;
            return rest.front() - '0';
        }
        rest.remove_prefix(1);
        return number_word(rest);
    }
    return 0;
}

bool is_dir_entry(const fs::directory_entry& de) {
    std::error_code ec;
    if (!de.is_directory(ec) || de.is_symlink(ec)) return false;
    const DWORD a = GetFileAttributesW(de.path().c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return false;
    return !(a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT));
}

std::vector<fs::path> child_dirs(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        if (!is_dir_entry(*it)) continue;
        if (is_skipped_dir(it->path().filename().wstring())) continue;
        out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

int count_files(const fs::path& dir) {
    int n = 0;
    std::error_code ec;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) {
            if (it->is_symlink(e2) || is_skipped_dir(it->path().filename().wstring())) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(e2)) ++n;
    }
    return n;
}

std::wstring key_of(const fs::path& p) {
    std::wstring w = p.lexically_normal().wstring();
    for (wchar_t& c : w) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
    while (!w.empty() && w.back() == L'\\') w.pop_back();
    return w;
}

struct Walker {
    const fs::path& root;
    AcademicTree& tree;

    void add_subject(const fs::path& dir, int year, int sem, bool optional) {
        AcademicSubject s;
        s.name = path_utf8(dir.filename());
        s.rel = dir.lexically_relative(root);
        s.year = year;
        s.semester = sem;
        s.optional = optional;
        s.files = count_files(dir);
        for (const fs::path& sub : child_dirs(dir)) {
            const std::string t = resource_type(fold(path_utf8(sub.filename())));
            if (!t.empty() && std::find(s.resource_types.begin(), s.resource_types.end(), t) == s.resource_types.end())
                s.resource_types.push_back(t);
        }
        tree.subjects.push_back(std::move(s));
    }

    // A folder at a level where subjects live (or containers of subjects).
    void level(const fs::path& dir, int year, int sem, bool optional) {
        for (const fs::path& d : child_dirs(dir)) {
            const std::string f = fold(path_utf8(d.filename()));
            if (is_optional_group(f)) {
                level(d, year, sem, true);
            } else if (year == 0 && !optional && parse_year(f)) {
                level(d, parse_year(f), 0, false);
            } else if (year != 0 && sem == 0 && !optional && parse_semester(f)) {
                level(d, year, parse_semester(f), false);
            } else {
                add_subject(d, year, sem, optional);
            }
        }
    }
};

}  // namespace

int parse_year(std::string_view f) { return prefixed_number(f, {"anul", "an", "year", "anii"}); }

int parse_semester(std::string_view f) {
    const int n = prefixed_number(f, {"semestrul", "semestru", "semester", "semestre", "sem"});
    return n <= 3 ? n : 0;
}

bool is_optional_group(std::string_view f) {
    return f.starts_with("optional") || f.starts_with("facultativ") || f.starts_with("electiv") ||
           f.starts_with("cursuri optionale") || f == "optionale";
}

std::string resource_type(std::string_view f) {
    auto starts = [&](std::string_view p) { return f.starts_with(p); };
    if (starts("curs")) return "curs";
    if (starts("lab")) return "laborator";
    if (starts("seminar") || starts("sem ") || f == "sem") return "seminar";
    if (starts("proiect") || starts("project")) return "proiect";
    if (starts("tema") || starts("teme") || starts("homework")) return "tema";
    if (starts("examen") || starts("exam") || starts("partial") || starts("recapitulare")) return "examen";
    if (starts("colocviu")) return "colocviu";
    if (starts("test") || starts("model")) return "test";
    return {};
}

int AcademicTree::find(const fs::path& rel) const {
    const std::wstring k = key_of(rel);
    for (size_t i = 0; i < subjects.size(); ++i)
        if (key_of(subjects[i].rel) == k) return static_cast<int>(i);
    return -1;
}

AcademicTree scan_academic(const Config& cfg) {
    AcademicTree tree;
    tree.root = cfg.root;
    std::error_code ec;
    tree.root_exists = fs::is_directory(cfg.root, ec);
    if (tree.root_exists) Walker{cfg.root, tree}.level(cfg.root, 0, 0, false);
    uint64_t h = fnv1a("tree", 4);
    for (const AcademicSubject& s : tree.subjects) {
        const std::wstring k = key_of(s.rel);
        h = fnv1a(k.data(), k.size() * sizeof(wchar_t), h);
    }
    tree.fingerprint = h;
    for (int c = 0; c < static_cast<int>(cfg.subjects.size()); ++c) {
        const Subject& sub = cfg.subjects[c];
        if (sub.keep) continue;
        const int i = tree.find(sub.dest);
        if (i >= 0) tree.subjects[i].config_subject = c;
        else tree.missing_config.push_back(c);
    }
    return tree;
}

fs::path valid_destination(const Config& cfg, const AcademicTree& tree, const fs::path& rel) {
    if (!is_safe_relative(rel)) return {};
    if (tree.find(rel) >= 0) return cfg.root / rel;
    for (const Subject& s : cfg.subjects)
        if (!s.keep && key_of(s.dest) == key_of(rel)) return cfg.root / s.dest;
    return {};
}

bool resolve_subject(const Config& cfg, const AcademicTree& tree, std::string_view text, std::string& label,
                     fs::path& rel, std::string& error) {
    const std::string f = fold(text);
    for (const Subject& s : cfg.subjects)
        if (!s.keep && fold(s.code) == f) {
            label = s.code;
            rel = s.dest;
            return true;
        }
    int hit = -1, hits = 0;
    for (size_t i = 0; i < tree.subjects.size(); ++i)
        if (fold(tree.subjects[i].name) == f) { hit = static_cast<int>(i); ++hits; }
    if (hits == 1) {
        const AcademicSubject& a = tree.subjects[hit];
        label = a.config_subject >= 0 ? cfg.subjects[a.config_subject].code : a.name;
        rel = a.rel;
        return true;
    }
    if (hits > 1) {
        error = "'" + std::string(text) + "' matches several folders: give the relative path";
        return false;
    }
    const fs::path p = utf8_path(text);
    if (!valid_destination(cfg, tree, p).empty()) {
        const int i = tree.find(p);
        label = i >= 0 ? tree.subjects[i].name : path_utf8(p.filename());
        rel = i >= 0 ? tree.subjects[i].rel : p;
        return true;
    }
    error = "'" + std::string(text) + "' is not a configured subject or an existing subject folder";
    return false;
}

}  // namespace fsolve
