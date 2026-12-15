#pragma once
#include "classifier.hpp"
#include "config.hpp"
#include "extract.hpp"
#include "seen_cache.hpp"
#include <filesystem>
#include <string_view>
#include <unordered_map>

namespace fsolve {

enum class Outcome {
    Moved,    // moved (or, in dry-run, would be moved)
    Kept,     // not uni material: stays in Downloads
    Skipped,  // ignored: gone, folder, hidden, partial download, already judged
    Retry,    // busy (being written or open elsewhere): try again later
    Error,    // move failed for another reason (logged)
};

bool is_partial_download(std::string_view ext);

// Holds references to cfg and cache; both must outlive the Sorter.
class Sorter {
public:
    Sorter(const Config& cfg, SeenCache& cache, bool dry_run);
    Outcome handle(const std::filesystem::path& file);

private:
    const Config& cfg_;
    Classifier clf_;
    SeenCache& cache_;
    ExtractOptions xopt_;
    bool dry_run_;
    // Decided but not yet movable (e.g. open in a PDF viewer): key -> subject.
    // Retries skip extraction entirely.
    std::unordered_map<uint64_t, int> pending_moves_;
};

}  // namespace fsolve
