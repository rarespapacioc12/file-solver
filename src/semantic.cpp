#include "semantic.hpp"
#include "evaluate.hpp"
#include "fold.hpp"
#include "seen_cache.hpp"
#include "tsv.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdio>
#include <unordered_set>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

constexpr size_t kStem = 7;

const std::unordered_set<std::string_view>& stop_words() {
    static const std::unordered_set<std::string_view> s = {
        // Romanian
        "si", "sau", "dar", "iar", "care", "este", "sunt", "fie", "din", "pentru", "prin", "despre", "intre",
        "catre", "dupa", "inainte", "fara", "sub", "peste", "acest", "aceasta", "acesta", "aceste", "acestei",
        "acestui", "aceea", "acel", "acela", "acele", "cel", "cea", "cei", "cele", "mai", "foarte", "doar",
        "inca", "deja", "unde", "cand", "cum", "ce", "cine", "daca", "atunci", "astfel", "deci", "insa",
        "asupra", "fost", "fiind", "avea", "are", "au", "avem", "aveti", "poate", "pot", "trebuie", "unei",
        "unui", "unor", "una", "unu", "doi", "doua", "trei", "lui", "lor", "ale", "alte", "alt", "alta",
        "toate", "toti", "tot", "orice", "fiecare", "nici", "nu", "da", "ca", "cu", "de", "la", "pe", "in",
        "se", "sa", "va", "vor", "am", "ai", "ati", "vom", "noi", "voi", "ei", "ele", "el", "ea", "eu", "tu",
        "lucru", "exemplu", "exemple", "pagina", "figura", "tabel", "capitol",
        // English
        "the", "and", "for", "are", "with", "that", "this", "from", "have", "has", "was", "were", "will",
        "can", "not", "but", "all", "any", "each", "which", "their", "there", "these", "those", "into",
        "than", "then", "them", "they", "you", "your", "our", "its", "also", "such", "may", "use", "used",
        "using", "one", "two", "three", "page", "figure", "table", "chapter", "example", "http", "https",
        "www", "com", "html", "pdf",
    };
    return s;
}

TermVec normalized(std::unordered_map<std::string, float>& m, size_t max_terms) {
    TermVec v(m.begin(), m.end());
    if (v.size() > max_terms) {
        std::nth_element(v.begin(), v.begin() + static_cast<long>(max_terms), v.end(),
                         [](const auto& a, const auto& b) { return a.second > b.second || (a.second == b.second && a.first < b.first); });
        v.resize(max_terms);
    }
    double n = 0;
    for (const auto& [t, w] : v) n += double(w) * w;
    n = std::sqrt(n);
    if (n > 0)
        for (auto& [t, w] : v) w = static_cast<float>(w / n);
    std::sort(v.begin(), v.end());
    return v;
}

std::wstring lower_key(const fs::path& p) {
    std::wstring w = p.lexically_normal().wstring();
    for (wchar_t& c : w) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
    return w;
}

}  // namespace

TermVec term_vector(std::string_view text, size_t max_terms) {
    std::unordered_map<std::string, float> tf;
    const auto& stop = stop_words();
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && !Matcher::is_word(text[i])) ++i;
        size_t j = i;
        while (j < text.size() && Matcher::is_word(text[j])) ++j;
        const std::string_view w = text.substr(i, j - i);
        i = j;
        if (w.size() < 3 || w.size() > 30) continue;
        if (std::all_of(w.begin(), w.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
        if (stop.count(w)) continue;
        tf[std::string(w.substr(0, kStem))] += 1;
    }
    for (auto& [t, c] : tf) c = 1.0f + std::log(c);  // sublinear tf
    return normalized(tf, max_terms);
}

double cosine(const TermVec& a, const TermVec& b) {
    double s = 0;
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const int c = a[i].first.compare(b[j].first);
        if (c == 0) s += double(a[i++].second) * b[j++].second;
        else if (c < 0) ++i;
        else ++j;
    }
    return s;
}

std::string encode_terms(const TermVec& v) {
    std::string s;
    char buf[32];
    for (const auto& [t, w] : v) {
        if (!s.empty()) s.push_back(' ');
        std::snprintf(buf, sizeof buf, ":%.4f", w);
        s += t + buf;
    }
    return s;
}

