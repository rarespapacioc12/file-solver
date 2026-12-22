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
        cfg = parse_config("root = " + path_utf8(root) + "\n[PF]\ndest = AN 2\\PF\next = .hs\n!6 haskell\nname !1 tema\n");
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

TEST(sorter_decoy_winner_keeps_file_and_remembers_it) {
    Fixture f;
    f.cfg = parse_config("root = " + path_utf8(f.root) +
                         "\n[PF]\ndest = PF\n!6 haskell\n[ASC]\ndest = keep\n6 assembly\n6 registri\n");
    tst::write_file(f.dl / "lab.txt", "assembly x86: registri, haskell");  // ASC 12 vs PF 6
    tst::write_file(f.dl / "tema.txt", "haskell haskell assembly");        // PF 12 vs ASC 6
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "lab.txt") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "lab.txt"));
    CHECK(s.handle(f.dl / "lab.txt") == Outcome::Skipped);  // verdict cached like other keeps
    CHECK(s.handle(f.dl / "tema.txt") == Outcome::Moved);
    CHECK(fs::exists(f.root / "PF" / "tema.txt"));
    CHECK(!fs::exists(f.root / "keep"));
    CHECK_EQ(std::distance(fs::directory_iterator(f.root), fs::directory_iterator{}), 1);
}

namespace {
// test_workspace/{Downloads,Desktop,uni} with Desktop organization on.
struct DeskFixture {
    tst::TempDir t{"desk"};
    fs::path dl = t.path / "Downloads", desk = t.path / "Desktop", root = t.path / "uni";
    Config cfg;
    std::unique_ptr<SeenCache> cache;
    explicit DeskFixture(const char* mode = "desktop") {
        fs::create_directories(dl);
        cfg = parse_config("root = " + path_utf8(root) + "\nnon_academic = " + mode +
                           "\n[PF]\ndest = AN 2\\PF\next = .hs\n!6 haskell\n2 lambda\n"
                           "[OPT]\ndest = keep\n50 programare competitiva\n"
                           "[category Screenshots]\ndest = Images\\Screenshots\next = .png\nname screenshot*\n"
                           "[category Images]\ndest = Images\next = .png .jpg\n"
                           "[category PDFs]\ndest = Documents\\PDFs\next = .pdf\n"
                           "[category Text]\ndest = Documents\next = .txt\n");
        cfg.downloads = dl;
        cfg.desktop = desk;
        cache = std::make_unique<SeenCache>(t.path / "seen.txt", 1);
    }
    std::string png() const { return std::string("\x89PNG\r\n\x1A\n", 8) + "data"; }
};
}  // namespace

TEST(sorter_files_non_uni_material_into_desktop_category) {
    DeskFixture f;
    tst::write_file(f.dl / "Screenshot_2026.png", f.png());
    tst::write_file(f.dl / "vacanta.jpg", "\xFF\xD8\xFF\xE0 jpeg");
    tst::write_file(f.dl / "lista.txt", "lapte, oua, paine");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "Screenshot_2026.png") == Outcome::Filed);
    CHECK(s.handle(f.dl / "vacanta.jpg") == Outcome::Filed);
    CHECK(s.handle(f.dl / "lista.txt") == Outcome::Filed);
    CHECK(fs::exists(f.desk / "Images" / "Screenshots" / "Screenshot_2026.png"));
    CHECK(fs::exists(f.desk / "Images" / "vacanta.jpg"));
    CHECK(fs::exists(f.desk / "Documents" / "lista.txt"));
    CHECK(!fs::exists(f.dl / "lista.txt"));
}

TEST(sorter_uni_material_still_goes_to_subject) {
    DeskFixture f;
    tst::write_file(f.dl / "tema.hs", "main = haskell haskell");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "tema.hs") == Outcome::Moved);
    CHECK(fs::exists(f.root / "AN 2" / "PF" / "tema.hs"));
    CHECK(!fs::exists(f.desk));
}

