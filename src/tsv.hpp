#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// Tab-separated records, one per line, UTF-8. Fields escape \t \n \r and \ as
// \t \n \r \\ so any text (file names, reasons) round-trips.
std::string tsv_escape(std::string_view s);
std::string tsv_unescape(std::string_view s);
std::string tsv_join(const std::vector<std::string>& fields);  // escapes each field
std::vector<std::string> tsv_split(std::string_view line);     // unescapes each field

// Appends one line (opened, written, flushed, closed: safe to share between the
// watcher and a CLI command). Returns false if the file cannot be written.
bool tsv_append(const std::filesystem::path& file, const std::vector<std::string>& fields);
// All records of a file (missing file = none). Blank and '#' lines are skipped.
std::vector<std::vector<std::string>> tsv_read(const std::filesystem::path& file);
// Rewrites a whole file through a temporary + rename (for caches only).
bool tsv_rewrite(const std::filesystem::path& file, const std::vector<std::vector<std::string>>& rows);

// Short random-looking id ("a3f09c1e") for records a user may type.
std::string new_record_id(std::string_view salt);
std::string now_stamp();  // "2026-12-16 14:03:22" local time
int64_t parse_i64(std::string_view s, int64_t fallback = 0);

}  // namespace fsolve
