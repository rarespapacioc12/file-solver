#pragma once
#include "sorter.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace fsolve {

struct SortStats { int moved = 0, filed = 0, queued = 0, kept = 0, skipped = 0, retry = 0, errors = 0; };
std::string describe(const SortStats& s);

// Handles every entry currently in `dir`. Busy files are appended to *retry (if given).
SortStats sort_existing(const std::filesystem::path& dir, Sorter& sorter, std::vector<std::filesystem::path>* retry);

// Sorts what is already there, then blocks (0% CPU) on ReadDirectoryChangesW and
// handles each new or changed file once it has been quiet for quiet_ms. Busy files
// are retried with exponential backoff (up to 5 min apart). Returns only on failure.
bool watch_downloads(const std::filesystem::path& dir, Sorter& sorter, unsigned quiet_ms = 3000);

// Gives idle memory back to Windows.
void trim_memory();

}  // namespace fsolve
