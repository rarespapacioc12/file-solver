#include "check.hpp"
#include "fold.hpp"
#include "watcher.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

TEST(watcher_sort_existing_counts_outcomes) {
    tst::TempDir t("watch");
    const fs::path dl = t.path / "dl", root = t.path / "uni";
    fs::create_directories(dl / "subfolder");
    tst::write_file(dl / "tema.hs", "main = print 1");
    tst::write_file(dl / "lista.txt", "lapte oua");
    tst::write_file(dl / "x.pdf.crdownload", "x");
    const Config cfg = parse_config("root = " + path_utf8(root) + "\n[PF]\ndest = PF\next = .hs\nname !1 tema\n");
    SeenCache cache(t.path / "seen.txt", 1);
    Sorter sorter(cfg, cache, false);
    std::vector<fs::path> retry;
    const SortStats st = sort_existing(dl, sorter, &retry);
    CHECK_EQ(st.moved, 1);
    CHECK_EQ(st.kept, 1);
    CHECK_EQ(st.skipped, 2);  // subfolder + partial download
    CHECK(retry.empty());
    CHECK(fs::exists(root / "PF" / "tema.hs"));
}

TEST(watcher_sort_existing_reports_unlistable_dir_as_error) {
    tst::TempDir t("watch");
    const Config cfg = parse_config("root = " + path_utf8(t.path / "uni") + "\n[PF]\ndest = PF\next = .hs\n");
    SeenCache cache(t.path / "seen.txt", 1);
    Sorter sorter(cfg, cache, false);
    const SortStats st = sort_existing(t.path / "does-not-exist", sorter, nullptr);
    CHECK_EQ(st.errors, 1);
}
