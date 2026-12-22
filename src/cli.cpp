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
    auto text = [&](size_t& i, bool& seen, std::wstring& out) {
        std::filesystem::path p;
        value(i, seen, p);
        out = p.wstring();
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
        else if (s == L"--scan") flag(a.scan);
        else if (s == L"--review") flag(a.review);
        else if (s == L"--journal") flag(a.journal);
        else if (s == L"--corrections") flag(a.corrections);
        else if (s == L"--accept") text(i, a.has_accept, a.accept);
        else if (s == L"--reject") text(i, a.has_reject, a.reject);
        else if (s == L"--undo") text(i, a.has_undo, a.undo);
        else if (s == L"--forget") text(i, a.has_forget, a.forget);
        else if (s == L"--correct") value(i, a.has_correct, a.correct);
        else if (s == L"--to") text(i, a.has_to, a.to);
        else if (s == L"--reason") text(i, a.has_reason, a.reason);
        else a.bad = true;
    }
    return a;
}

Mode select_mode(const Args& a) {
    if (a.bad) return Mode::Usage;
    const bool sorting = a.once || a.dry_run || a.rescan;
    const int tools = a.install + a.uninstall + a.has_explain + a.has_evaluate + a.scan + a.review + a.journal +
                      a.corrections + a.has_accept + a.has_reject + a.has_undo + a.has_correct + a.has_forget;
    if (tools > 1) return Mode::Usage;
    // --to only refines --accept/--correct (and --correct needs it); --reason only annotates a decision.
    if (a.has_to && !(a.has_accept || a.has_correct)) return Mode::Usage;
    if (a.has_correct && !a.has_to) return Mode::Usage;
    if (a.has_reason && !(a.has_accept || a.has_reject || a.has_correct)) return Mode::Usage;
    if (tools == 1) {
        if (sorting || a.autostart) return Mode::Usage;
        if ((a.install || a.uninstall) && a.has_config) return Mode::Usage;
        if (a.install) return Mode::Install;
        if (a.uninstall) return Mode::Uninstall;
        if (a.has_explain) return Mode::Explain;
        if (a.has_evaluate) return Mode::Evaluate;
        if (a.scan) return Mode::Scan;
        if (a.review) return Mode::Review;
        if (a.journal) return Mode::Journal;
        if (a.corrections) return Mode::Corrections;
        if (a.has_accept) return Mode::Accept;
        if (a.has_reject) return Mode::Reject;
        if (a.has_undo) return Mode::Undo;
        if (a.has_correct) return Mode::Correct;
        return Mode::Forget;
    }
    if (sorting) {
        if (a.autostart || !(a.once || a.dry_run)) return Mode::Usage;  // --rescan alone is not a watch request
        return Mode::Once;
    }
    return Mode::Watch;  // nothing, or only --autostart / --config FILE
}

}  // namespace fsolve
