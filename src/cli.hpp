#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace fsolve {

// What the program was asked to do. Watch is only chosen when the command line
// holds nothing but `--autostart` and/or `--config FILE` (or nothing at all):
// any other or malformed argument is a usage error, never a silent watcher start.
enum class Mode { Usage, Install, Uninstall, Explain, Evaluate, Once, Watch };

struct Args {
    bool once = false, dry_run = false, rescan = false, install = false, uninstall = false, autostart = false;
    bool has_config = false, has_explain = false, has_evaluate = false;  // flag seen (with a non-empty value)
    bool bad = false;  // unknown flag, missing/empty value, or a flag given twice
    std::filesystem::path config, explain, evaluate;
};

// `argv` without the program name.
Args parse_args(const std::vector<std::wstring>& argv);
Mode select_mode(const Args& a);

}  // namespace fsolve
