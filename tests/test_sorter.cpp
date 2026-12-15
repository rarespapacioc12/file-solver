#include "check.hpp"
#include "sorter.hpp"
#include "fold.hpp"
#include <memory>
#include <windows.h>

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
struct Fixture {
    tst::TempDir t{"sorter"};
    fs::path dl = t.path / "dl";
    fs::path root = t.path / "uni";
    Config cfg;
    std::unique_ptr<SeenCache> cache;
    Fixture() {
        fs::create_directories(dl);
        cfg = parse_config("root = " + path_utf8(root) + "\n[PF]\ndest = AN 2\\PF\next = .hs\n6 haskell\n");
        cache = std::make_unique<SeenCache>(t.path / "seen.txt", 1);
    }
};
}  // namespace

TEST(sorter_moves_matching_file_into_subject_folder) {
    Fixture f;
    tst::write_file(f.dl / "tema.hs", "main = print 1\n");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "tema.hs") == Outcome::Moved);
    CHECK(fs::exists(f.root / "AN 2" / "PF" / "tema.hs"));
    CHECK(!fs::exists(f.dl / "tema.hs"));
}

TEST(sorter_keeps_unrelated_file_and_remembers_it) {
    Fixture f;
    tst::write_file(f.dl / "lista.txt", "lapte, oua, paine");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "lista.txt") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "lista.txt"));
    CHECK(s.handle(f.dl / "lista.txt") == Outcome::Skipped);
}

TEST(sorter_dry_run_moves_nothing) {
    Fixture f;
    tst::write_file(f.dl / "tema.hs", "main = print 1\n");
    Sorter s(f.cfg, *f.cache, true);
    CHECK(s.handle(f.dl / "tema.hs") == Outcome::Moved);
    CHECK(fs::exists(f.dl / "tema.hs"));
    CHECK(!fs::exists(f.root));
}

TEST(sorter_ignores_partial_downloads) {
    Fixture f;
    tst::write_file(f.dl / "curs.hs.crdownload", "x");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "curs.hs.crdownload") == Outcome::Skipped);
}

TEST(sorter_retries_file_still_open_for_writing) {
    Fixture f;
    const fs::path p = f.dl / "tema.hs";
    tst::write_file(p, "x");
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                           nullptr);
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(p) == Outcome::Retry);
    CloseHandle(h);
    CHECK(s.handle(p) == Outcome::Moved);
}

TEST(sorter_retries_zero_byte_placeholder) {
    Fixture f;
    const fs::path p = f.dl / "tema.hs";
    tst::write_file(p, "");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(p) == Outcome::Retry);
    CHECK(fs::exists(p));
    CHECK(s.handle(p) == Outcome::Retry);  // not cached
    tst::write_file(p, "main = print 1\n");
    CHECK(s.handle(p) == Outcome::Moved);
}
