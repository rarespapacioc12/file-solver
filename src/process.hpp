#pragma once
#include <string>

namespace fsolve {

struct RunResult {
    bool started = false;
    bool timed_out = false;
    unsigned long exit_code = 0;
    std::string out;  // stdout, at most max_out bytes
};

// Runs `command_line` with no window at IDLE priority inside a Job Object
// (512 MB memory cap; closing the job kills the whole process tree).
// Captures stdout up to max_out bytes; once the cap is reached the child is
// terminated, since we already have all the text we want.
RunResult run_capture(const std::wstring& command_line, size_t max_out, unsigned timeout_ms);

}  // namespace fsolve
