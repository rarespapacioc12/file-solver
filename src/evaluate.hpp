#pragma once
#include "classifier.hpp"
#include "config.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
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
std::vector<std::filesystem::path> eval_candidates(const std::filesystem::path& dir, const EvalLimits& lim);

}  // namespace fsolve
