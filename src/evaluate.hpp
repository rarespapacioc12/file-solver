#pragma once
#include "classifier.hpp"
#include "config.hpp"
#include "semantic.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace fsolve {

// Accuracy of the classifier on folders the user already sorted by hand:
// every file under root/<subject.dest> is assumed to belong to that subject.

struct EvalWrong {
    std::string file;       // path relative to the evaluated root, UTF-8
    int predicted = -1;     // subject index the classifier would move it to
    std::vector<int> scores;
};

struct SubjectEval {
    int files = 0;
    int correct = 0;    // would be moved into its own folder
    int wrong = 0;      // would be moved into another subject's folder
    int undecided = 0;  // would stay in Downloads (no winner, or a keep decoy won)
    std::vector<EvalWrong> wrongs;
};

// Counts one classified file whose true subject is `truth`.
void tally(const Config& cfg, int truth, const Decision& d, const std::string& file, SubjectEval& out);

struct EvalTotals {
    int files = 0, correct = 0, wrong = 0, undecided = 0;
    int moved() const { return correct + wrong; }
    // 1.0 when nothing would move: callers print "n/a" for that (see moved()).
    double precision() const { return moved() ? double(correct) / moved() : 1.0; }
    double recall() const { return files ? double(correct) / files : 0.0; }
};
EvalTotals totals(const std::vector<SubjectEval>& subjects);

struct EvalLimits {
    size_t max_files = 200;            // per subject
    uint64_t max_bytes = 50ull << 20;  // larger files are skipped
};

// Files of one subject folder worth classifying: no binaries, build outputs, VCS
// or vendored dependency folders; documents first, then sources, then the rest
// (path order inside each group), at most `max_files`.
// Folders never worth reading: hidden/dot folders, VCS, IDE state, build trees, vendored deps.
bool is_skipped_dir(const std::wstring& name);

std::vector<std::filesystem::path> eval_candidates(const std::filesystem::path& dir, const EvalLimits& lim);

// Semantic stage measured on hand-sorted folders, leave-one-out (each file is
// judged by profiles built from the OTHER files), so it is never graded on
// documents it learned from. The interesting part is "rescued": files the
// keyword rules left in Downloads that the semantic stage would propose.
struct EvalDoc {
    int truth = -1;      // Config::subjects index
    TermVec vec;         // term_vector of meta + name + text (empty = no text)
    Decision d;          // the keyword decision for it
    std::string name;    // folded stem
    std::string file;    // for the report
};
struct SemanticEval {
    int files = 0;
    int propose = 0, propose_correct = 0;  // proposals and how many named the true subject
    int ambiguous = 0, ambiguous_has_truth = 0;  // "needs review", and how often the truth was among the candidates
    int none = 0;                          // abstained
    int rescued = 0, rescued_wrong = 0;    // keyword-undecided files proposed correctly / wrongly
    int keyword_undecided = 0;
    // Proposals with confidence >= min_confidence, and how many of them named the true subject:
    // this is what the "move without asking" threshold is calibrated on.
    struct Bucket { double min_confidence = 0; int proposals = 0, correct = 0; };
    std::vector<Bucket> buckets;
    int hint_strong = 0, hint_correct = 0;  // files whose name shape pointed at one subject, and how often rightly
    std::vector<std::string> wrong;        // "file: proposed X (truth Y)"
};
inline constexpr double kEvalDupCap = 0.97;  // documents this similar to the query count as copies of it
SemanticEval evaluate_semantic(const Config& cfg, const std::vector<EvalDoc>& docs);

// What --evaluate needs per file, so a rerun only reads files that changed. Keyed by
// path + size + mtime and a fingerprint of everything that shapes the result (config
// text, extractor and semantic versions): change a keyword and the entries are
// recomputed, tune the ranking and they are reused.
struct EvalCacheEntry {
    bool failed = false;  // extraction failed (counted as undecided)
    TermVec vec;          // empty = no usable text
    Decision d;
};
class EvalCache {
public:
    EvalCache(std::filesystem::path file, uint64_t fingerprint);
    const EvalCacheEntry* find(const std::string& key, uint64_t size, uint64_t mtime) const;
    void put(const std::string& key, uint64_t size, uint64_t mtime, EvalCacheEntry e);
    bool save() const;  // keeps only the entries used in this run
    size_t hits = 0, misses = 0;

private:
    struct Slot { uint64_t size = 0, mtime = 0; EvalCacheEntry e; mutable bool used = false; };
    std::filesystem::path file_;
    uint64_t fp_;
    std::unordered_map<std::string, Slot> slots_;
};

}  // namespace fsolve