TermVec decode_terms(std::string_view s) {
    TermVec v;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string_view::npos) j = s.size();
        const std::string_view tok = s.substr(i, j - i);
        i = j + 1;
        const size_t colon = tok.rfind(':');
        if (colon == std::string_view::npos || colon == 0) continue;
        const float w = std::strtof(std::string(tok.substr(colon + 1)).c_str(), nullptr);
        if (w > 0) v.emplace_back(std::string(tok.substr(0, colon)), w);
    }
    std::sort(v.begin(), v.end());
    return v;
}

// ---------------------------------------------------------------- DocCache

DocCache::DocCache(fs::path file) : file_(std::move(file)) {
    if (file_.empty()) return;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() != 5 || parse_i64(r[3]) != kExtractorVersion * 100 + kSemanticVersion) continue;
        entries_[r[0]] = {static_cast<uint64_t>(parse_i64(r[1])), static_cast<uint64_t>(parse_i64(r[2])), decode_terms(r[4])};
    }
}

const TermVec* DocCache::find(const std::string& key, uint64_t size, uint64_t mtime) const {
    auto it = entries_.find(key);
    if (it == entries_.end() || it->second.size != size || it->second.mtime != mtime) return nullptr;
    it->second.used = true;
    return &it->second.vec;
}

void DocCache::put(const std::string& key, uint64_t size, uint64_t mtime, TermVec v) {
    Entry e{size, mtime, std::move(v)};
    e.used = true;
    entries_[key] = std::move(e);
}

bool DocCache::save() const {
    if (file_.empty()) return true;
    std::vector<std::vector<std::string>> rows;
    for (const auto& [k, e] : entries_)
        if (e.used)
            rows.push_back({k, std::to_string(e.size), std::to_string(e.mtime),
                            std::to_string(kExtractorVersion * 100 + kSemanticVersion), encode_terms(e.vec)});
    std::sort(rows.begin(), rows.end());
    return tsv_rewrite(file_, rows);
}

// ----------------------------------------------------------- SemanticIndex

int SemanticIndex::add_profile(SubjectProfile p) {
    profiles_.push_back(std::move(p));
    return static_cast<int>(profiles_.size()) - 1;
}

void SemanticIndex::add_example(int profile, TermVec v, int kind) {
    if (profile < 0 || profile >= static_cast<int>(profiles_.size()) || v.empty()) return;
    profiles_[profile].docs.push_back(std::move(v));
    profiles_[profile].doc_kind.push_back(kind);
}

void SemanticIndex::build(const Config& cfg, const AcademicTree& tree, DocCache& cache, const ExtractOptions& xopt,
                          const std::function<void(const std::string&)>& progress) {
    profiles_.clear();
    tree_fingerprint = tree.fingerprint;
    // Config subjects (with or without a folder) and decoys first, so labels are the codes.
    for (int c = 0; c < static_cast<int>(cfg.subjects.size()); ++c) {
        const Subject& s = cfg.subjects[c];
        SubjectProfile p;
        p.label = s.code;
        p.config_subject = c;
        p.decoy = s.keep;
        if (!s.keep) {
            p.rel = s.dest;
            const int t = tree.find(s.dest);
            if (t >= 0) {
                p.year = tree.subjects[t].year;
                p.semester = tree.subjects[t].semester;
                p.optional = tree.subjects[t].optional;
            }
        }
        // Keyword pseudo-document: each pattern repeated by (capped) weight.
        std::string kw;
        for (const Keyword& k : s.keywords) {
            if (k.name_only) continue;
            for (int r = 0; r < std::min(k.weight, 6); ++r) kw += k.pattern + " . ";
        }
        const int idx = add_profile(std::move(p));
        add_example(idx, term_vector(fold(kw), 96), 1);
    }
    // Discovered folders that no config subject points at: known from disk only.
    for (const AcademicSubject& a : tree.subjects) {
        if (a.config_subject >= 0) continue;
        SubjectProfile p;
        p.label = a.name;
        p.rel = a.rel;
        p.year = a.year;
        p.semester = a.semester;
        p.optional = a.optional;
        add_profile(std::move(p));
    }
    // Documents of every existing folder.
    EvalLimits lim;
    lim.max_files = static_cast<size_t>(std::max(1, cfg.semantic_docs_per_subject));
    for (int pi = 0; pi < static_cast<int>(profiles_.size()); ++pi) {
        SubjectProfile& p = profiles_[pi];
        if (p.decoy || p.rel.empty()) continue;
        const fs::path dir = cfg.root / p.rel;
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        if (progress) progress(p.label);
        for (const fs::path& file : eval_candidates(dir, lim)) {
            WIN32_FILE_ATTRIBUTE_DATA fa;
            if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &fa)) continue;
            const uint64_t size = (uint64_t(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
            const uint64_t mtime = (uint64_t(fa.ftLastWriteTime.dwHighDateTime) << 32) | fa.ftLastWriteTime.dwLowDateTime;
            const std::string key = path_utf8(file.lexically_relative(cfg.root));
            TermVec v;
            if (const TermVec* hit = cache.find(key, size, mtime)) {
                v = *hit;
                ++cache.hits;
            } else {
                const std::string ext = [&] {
                    std::string e = path_utf8(file.extension());
                    for (char& ch : e) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                    return e;
                }();
                const Extracted ex = extract_text(file, ext, xopt);
                if (ex.status == ExtractStatus::Failed) continue;  // transient: try next build
                v = term_vector(ex.meta + " " + fold(path_utf8(file.stem())) + " " + ex.text);
                cache.put(key, size, mtime, v);
                ++cache.misses;
            }
            add_example(pi, std::move(v), 0);
        }
    }
    finalize();
}

