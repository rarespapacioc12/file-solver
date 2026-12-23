#pragma once
#include "academic.hpp"
#include "classifier.hpp"
#include "config.hpp"
#include "extract.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsolve {

// Sparse bag-of-words vector, sorted by term, L2-normalized. Terms are folded
// words truncated to 7 letters (cheap stemming: "algoritmul", "algoritmi" ->
// "algorit"), with Romanian/English stop words and numbers removed.
using TermVec = std::vector<std::pair<std::string, float>>;

TermVec term_vector(std::string_view folded_text, size_t max_terms = 64);
double cosine(const TermVec& a, const TermVec& b);
std::string encode_terms(const TermVec& v);   // "term:weight term:weight ..."
TermVec decode_terms(std::string_view s);

inline constexpr int kSemanticVersion = 1;    // bump when term_vector or ranking changes

// One destination the semantic stage may propose: a discovered subject folder,
// a configured subject whose folder does not exist yet, or a decoy (elective)
// that can win but never be proposed.
struct SubjectProfile {
    std::string label;             // config code, else folder name
    std::filesystem::path rel;     // relative to root; empty for decoys
    int config_subject = -1;       // Config::subjects index or -1
    bool decoy = false;
    int year = 0, semester = 0;
    bool optional = false;
    std::vector<TermVec> docs;     // one vector per document (plus keyword and correction examples)
    std::vector<int> doc_kind;     // 0 = file in the folder, 1 = config keywords, 2 = user correction
    std::vector<std::string> doc_names;  // folded file stem per doc ("" for keyword/correction examples)
    std::vector<TermVec> wdocs;    // idf-weighted, normalized copies of docs (built by finalize())
    TermVec centroid;              // idf-weighted mean, normalized (built by finalize())
};

// Per-file term vectors of the faculty folder, keyed by path + size + mtime,
// so a rebuild only reads new or changed files.
class DocCache {
public:
    explicit DocCache(std::filesystem::path file = {});  // empty = memory only
    const TermVec* find(const std::string& key, uint64_t size, uint64_t mtime) const;
    void put(const std::string& key, uint64_t size, uint64_t mtime, TermVec v);
    bool save() const;  // keeps only entries used since load
    size_t hits = 0, misses = 0;

private:
    struct Entry { uint64_t size = 0, mtime = 0; TermVec vec; mutable bool used = false; };
    std::filesystem::path file_;
    std::unordered_map<std::string, Entry> entries_;
};

struct Candidate { int profile = -1; double score = 0; };

// "Tema seminar_5 (2).pdf" -> "tema seminar #": the shape of a file name with numbers and
// copy suffixes removed. Empty when the name carries no words worth matching ("scan",
// "img", "main"... are too generic to say anything about a subject).
std::string name_template(std::string_view folded_stem);

// Who else in the faculty folder is called like this? A series of files ("Curs 1", "Curs 2"...)
// almost always belongs to one subject.
struct NameHint {
    int profile = -1;  // the subject holding most files with this name shape
    int count = 0;     // how many
    int others = 0;    // files with the same shape in all other subjects
    bool strong() const { return profile >= 0 && count >= 2 && others == 0; }
};

class SemanticIndex {
public:
    // Builds profiles from the tree's subject folders (reading at most
    // cfg.semantic_docs_per_subject documents each, through `cache`), the config
    // keywords of every subject and decoy, then finalize(). `progress` (optional)
    // is called once per subject.
    void build(const Config& cfg, const AcademicTree& tree, DocCache& cache, const ExtractOptions& xopt,
               const std::function<void(const std::string&)>& progress = {});
    // Low-level, for tests and corrections: add a profile / an example, then finalize().
    int add_profile(SubjectProfile p);
    void add_example(int profile, TermVec v, int kind, std::string name = {});
    void finalize();

    // Best `k` profiles for a document vector (idf-weighted cosine). With
    // exclude_doc = {profile, doc index}, that document is left out of its
    // profile's centroid (leave-one-out evaluation).
    // dup_cap (evaluation only): documents at least this similar to the query are treated as
    // copies of it and left out, so near-duplicates cannot inflate the measured accuracy.
    std::vector<Candidate> rank(const TermVec& doc, size_t k, std::pair<int, int> exclude_doc = {-1, -1},
                                double dup_cap = 2.0) const;
    NameHint name_hint(std::string_view folded_stem, std::pair<int, int> exclude_doc = {-1, -1}) const;
    int find_label(std::string_view label) const;
    int find_rel(const std::filesystem::path& rel) const;
    const std::vector<SubjectProfile>& profiles() const { return profiles_; }
    std::vector<std::string> top_terms(int profile, size_t n) const;
    uint64_t version() const { return version_; }  // changes with any profile content
    uint64_t tree_fingerprint = 0;

private:
    TermVec weighted(const TermVec& v) const;
    TermVec centroid_of(const SubjectProfile& p, const std::vector<char>* skip) const;
    std::vector<SubjectProfile> profiles_;
    std::unordered_map<std::string, std::vector<std::pair<int, int>>> shapes_;  // name shape -> (profile, files)
    std::unordered_map<std::string, float> idf_;
    uint64_t version_ = 0;
};

// The confidence policy of the semantic stage. Deterministic and explainable:
// the score is a heuristic, NOT a calibrated probability.
struct SemanticVerdict {
    enum class Tier {
        None,       // nothing close enough (or no text, or an elective is closest): stays unsorted
        Ambiguous,  // several close candidates: needs review
        Propose,    // one clear candidate: proposed (moved only with semantic_auto_move = on)
    };
    Tier tier = Tier::None;
    int profile = -1;
    double score = 0, second = 0, confidence = 0;
    bool confident = false;      // Propose, and confident enough to move without asking (semantic_auto_confidence)
    NameHint hint;               // what the file's name shape says
    std::vector<Candidate> top;  // best first, at most 3
    std::string reason;
};
const char* tier_name(SemanticVerdict::Tier t);

// doc: the document vector; name: folded file stem; d: the keyword classifier's decision.
// exclude_doc: see SemanticIndex::rank (leave-one-out evaluation).
SemanticVerdict judge(const SemanticIndex& idx, const Config& cfg, const TermVec& doc, std::string_view name,
                      const Decision& d, std::pair<int, int> exclude_doc = {-1, -1}, double dup_cap = 2.0);

}  // namespace fsolve