TEST(sorter_academic_evidence_keeps_file_in_downloads) {
    DeskFixture f;
    // An anchor hit below min_score: possibly uni material, so not filed on the Desktop.
    tst::write_file(f.dl / "notite.txt", "ceva despre haskell");
    // A decoy (elective) win: stays, as before.
    tst::write_file(f.dl / "pc.txt", "programare competitiva runda 3");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "notite.txt") == Outcome::Kept);
    CHECK(s.handle(f.dl / "pc.txt") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "notite.txt"));
    CHECK(fs::exists(f.dl / "pc.txt"));
    CHECK(!fs::exists(f.desk));
}

TEST(sorter_keep_mode_never_touches_desktop) {
    DeskFixture f("keep");
    tst::write_file(f.dl / "vacanta.jpg", "\xFF\xD8\xFF\xE0 jpeg");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "vacanta.jpg") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "vacanta.jpg"));
    CHECK(!fs::exists(f.desk));
}

TEST(sorter_type_mismatch_stays_in_downloads) {
    DeskFixture f;
    tst::write_file(f.dl / "poza.jpg", "MZ\x90 this is really a program");
    tst::write_file(f.dl / "doc.pdf", "<html>not a pdf</html>");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "poza.jpg") == Outcome::Kept);
    CHECK(s.handle(f.dl / "doc.pdf") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "poza.jpg"));
    CHECK(fs::exists(f.dl / "doc.pdf"));
    CHECK(s.handle(f.dl / "poza.jpg") == Outcome::Skipped);  // verdict cached
}

TEST(sorter_unmatched_extension_stays) {
    DeskFixture f;
    tst::write_file(f.dl / "date.bin", "\x01\x02\x03");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "date.bin") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "date.bin"));
}

TEST(sorter_desktop_dry_run_moves_nothing) {
    DeskFixture f;
    tst::write_file(f.dl / "vacanta.png", f.png());
    Sorter s(f.cfg, *f.cache, true);
    CHECK(s.handle(f.dl / "vacanta.png") == Outcome::Filed);
    CHECK(fs::exists(f.dl / "vacanta.png"));
    CHECK(!fs::exists(f.desk));
    CHECK(s.handle(f.dl / "vacanta.png") == Outcome::Filed);  // dry run caches nothing
}

TEST(sorter_desktop_never_overwrites) {
    DeskFixture f;
    fs::create_directories(f.desk / "Images");
    tst::write_file(f.desk / "Images" / "vacanta.png", "old");
    tst::write_file(f.dl / "vacanta.png", f.png());
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "vacanta.png") == Outcome::Filed);
    CHECK_EQ(tst::read_file(f.desk / "Images" / "vacanta.png"), std::string("old"));
    CHECK(fs::exists(f.desk / "Images" / "vacanta (1).png"));
}

TEST(sorter_desktop_retries_locked_file_without_reclassifying) {
    DeskFixture f;
    const fs::path p = f.dl / "vacanta.png";
    tst::write_file(p, f.png());
    // Readable by others but not deletable/renamable: the move fails with a sharing violation.
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(p) == Outcome::Retry);
    CloseHandle(h);
    CHECK(s.handle(p) == Outcome::Filed);
    CHECK(fs::exists(f.desk / "Images" / "vacanta.png"));
}

TEST(sorter_skips_symbolic_links) {
    DeskFixture f;
    tst::write_file(f.t.path / "target.txt", "lapte");
    const fs::path link = f.dl / "link.txt";
    if (!CreateSymbolicLinkW(link.c_str(), (f.t.path / "target.txt").c_str(),
                             SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        std::printf("  (symlink test skipped: no privilege)\n");
        return;
    }
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(link) == Outcome::Skipped);
    CHECK(fs::is_symlink(link));
    CHECK(!fs::exists(f.desk));
}

TEST(sorter_skips_cloud_placeholders) {
    DeskFixture f;
    const fs::path p = f.dl / "remote.txt";
    tst::write_file(p, "lapte");
    CHECK(SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_OFFLINE));
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(p) == Outcome::Skipped);
    CHECK(fs::exists(p));
    SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
}

TEST(sorter_course_extension_hint_keeps_file_in_downloads) {
    DeskFixture f;
    f.cfg.categories.push_back({"Code", L"Code", {".hs"}, {}});
    tst::write_file(f.dl / "ex.hs", "main = print 1");  // PF's .hs hint, no anchor
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "ex.hs") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "ex.hs"));
}
