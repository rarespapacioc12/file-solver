#include "evaluate.hpp"
#include "extract.hpp"
#include "tsv.hpp"
#include <algorithm>
#include <array>
#include <cwctype>
#include <string_view>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

bool in(std::wstring_view s, std::initializer_list<std::wstring_view> set) {
    return std::find(set.begin(), set.end(), s) != set.end();
}

std::wstring lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

// Build outputs, test data, media and other files with no text worth classifying.
bool skipped_ext(std::wstring_view e) {
    return in(e, {L".exe", L".dll", L".o", L".obj", L".in", L".out", L".a", L".lib", L".so", L".pdb", L".ilk",
                  L".exp", L".class", L".jar", L".pyc", L".bin", L".dat", L".db", L".sqlite", L".idx", L".pack",
                  L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".ico", L".svg", L".webp", L".mp3", L".mp4",
                  L".wav", L".avi", L".mkv", L".ttf", L".otf", L".woff", L".woff2", L".eot", L".map", L".gz",
                  L".lock", L".cache", L".suo", L".user", L".log"});
}

}  // namespace

// Version control, IDE state, build trees and vendored dependencies or tools.
bool is_skipped_dir(const std::wstring& name) {
    if (name.empty() || name[0] == L'.') return true;
    const std::wstring n = lower(name);
    return n.starts_with(L"cmake-build") ||
           in(n, {L"node_modules", L"build", L"bin", L"obj", L"_deps", L"lib", L"libs", L"packages", L"vendor",
                  L"third_party", L"__pycache__", L"venv", L"env", L"dist", L"target", L"x64", L"debug",
                  L"release", L"jdk", L"jre", L"sqldeveloper"});
}

namespace {

int priority(std::wstring_view e) {
    if (in(e, {L".pdf", L".doc", L".docx", L".ppt", L".pptx", L".odt", L".odp", L".rtf", L".md", L".tex",
               L".ipynb", L".zip", L".rar", L".7z"}))
        return 0;
    if (in(e, {L".c", L".cpp", L".cc", L".h", L".hpp", L".py", L".hs", L".sql", L".cs", L".cshtml", L".java",
               L".pl", L".r", L".rmd", L".js", L".ts", L".html", L".css", L".php", L".sh", L".asm", L".s",
               L".ml", L".v", L".lean", L".kt"}))
        return 1;
    return 2;
}

}  // namespace

void tally(const Config& cfg, int truth, const Decision& d, const std::string& file, SubjectEval& out) {
    ++out.files;
    if (d.subject < 0 || cfg.subjects[d.subject].keep) ++out.undecided;
    else if (d.subject == truth) ++out.correct;
    else {
        ++out.wrong;
        out.wrongs.push_back({file, d.subject, d.scores});
    }
}

EvalTotals totals(const std::vector<SubjectEval>& subjects) {
    EvalTotals t;
    for (const SubjectEval& s : subjects) {
        t.files += s.files;
        t.correct += s.correct;
        t.wrong += s.wrong;
        t.undecided += s.undecided;
    }
    return t;
}

std::vector<fs::path> eval_candidates(const fs::path& dir, const EvalLimits& lim) {
    struct Cand { int prio; fs::path path; };
    std::vector<Cand> cands;
    std::error_code ec;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const fs::directory_entry& de = *it;
        if (de.is_directory(e2)) {
            if (is_skipped_dir(de.path().filename().wstring())) it.disable_recursion_pending();
            continue;
        }
        if (!de.is_regular_file(e2)) continue;
        const std::wstring ext = lower(de.path().extension().wstring());
        if (skipped_ext(ext)) continue;
        const uintmax_t size = de.file_size(e2);
        if (e2 || size == 0 || size > lim.max_bytes) continue;
        cands.push_back({priority(ext), de.path()});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        return a.prio != b.prio ? a.prio < b.prio : a.path < b.path;
    });
    if (cands.size() > lim.max_files) cands.resize(lim.max_files);
    std::vector<fs::path> out;
    out.reserve(cands.size());
    for (Cand& c : cands) out.push_back(std::move(c.path));
    return out;
}

// ----------------------------------------------------------- EvalCache

namespace {
std::string join_ints(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? " " : "") + std::to_string(v[i]);
    return s;
}
std::vector<int> split_ints(std::string_view s) {
    std::vector<int> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string_view::npos) j = s.size();
        if (j > i) v.push_back(static_cast<int>(parse_i64(s.substr(i, j - i))));
        i = j + 1;
    }
    return v;
}
}  // namespace

