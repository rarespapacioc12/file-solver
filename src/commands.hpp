#pragma once
#include "academic.hpp"
#include "config.hpp"
#include "extract.hpp"
#include "review.hpp"
#include "semantic.hpp"
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>

namespace fsolve {

// Everything a command needs: the loaded config (downloads/desktop resolved),
// the per-user data folder (%LOCALAPPDATA%\FileSolver) and where to print.
struct AppContext {
    Config cfg;
    std::filesystem::path data;
    FILE* out = stdout;
};

inline constexpr const char* kJournalFile = "moves.tsv";
inline constexpr const char* kReviewFile = "review.tsv";
inline constexpr const char* kCorrectionsFile = "corrections.tsv";
inline constexpr const char* kDocCacheFile = "docs.tsv";
inline constexpr const char* kAiCacheFile = "ai-cache.tsv";
std::filesystem::path data_path(const AppContext& ctx, const char* name);

ExtractOptions extract_options(const Config& cfg, bool meta);

// Subject profiles from the tree (doc cache in the data folder) plus the
// user's corrections as curated examples. Returns a one-line summary.
std::string build_semantic(const AppContext& ctx, const AcademicTree& tree, SemanticIndex& idx,
                           const std::function<void(const std::string&)>& progress = {});

// The commands. Return a process exit code (0 = ok).
int cmd_scan(const AppContext& ctx);                      // --scan: folder tree (+ profiles if semantic = on)
int cmd_review(const AppContext& ctx);                    // --review: open suggestions
int cmd_accept(const AppContext& ctx, const std::string& id, const std::string& to, const std::string& reason);
int cmd_reject(const AppContext& ctx, const std::string& id, const std::string& reason);
int cmd_journal(const AppContext& ctx, size_t last = 30);  // --journal: recent moves
int cmd_undo(const AppContext& ctx, const std::string& spec);
int cmd_correct(const AppContext& ctx, const std::filesystem::path& file, const std::string& to, const std::string& reason);
int cmd_corrections(const AppContext& ctx);
int cmd_forget(const AppContext& ctx, const std::string& id);

}  // namespace fsolve
