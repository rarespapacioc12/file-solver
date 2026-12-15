#include "cli.hpp"
#include <string_view>

namespace fsolve {

Args parse_args(const std::vector<std::wstring>& argv) {
    Args a;
    auto flag = [&](bool& b) {
        if (b) a.bad = true;  // given twice
        b = true;
    };
    // A value flag needs a following, non-empty argument that is not itself a flag
    // (PowerShell 5.1 drops "" arguments, so `--config "" --once` arrives as
    // `--config --once`). An empty value is consumed; a flag-like one is left to be parsed.
    auto value = [&](size_t& i, bool& seen, std::filesystem::path& out) {
        if (seen) a.bad = true;
        seen = true;
        if (i + 1 >= argv.size() || argv[i + 1].empty() || argv[i + 1].starts_with(L"--")) {
            a.bad = true;
            if (i + 1 < argv.size() && argv[i + 1].empty()) ++i;
            return;
        }
        out = argv[++i];
    };
    for (size_t i = 0; i < argv.size(); ++i) {
        const std::wstring_view s = argv[i];
        if (s == L"--once") flag(a.once);
        else if (s == L"--dry-run") flag(a.dry_run);
        else if (s == L"--rescan") flag(a.rescan);
        else if (s == L"--install") flag(a.install);
        else if (s == L"--uninstall") flag(a.uninstall);
        else if (s == L"--autostart") flag(a.autostart);
        else if (s == L"--config") value(i, a.has_config, a.config);
        else if (s == L"--explain") value(i, a.has_explain, a.explain);
        else if (s == L"--evaluate") value(i, a.has_evaluate, a.evaluate);
        else a.bad = true;
    }
    return a;
}

Mode select_mode(const Args& a) {
    if (a.bad) return Mode::Usage;
    const bool sorting = a.once || a.dry_run || a.rescan;
    const int tools = a.install + a.uninstall + a.has_explain + a.has_evaluate;
    if (tools > 1) return Mode::Usage;
    if (tools == 1) {
        if (sorting || a.autostart) return Mode::Usage;
        if ((a.install || a.uninstall) && a.has_config) return Mode::Usage;
        if (a.install) return Mode::Install;
        if (a.uninstall) return Mode::Uninstall;
        return a.has_explain ? Mode::Explain : Mode::Evaluate;
    }
    if (sorting) {
        if (a.autostart || !(a.once || a.dry_run)) return Mode::Usage;  // --rescan alone is not a watch request
        return Mode::Once;
    }
    return Mode::Watch;  // nothing, or only --autostart / --config FILE
}

}  // namespace fsolve