EvalCache::EvalCache(fs::path file, uint64_t fingerprint) : file_(std::move(file)), fp_(fingerprint) {
    if (file_.empty()) return;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() != 13 || static_cast<uint64_t>(parse_i64(r[3])) != fp_) continue;  // parse_i64 is signed: values are stored as int64 bit patterns
        Slot s;
        s.size = static_cast<uint64_t>(parse_i64(r[1]));
        s.mtime = static_cast<uint64_t>(parse_i64(r[2]));
        s.e.failed = r[4] == "1";
        s.e.vec = decode_terms(r[5]);
        s.e.d.subject = static_cast<int>(parse_i64(r[6], -1));
        s.e.d.best = static_cast<int>(parse_i64(r[7]));
        s.e.d.second = static_cast<int>(parse_i64(r[8]));
        s.e.d.no_anchor = static_cast<int>(parse_i64(r[9], -1));
        s.e.d.scores = split_ints(r[10]);
        for (char c : r[11]) s.e.d.anchored.push_back(c == '1');
        slots_[r[0]] = std::move(s);
    }
}

const EvalCacheEntry* EvalCache::find(const std::string& key, uint64_t size, uint64_t mtime) const {
    auto it = slots_.find(key);
    if (it == slots_.end() || it->second.size != size || it->second.mtime != mtime) return nullptr;
    it->second.used = true;
    return &it->second.e;
}

void EvalCache::put(const std::string& key, uint64_t size, uint64_t mtime, EvalCacheEntry e) {
    Slot s;
    s.size = size;
    s.mtime = mtime;
    s.e = std::move(e);
    s.used = true;
    slots_[key] = std::move(s);
}

bool EvalCache::save() const {
    if (file_.empty()) return true;
    std::vector<std::vector<std::string>> rows;
    for (const auto& [k, s] : slots_) {
        if (!s.used) continue;
        std::string anch;
        for (bool b : s.e.d.anchored) anch.push_back(b ? '1' : '0');
        rows.push_back({k, std::to_string(static_cast<int64_t>(s.size)), std::to_string(static_cast<int64_t>(s.mtime)),
                        std::to_string(static_cast<int64_t>(fp_)), s.e.failed ? "1" : "0",
                        encode_terms(s.e.vec), std::to_string(s.e.d.subject), std::to_string(s.e.d.best),
                        std::to_string(s.e.d.second), std::to_string(s.e.d.no_anchor), join_ints(s.e.d.scores), anch, ""});
    }
    std::sort(rows.begin(), rows.end());
    return tsv_rewrite(file_, rows);
}

SemanticEval evaluate_semantic(const Config& cfg, const std::vector<EvalDoc>& docs) {
    SemanticIndex idx;
    for (int c = 0; c < static_cast<int>(cfg.subjects.size()); ++c) {
        const Subject& s = cfg.subjects[c];
        SubjectProfile p;
        p.label = s.code;
        p.rel = s.dest;
        p.config_subject = c;
        p.decoy = s.keep;
        const int pi = idx.add_profile(std::move(p));
        std::string kw;
        for (const Keyword& k : s.keywords)
            if (!k.name_only)
                for (int r = 0; r < std::min(k.weight, 6); ++r) kw += k.pattern + " . ";
        idx.add_example(pi, term_vector(kw, 96), 1);
    }
    std::vector<int> slot(docs.size(), -1);  // index of each doc inside its profile
    for (size_t i = 0; i < docs.size(); ++i) {
        if (docs[i].truth < 0 || docs[i].vec.empty()) continue;
        slot[i] = static_cast<int>(idx.profiles()[docs[i].truth].docs.size());
        idx.add_example(docs[i].truth, docs[i].vec, 0, docs[i].name);
    }
    idx.finalize();
    SemanticEval r;
    for (double t : {0.95, 0.90, 0.85, 0.80, 0.75, 0.70, 0.65, 0.60, 0.50, 0.0}) r.buckets.push_back({t, 0, 0});
    for (size_t i = 0; i < docs.size(); ++i) {
        const EvalDoc& e = docs[i];
        if (e.truth < 0) continue;
        ++r.files;
        const bool kw_undecided = e.d.subject < 0 || cfg.subjects[e.d.subject].keep;
        if (kw_undecided) ++r.keyword_undecided;
        const SemanticVerdict v = judge(idx, cfg, e.vec, e.name, e.d, {e.truth, slot[i]}, kEvalDupCap);
        if (v.hint.strong()) { ++r.hint_strong; if (v.hint.profile == e.truth) ++r.hint_correct; }
        if (v.tier == SemanticVerdict::Tier::None) { ++r.none; continue; }
        if (v.tier == SemanticVerdict::Tier::Ambiguous) {
            ++r.ambiguous;
            for (const Candidate& c : v.top)
                if (c.profile == e.truth) { ++r.ambiguous_has_truth; break; }
            continue;
        }
        ++r.propose;
        const bool ok = v.profile == e.truth;
        for (SemanticEval::Bucket& b : r.buckets)
            if (v.confidence >= b.min_confidence) { ++b.proposals; if (ok) ++b.correct; }
        if (ok) ++r.propose_correct;
        else r.wrong.push_back(e.file + ": proposed " + idx.profiles()[v.profile].label + " (truth " +
                               cfg.subjects[e.truth].code + ")");
        if (kw_undecided) (ok ? r.rescued : r.rescued_wrong) += 1;
    }
    return r;
}

}  // namespace fsolve
