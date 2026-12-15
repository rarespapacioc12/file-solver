#include "check.hpp"
#include "mover.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

TEST(mover_candidate_names) {
    CHECK(candidate_name(L"Curs 5.pdf", 0) == fs::path(L"Curs 5.pdf"));
    CHECK(candidate_name(L"Curs 5.pdf", 2) == fs::path(L"Curs 5 (2).pdf"));
    CHECK(candidate_name(L"README", 1) == fs::path(L"README (1)"));
}

TEST(mover_creates_destination_and_moves) {
    tst::TempDir t("mover");
    tst::write_file(t.path / "a.txt", "hello");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "a.txt", t.path / "x" / "y", ec);
    CHECK(!ec);
    CHECK(dst == t.path / "x" / "y" / "a.txt");
    CHECK(!fs::exists(t.path / "a.txt"));
    CHECK_EQ(tst::read_file(dst), std::string("hello"));
}

TEST(mover_never_overwrites) {
    tst::TempDir t("mover");
    fs::create_directories(t.path / "dst");
    tst::write_file(t.path / "dst" / "a.txt", "old");
    tst::write_file(t.path / "a.txt", "new");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "a.txt", t.path / "dst", ec);
    CHECK(!ec);
    CHECK(dst == t.path / "dst" / "a (1).txt");
    CHECK_EQ(tst::read_file(t.path / "dst" / "a.txt"), std::string("old"));
    CHECK_EQ(tst::read_file(dst), std::string("new"));
}

TEST(mover_reports_missing_source) {
    tst::TempDir t("mover");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "missing.txt", t.path / "dst", ec);
    CHECK(static_cast<bool>(ec));
    CHECK(dst.empty());
}
