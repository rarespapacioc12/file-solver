#include "check.hpp"
#include "academic.hpp"
#include "fold.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
struct Workspace {
    tst::TempDir t{"acad"};
    fs::path root = t.path / "Facultate";
    void dir(const fs::path& rel) { fs::create_directories(root / rel); }
    void file(const fs::path& rel, std::string_view body = "x") {
        fs::create_directories((root / rel).parent_path());
        tst::write_file(root / rel, body);
    }
    Config cfg(const std::string& sections = "") const {
        return parse_config("root = " + path_utf8(root) + "\n" + sections);
    }
};
const AcademicSubject* by_name(const AcademicTree& t, std::string_view name) {
    for (const auto& s : t.subjects)
        if (s.name == name) return &s;
    return nullptr;
}
}  // namespace

TEST(academic_parses_year_and_semester_names) {
    CHECK_EQ(parse_year("an 1"), 1);
    CHECK_EQ(parse_year("anul 2"), 2);
    CHECK_EQ(parse_year("anul iii"), 3);
    CHECK_EQ(parse_year("year 3"), 3);
    CHECK_EQ(parse_year("an2"), 2);
    CHECK_EQ(parse_year("analiza"), 0);
    CHECK_EQ(parse_year("an"), 0);
    CHECK_EQ(parse_semester("semestrul 1"), 1);
    CHECK_EQ(parse_semester("sem ii"), 2);
    CHECK_EQ(parse_semester("semester 2"), 2);
    CHECK_EQ(parse_semester("seminar 1"), 0);
    CHECK_EQ(parse_semester("semestrul 9"), 0);
    CHECK(is_optional_group("optionale"));
    CHECK(is_optional_group(fold("Opționale anul 3")));
    CHECK(!is_optional_group("pa"));
    CHECK_EQ(resource_type("curs 5"), std::string("curs"));
    CHECK_EQ(resource_type("lab 10"), std::string("laborator"));
    CHECK_EQ(resource_type("data structures project"), std::string(""));
}

TEST(academic_scans_standard_layout_with_varied_spelling) {
    Workspace w;
    w.file("AN 1/Semestrul 1/Materie A/curs1.pdf");
    w.file("AN 1/Semestrul 1/Materie A/Lab 1/main.cpp");
    w.file("AN 1/Semestrul 1/Materie A/Cursuri/c2.pdf");
    w.dir("AN 1/Semestrul 2");
    w.file("Anul 2/Sem 1/Materie B/x.pdf");
    const AcademicTree t = scan_academic(w.cfg());
    CHECK(t.root_exists);
    CHECK_EQ(t.subjects.size(), size_t(2));
    const auto* a = by_name(t, "Materie A");
    CHECK(a != nullptr);
    if (a) {
        CHECK_EQ(a->year, 1);
        CHECK_EQ(a->semester, 1);
        CHECK_EQ(a->files, 3);
        CHECK(a->rel == fs::path(L"AN 1\\Semestrul 1\\Materie A"));
        CHECK(!a->optional);
        CHECK(a->resource_types == (std::vector<std::string>{"curs", "laborator"}));
    }
    const auto* b = by_name(t, "Materie B");
    CHECK(b && b->year == 2 && b->semester == 1);
}

TEST(academic_supports_optionals_and_nonstandard_folders) {
    Workspace w;
    w.file("AN 3/Optionale/Robotica/r.pdf");
    w.file("AN 3/Semestrul 2/Opționale/Calcul cuantic/q.pdf");
    w.file("AN 3/Practica/p.pdf");  // year, no semester
    w.file("Limba engleza/e.pdf");  // no year at all
    w.file("AN 1/Semestrul 1/.git/HEAD");  // hidden/VCS never a subject
    w.dir("AN 1/Semestrul 1/node_modules");
    const AcademicTree t = scan_academic(w.cfg());
    const auto* r = by_name(t, "Robotica");
    CHECK(r && r->optional && r->year == 3 && r->semester == 0);
    const auto* q = by_name(t, "Calcul cuantic");
    CHECK(q && q->optional && q->year == 3 && q->semester == 2);
    const auto* p = by_name(t, "Practica");
    CHECK(p && !p->optional && p->year == 3 && p->semester == 0);
    const auto* e = by_name(t, "Limba engleza");
    CHECK(e && e->year == 0 && e->semester == 0);
    CHECK(by_name(t, ".git") == nullptr);
    CHECK(by_name(t, "node_modules") == nullptr);
    CHECK(by_name(t, "Optionale") == nullptr);
}

TEST(academic_links_config_subjects_and_reports_missing_folders) {
    Workspace w;
    w.file("AN 2/Semestrul 1/AF/x.pdf");
    const Config cfg = w.cfg("[AF]\ndest = an 2\\semestrul 1\\af\n[SABD]\ndest = AN 2\\Semestrul 1\\SABD\n[OPT]\ndest = keep\n");
    const AcademicTree t = scan_academic(cfg);
    CHECK_EQ(t.subjects.size(), size_t(1));
    CHECK_EQ(t.subjects[0].config_subject, 0);  // matched case-insensitively
    CHECK(t.missing_config == std::vector<int>{1});
}

TEST(academic_new_folder_is_discovered_and_fingerprint_changes) {
    Workspace w;
    w.file("AN 1/Semestrul 1/A/x.pdf");
    const Config cfg = w.cfg();
    const AcademicTree t1 = scan_academic(cfg);
    w.dir("AN 1/Semestrul 1/Materie noua");
    const AcademicTree t2 = scan_academic(cfg);
    CHECK_EQ(t2.subjects.size(), size_t(2));
    CHECK(t1.fingerprint != t2.fingerprint);
    CHECK_EQ(scan_academic(cfg).fingerprint, t2.fingerprint);
}

TEST(academic_validates_proposed_destinations) {
    Workspace w;
    w.file("AN 1/Semestrul 1/A/x.pdf");
    const Config cfg = w.cfg("[SABD]\ndest = AN 2\\Semestrul 1\\SABD\n");
    const AcademicTree t = scan_academic(cfg);
    CHECK(valid_destination(cfg, t, L"AN 1\\Semestrul 1\\A") == w.root / L"AN 1\\Semestrul 1\\A");
    CHECK(!valid_destination(cfg, t, L"AN 2\\Semestrul 1\\SABD").empty());  // configured, folder created on move
    CHECK(valid_destination(cfg, t, L"AN 1\\Semestrul 1\\Invented").empty());
    CHECK(valid_destination(cfg, t, L"..\\..\\Windows").empty());
    CHECK(valid_destination(cfg, t, L"C:\\Windows").empty());
    CHECK(valid_destination(cfg, t, L"AN 1").empty());  // a year is not a subject
}

TEST(academic_missing_root_is_empty_not_an_error) {
    tst::TempDir t("acad");
    const AcademicTree tree = scan_academic(parse_config("root = " + path_utf8(t.path / "nope") + "\n"));
    CHECK(!tree.root_exists);
    CHECK(tree.subjects.empty());
}
