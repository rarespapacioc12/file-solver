#include "check.hpp"
#include "evaluate.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

static Decision decided(int subject, std::vector<int> scores) {
    Decision d;
    d.subject = subject;
    d.scores = std::move(scores);
    return d;
}

TEST(evaluate_tally_counts_correct_wrong_undecided) {
    const Config cfg = parse_config("root = x\n[PF]\ndest = a\n6 haskell\n[SO]\ndest = b\n6 fork\n"
                                    "[ASC]\ndest = keep\n6 x86\n");
    SubjectEval pf;
    tally(cfg, 0, decided(0, {20, 0, 0}), "lab1.hs", pf);     // correct
    tally(cfg, 0, decided(1, {3, 20, 0}), "notes.pdf", pf);   // wrong: would go to SO
    tally(cfg, 0, decided(-1, {5, 0, 0}), "misc.txt", pf);    // undecided: below thresholds
    tally(cfg, 0, decided(2, {0, 0, 30}), "asm.pdf", pf);     // undecided: a keep decoy won
    CHECK_EQ(pf.files, 4);
    CHECK_EQ(pf.correct, 1);
    CHECK_EQ(pf.wrong, 1);
    CHECK_EQ(pf.undecided, 2);
    CHECK_EQ(pf.wrongs.size(), size_t(1));
    CHECK_EQ(pf.wrongs[0].file, std::string("notes.pdf"));
    CHECK_EQ(pf.wrongs[0].predicted, 1);

    SubjectEval so;
    tally(cfg, 1, decided(1, {0, 40, 0}), "so-lab-1.pdf", so);
    const EvalTotals t = totals({pf, so});
    CHECK_EQ(t.files, 5);
    CHECK_EQ(t.correct, 2);
    CHECK_EQ(t.wrong, 1);
    CHECK_EQ(t.undecided, 2);
    CHECK(t.precision() > 0.66 && t.precision() < 0.67);  // 2 / 3 moved
    CHECK(t.recall() > 0.39 && t.recall() < 0.41);        // 2 / 5 files
}

TEST(evaluate_totals_of_nothing) {
    const EvalTotals t = totals({});
    CHECK_EQ(t.moved(), 0);
    CHECK(t.precision() == 1.0);
    CHECK(t.recall() == 0.0);
}

TEST(evaluate_candidates_skip_binaries_and_build_dirs) {
    tst::TempDir t("eval");
    fs::create_directories(t.path / "build");
    fs::create_directories(t.path / ".git");
    fs::create_directories(t.path / "Lab 1");
    tst::write_file(t.path / "build" / "notes.pdf", "x");
    tst::write_file(t.path / ".git" / "HEAD", "x");
    tst::write_file(t.path / "Lab 1" / "a.exe", "x");
    tst::write_file(t.path / "Lab 1" / "a.in", "x");
    tst::write_file(t.path / "Lab 1" / "empty.txt", "");
    tst::write_file(t.path / "Lab 1" / "main.cpp", "int main(){}");
    tst::write_file(t.path / "Lab 1" / "notes.txt", "x");
    tst::write_file(t.path / "zcurs.pdf", "x");
    EvalLimits lim;
    auto files = eval_candidates(t.path, lim);
    CHECK_EQ(files.size(), size_t(3));
    if (files.size() == 3) {  // documents first, then sources, then the rest
        CHECK(files[0].filename() == "zcurs.pdf");
        CHECK(files[1].filename() == "main.cpp");
        CHECK(files[2].filename() == "notes.txt");
    }
    lim.max_files = 2;
    CHECK_EQ(eval_candidates(t.path, lim).size(), size_t(2));
    CHECK(eval_candidates(t.path / "missing", lim).empty());
}
