#pragma once
#include "academic.hpp"
#include "ai.hpp"
#include "categorize.hpp"
#include "classifier.hpp"
#include "config.hpp"
#include "extract.hpp"
#include "journal.hpp"
#include "review.hpp"
#include "seen_cache.hpp"
#include "semantic.hpp"
#include <filesystem>
#include <functional>
#include <string_view>
#include <unordered_map>

namespace fsolve {

enum class Outcome {
    Moved,    // moved into a subject folder (or, in dry-run, would be)
    Filed,    // not uni material, moved into a Desktop category folder (or, in dry-run, would be)
    Queued,   // stays in Downloads with a suggestion in the review queue (uncertain or AI-assisted)
    Kept,     // stays in Downloads (not uni material, or uncertain)
    Skipped,  // ignored: gone, folder, hidden, link/reparse point, cloud placeholder, partial download, already judged
    Retry,    // busy (being written or open elsewhere): try again later
    Error,    // move failed for another reason (logged)
};

bool is_partial_download(std::string_view ext);

// A file may go to a Desktop category only if the academic classifier found no
// academic evidence at all: no winner, best score below min_score (this also
// covers decoys: electives stay in Downloads) and no anchor hit for any real
// subject, and the extension is not a course extension hint (`ext` of a real
// subject: .hs, .java, .asm, ...). Anything "almost academic" stays in Downloads.
bool no_academic_evidence(const Config& cfg, const Decision& d, std::string_view ext);

// Optional collaborators (all owned by the caller, all may be null). Without
// them the Sorter behaves exactly as the keyword + Desktop sorter.
struct SorterServices {
    Journal* journal = nullptr;          // every move is journaled (undo, recovery)
    ReviewQueue* review = nullptr;       // where uncertain suggestions go (needed by the semantic stage)
    Corrections* corrections = nullptr;  // the user's corrections: identical content goes where the user said
    SemanticIndex* semantic = nullptr;   // subject profiles (used when cfg.semantic is on)
    const AcademicTree* tree = nullptr;  // folder tree: validates every non-keyword destination
    AiProvider* ai = nullptr;            // disambiguates "ambiguous" semantic verdicts
    AiCache* ai_cache = nullptr;
    std::function<void()> refresh;       // called before the semantic stage (rebuilds stale profiles)
};

// Algorithm versions recorded with every suggestion and correction.
std::string algorithm_version(const SemanticIndex* idx, const AiProvider* ai);

// Holds references to cfg and cache; both must outlive the Sorter.
class Sorter {
public:
    Sorter(const Config& cfg, SeenCache& cache, bool dry_run);
    void attach(SorterServices s);
    Outcome handle(const std::filesystem::path& file);

private:
    const Config& cfg_;
    Classifier clf_;
    Categorizer cat_;
    SeenCache& cache_;
    ExtractOptions xopt_;
    bool dry_run_;
    // Decided but not yet movable (e.g. open in a PDF viewer). Retries skip extraction entirely.
    struct Target {
        std::filesystem::path dir;  // absolute destination folder
        std::string label;          // subject code or "desktop:<category>" for the log
        std::string kind;           // subject | desktop | correction | semantic (journal kind)
    };
    std::unordered_map<uint64_t, Target> pending_moves_;
    SorterServices svc_;

    std::filesystem::path move_file(const std::filesystem::path& file, const Target& t, std::error_code& ec);
    std::filesystem::path checked_dest(const std::filesystem::path& rel) const;
    Outcome queue(const std::filesystem::path& file, uint64_t key, uint64_t size, uint64_t mtime, ReviewItem item);
};

}  // namespace fsolve
