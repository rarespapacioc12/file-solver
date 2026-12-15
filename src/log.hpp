#pragma once
#include <filesystem>
#include <string_view>

namespace fsolve {

// Opens (appends to) the log file; if it is over 1 MB it is first renamed to
// "<file>.old". With echo=true every line is also printed to stdout.
// Before log_init, log_line does nothing.
void log_init(const std::filesystem::path& file, bool echo);
void log_line(std::string_view utf8_message);
void log_close();

}  // namespace fsolve