void SemanticIndex::finalize() {
    // Subject-level document frequency: a term in every profile carries no information.
    std::unordered_map<std::string, int> df;
    int n = 0;
    for (const SubjectProfile& p : profiles_) {
        if (p.docs.empty()) continue;
        ++n;
        std::unordered_set<std::string> seen;
        for (const TermVec& d : p.docs)
            for (const auto& [t, w] : d) seen.insert(t);
        for (const std::string& t : seen) ++df[t];
    }
    idf_.clear();
    for (const auto& [t, c] : df) idf_[t] = static_cast<float>(std::log(1.0 + double(n) / c));
    uint64_t h = fnv1a("profiles", 8);
    for (SubjectProfile& p : profiles_) {
        p.centroid = centroid_of(p, -1);
        h = fnv1a(p.label.data(), p.label.size(), h);
        const std::string enc = encode_terms(p.centroid);
        h = fnv1a(enc.data(), enc.size(), h);
    }
    const int ver = kSemanticVersion;
    version_ = fnv1a(&ver, sizeof ver, h);
}

TermVec SemanticIndex::weighted(const TermVec& v) const {
    std::unordered_map<std::string, float> m;
    for (const auto& [t, w] : v) {
        auto it = idf_.find(t);
        if (it != idf_.end() && it->second > 0) m[t] = w * it->second;
    }
    return normalized(m, 4096);
}

TermVec SemanticIndex::centroid_of(const SubjectProfile& p, int skip_doc) const {
    std::unordered_map<std::string, float> m;
    for (size_t i = 0; i < p.docs.size(); ++i) {
        if (static_cast<int>(i) == skip_doc) continue;
        // Config keywords and corrections are curated: they weigh like 3 documents.
        const float k = p.doc_kind[i] == 0 ? 1.0f : 3.0f;
        for (const auto& [t, w] : p.docs[i]) m[t] += k * w;
    }
    for (auto& [t, w] : m) {
        auto it = idf_.find(t);
        w *= it == idf_.end() ? 0.0f : it->second;
    }
    return normalized(m, 512);
}

