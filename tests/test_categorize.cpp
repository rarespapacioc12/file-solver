#include "check.hpp"
#include "categorize.hpp"
#include "extract.hpp"
#include "fold.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
const char* kCats =
    "root = C:\\uni\n"
    "[category Screenshots]\ndest = Images\\Screenshots\next = .png .jpg\nname screenshot*\nname captura de ecran\n"
    "[category Images]\ndest = Images\next = .png .jpg .gif\n"
    "[category Installers]\ndest = Installers\next = .exe\nname *setup*\nname *install*\n"
    "[category Executables]\ndest = Executables\next = .exe\n"
    "[category CV]\ndest = Documents\nname cv\n";

std::string cat_of(const Config& cfg, std::string_view stem, std::string_view ext) {
    const int c = Categorizer(cfg).categorize(fold(stem), ext);
    return c < 0 ? "-" : cfg.categories[c].name;
}
}  // namespace

TEST(categorize_name_rules_win_over_plain_extension_rules) {
    const Config cfg = parse_config(kCats);
    CHECK_EQ(cat_of(cfg, "Screenshot_2026-12-01 101010", ".png"), std::string("Screenshots"));
    CHECK_EQ(cat_of(cfg, "Captură de ecran 2026-12-01", ".png"), std::string("Screenshots"));
    CHECK_EQ(cat_of(cfg, "vacanta", ".png"), std::string("Images"));
    CHECK_EQ(cat_of(cfg, "Screenshot_1", ".gif"), std::string("Images"));  // name rule needs its ext list
}

TEST(categorize_leading_wildcard_matches_inside_words) {
    const Config cfg = parse_config(kCats);
    CHECK_EQ(cat_of(cfg, "ChromeSetup", ".exe"), std::string("Installers"));
    CHECK_EQ(cat_of(cfg, "VSCodeUserSetup-x64-1.95", ".exe"), std::string("Installers"));
    CHECK_EQ(cat_of(cfg, "putty", ".exe"), std::string("Executables"));
}

TEST(categorize_name_only_category_takes_any_extension) {
    const Config cfg = parse_config(kCats);
    CHECK_EQ(cat_of(cfg, "CV_Popescu", ".pdf"), std::string("CV"));
    CHECK_EQ(cat_of(cfg, "cvasi", ".pdf"), std::string("-"));  // word edges respected
}

TEST(categorize_unknown_extension_and_star) {
    Config cfg = parse_config(kCats);
    CHECK_EQ(cat_of(cfg, "notes", ".xyz"), std::string("-"));
    CHECK_EQ(cat_of(cfg, "README", ""), std::string("-"));
    cfg = parse_config(std::string(kCats) + "[category Misc]\ndest = Misc\next = *\n");
    CHECK_EQ(cat_of(cfg, "notes", ".xyz"), std::string("Misc"));
    CHECK_EQ(cat_of(cfg, "README", ""), std::string("Misc"));
}

TEST(sniff_kind_recognizes_signatures) {
    using namespace std::string_view_literals;
    CHECK(sniff_kind("%PDF-1.7\n") == FileKind::Pdf);
    CHECK(sniff_kind("PK\x03\x04rest"sv) == FileKind::Zip);
    CHECK(sniff_kind("MZ\x90\0"sv) == FileKind::Exe);
    CHECK(sniff_kind("\x89PNG\r\n\x1A\n...."sv) == FileKind::Png);
    CHECK(sniff_kind("\xFF\xD8\xFF\xE0"sv) == FileKind::Jpeg);
    CHECK(sniff_kind("RIFF\0\0\0\0WEBPVP8 "sv) == FileKind::Webp);
    CHECK(sniff_kind("RIFF\0\0\0\0AVI LIST"sv) == FileKind::Riff);
    CHECK(sniff_kind("\0\0\0\x20" "ftypisom"sv) == FileKind::IsoMedia);
    CHECK(sniff_kind("ID3\x04"sv) == FileKind::Mp3);
    CHECK(sniff_kind("{\\rtf1\\ansi") == FileKind::Rtf);
    std::string tar(512, '\0');
    tar.replace(257, 5, "ustar");
    CHECK(sniff_kind(tar) == FileKind::Tar);
    CHECK(sniff_kind("hello world") == FileKind::Unknown);
    CHECK(sniff_kind("") == FileKind::Unknown);
}

TEST(kind_agrees_only_rejects_contradicting_signatures) {
    CHECK(kind_agrees(".png", FileKind::Png));
    CHECK(!kind_agrees(".jpg", FileKind::Exe));
    CHECK(!kind_agrees(".pdf", FileKind::Unknown));
    CHECK(kind_agrees(".docx", FileKind::Zip));
    CHECK(kind_agrees(".doc", FileKind::Rtf));
    CHECK(kind_agrees(".msi", FileKind::Ole2));
    CHECK(!kind_agrees(".exe", FileKind::Zip));
    CHECK(kind_agrees(".txt", FileKind::Unknown));   // no signature expected
    CHECK(kind_agrees(".cpp", FileKind::Exe));       // text formats are not judged
}

TEST(file_kind_reads_prefix_from_disk) {
    tst::TempDir t("kind");
    tst::write_file(t.path / "a.pdf", "%PDF-1.4 rest");
    CHECK(file_kind(t.path / "a.pdf") == FileKind::Pdf);
    CHECK(file_kind(t.path / "missing.pdf") == FileKind::Unknown);
}
