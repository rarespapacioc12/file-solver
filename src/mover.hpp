#pragma once
#include <filesystem>
#include <system_error>

namespace fsolve {

// attempt 0 -> "Curs 5.pdf", attempt n -> "Curs 5 (n).pdf"
std::filesystem::path candidate_name(const std::filesystem::path& filename, int attempt);

// Moves src into dir (created if needed), never overwriting: picks the first
// free candidate_name. Returns the final path, or an empty path with ec set
// (ec holds the Win32 error, e.g. ERROR_SHARING_VIOLATION while a viewer has it open).
std::filesystem::path move_into(const std::filesystem::path& src, const std::filesystem::path& dir,
                                std::error_code& ec);
// Same, but the file is named after `name` (candidates "name", "name (1)", ...): used by undo.
std::filesystem::path move_into_named(const std::filesystem::path& src, const std::filesystem::path& dir,
                                      const std::filesystem::path& name, std::error_code& ec);

}  // namespace fsolve