std::vector<Candidate> SemanticIndex::rank(const TermVec& doc, size_t k, std::pair<int, int> exclude) const {
    const TermVec q = weighted(doc);
    std::vector<Candidate> c;
    if (q.empty()) return c;
    for (int i = 0; i < static_cast<int>(profiles_.size()); ++i) {
        const TermVec& cent = i == exclude.first ? centroid_of(profiles_[i], exclude.second) : profiles_[i].centroid;
        const double s = cosine(q, cent);
        if (s > 0) c.push_back({i, s});
    }
    std::sort(c.begin(), c.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    if (c.size() > k) c.resize(k);
    return c;
}

int SemanticIndex::find_label(std::string_view label) const {
    for (size_t i = 0; i < profiles_.size(); ++i)
        if (profiles_[i].label == label) return static_cast<int>(i);
    return -1;
}

int SemanticIndex::find_rel(const fs::path& rel) const {
    const std::wstring k = lower_key(rel);
    for (size_t i = 0; i < profiles_.size(); ++i)
        if (!profiles_[i].rel.empty() && lower_key(profiles_[i].rel) == k) return static_cast<int>(i);
    return -1;
}

std::vector<std::string> SemanticIndex::top_terms(int profile, size_t n) const {
    TermVec c = profiles_[profile].centroid;
    std::sort(c.begin(), c.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<std::string> out;
    for (size_t i = 0; i < c.size() && i < n; ++i) out.push_back(c[i].first);
    return out;
}

// ------------------------------------------------------------------ policy

const char* tier_name(SemanticVerdict::Tier t) {
    switch (t) {
        case SemanticVerdict::Tier::None: return "none";
        case SemanticVerdict::Tier::Ambiguous: return "ambiguous";
        case SemanticVerdict::Tier::Propose: return "propose";
    }
    return "?";
}

SemanticVerdict judge(const SemanticIndex& idx, const Config& cfg, const TermVec& doc, std::string_view name,
                      const Decision& d, std::pair<int, int> exclude_doc) {
    SemanticVerdict v;
    if (doc.empty()) {
        v.reason = "no text to compare";
        return v;
    }
    v.top = idx.rank(doc, 3, exclude_doc);
    if (v.top.empty()) {
        v.reason = "no subject shares vocabulary with it";
        return v;
    }
    const auto& profs = idx.profiles();
    const Candidate best = v.top[0];
    const SubjectProfile& bp = profs[best.profile];
    v.profile = best.profile;
    v.score = best.score;
    v.second = v.top.size() > 1 ? v.top[1].score : 0.0;
    char buf[160];
    if (bp.decoy) {
        std::snprintf(buf, sizeof buf, "closest to %s (an elective/decoy, %.2f): stays", bp.label.c_str(), v.score);
        v.reason = buf;
        return v;
    }
    if (v.score < cfg.semantic_min_similarity) {
        std::snprintf(buf, sizeof buf, "best %s %.2f < semantic_min_similarity %.2f", bp.label.c_str(), v.score,
                      cfg.semantic_min_similarity);
        v.reason = buf;
        return v;
    }
    // Agreement with independent evidence: the keyword classifier's best real subject, or the label in the name.
    int kw_best = -1, kw_score = 0;
    for (size_t s = 0; s < d.scores.size(); ++s)
        if (!cfg.subjects[s].keep && d.scores[s] > kw_score) { kw_score = d.scores[s]; kw_best = static_cast<int>(s); }
    const bool kw_agrees = kw_best >= 0 && kw_best == bp.config_subject;
    bool name_agrees = false;
    {
        const std::string lab = fold(bp.label);
        size_t pos = name.find(lab);
        while (pos != std::string_view::npos) {
            const bool l = pos == 0 || !Matcher::is_word(name[pos - 1]);
            const bool r = pos + lab.size() >= name.size() || !Matcher::is_word(name[pos + lab.size()]);
            if (l && r && !lab.empty()) { name_agrees = true; break; }
            pos = name.find(lab, pos + 1);
        }
    }
    const double margin = v.score - v.second;
    auto clamp01 = [](double x) { return x < 0 ? 0.0 : x > 1 ? 1.0 : x; };
    v.confidence = 0.5 * clamp01((v.score - cfg.semantic_min_similarity) / (1.0 - cfg.semantic_min_similarity)) +
                   0.3 * clamp01(cfg.semantic_min_margin > 0 ? margin / (3 * cfg.semantic_min_margin) : 1.0) +
                   0.1 * kw_agrees + 0.1 * name_agrees;
    const SubjectProfile& sp = profs[v.top.size() > 1 ? v.top[1].profile : best.profile];
    if (margin < cfg.semantic_min_margin && !(kw_agrees && name_agrees)) {
        v.tier = SemanticVerdict::Tier::Ambiguous;
        std::snprintf(buf, sizeof buf, "%s %.2f vs %s %.2f: too close (margin < %.2f)", bp.label.c_str(), v.score,
                      sp.label.c_str(), v.second, cfg.semantic_min_margin);
        v.reason = buf;
        return v;
    }
    v.tier = SemanticVerdict::Tier::Propose;
    std::snprintf(buf, sizeof buf, "similar to the %s documents (%.2f, next %s %.2f)%s%s", bp.label.c_str(), v.score,
                  v.top.size() > 1 ? sp.label.c_str() : "-", v.second, kw_agrees ? "; keyword scores agree" : "",
                  name_agrees ? "; name agrees" : "");
    v.reason = buf;
    return v;
}

}  // namespace fsolve
