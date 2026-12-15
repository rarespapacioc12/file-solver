#include "check.hpp"
#include "cli.hpp"

using namespace fsolve;

static Mode mode_of(std::vector<std::wstring> argv) { return select_mode(parse_args(argv)); }

TEST(cli_watch_only_without_arguments_or_with_autostart_config) {
    CHECK(mode_of({}) == Mode::Watch);
    CHECK(mode_of({L"--autostart"}) == Mode::Watch);
    CHECK(mode_of({L"--config", L"x.cfg"}) == Mode::Watch);
    CHECK(mode_of({L"--config", L"x.cfg", L"--autostart"}) == Mode::Watch);
}

TEST(cli_empty_or_missing_values_are_usage_errors) {
    CHECK(mode_of({L"--explain", L""}) == Mode::Usage);
    CHECK(mode_of({L"--explain"}) == Mode::Usage);
    CHECK(mode_of({L"--evaluate", L""}) == Mode::Usage);
    CHECK(mode_of({L"--evaluate"}) == Mode::Usage);
    CHECK(mode_of({L"--config", L""}) == Mode::Usage);
    CHECK(mode_of({L"--config"}) == Mode::Usage);
    CHECK(mode_of({L"--config", L"", L"--dry-run"}) == Mode::Usage);
    CHECK(mode_of({L"--explain", L"", L"--config", L"x.cfg"}) == Mode::Usage);
    // PowerShell 5.1 drops "" arguments: the next flag must not be taken as the value.
    CHECK(mode_of({L"--config", L"--autostart"}) == Mode::Usage);
    CHECK(mode_of({L"--config", L"--dry-run"}) == Mode::Usage);
    CHECK(mode_of({L"--explain", L"--dry-run"}) == Mode::Usage);
    const Args a = parse_args({L"--explain", L""});
    CHECK(a.has_explain);
    CHECK(a.bad);
}

TEST(cli_tools_and_sorting_modes) {
    CHECK(mode_of({L"--explain", L"a.pdf"}) == Mode::Explain);
    CHECK(mode_of({L"--config", L"c", L"--explain", L"a.pdf"}) == Mode::Explain);
    CHECK(mode_of({L"--evaluate", L"D:\\uni"}) == Mode::Evaluate);
    CHECK(mode_of({L"--dry-run"}) == Mode::Once);
    CHECK(mode_of({L"--once", L"--rescan"}) == Mode::Once);
    CHECK(mode_of({L"--install"}) == Mode::Install);
    CHECK(mode_of({L"--uninstall"}) == Mode::Uninstall);
    const Args a = parse_args({L"--config", L"c.cfg", L"--explain", L"a.pdf"});
    CHECK(a.has_config && a.config == L"c.cfg");
    CHECK(a.explain == L"a.pdf");
}

TEST(cli_conflicts_and_unknowns_are_usage_errors) {
    CHECK(mode_of({L"--rescan"}) == Mode::Usage);  // would otherwise start the watcher
    CHECK(mode_of({L"--bogus"}) == Mode::Usage);
    CHECK(mode_of({L"a.pdf"}) == Mode::Usage);
    CHECK(mode_of({L"--explain", L"a", L"--evaluate", L"b"}) == Mode::Usage);
    CHECK(mode_of({L"--explain", L"a", L"--once"}) == Mode::Usage);
    CHECK(mode_of({L"--explain", L"a", L"--explain", L"b"}) == Mode::Usage);
    CHECK(mode_of({L"--install", L"--uninstall"}) == Mode::Usage);
    CHECK(mode_of({L"--install", L"--once"}) == Mode::Usage);
    CHECK(mode_of({L"--dry-run", L"--autostart"}) == Mode::Usage);
    CHECK(mode_of({L"--config", L"a", L"--config", L"b"}) == Mode::Usage);
}
