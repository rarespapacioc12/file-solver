#include "check.hpp"
#include "evaluate.hpp"
#include "fold.hpp"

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

TEST(evaluate_semantic_leave_one_out_counts) {
    const Config cfg = fsolve::parse_config(
        "root = x\n[AF]\ndest = AF\n!4 dijkstra\n[PF]\ndest = PF\n6 haskell\n[PC]\ndest = keep\n50 programare competitiva\n");
    const fsolve::Classifier clf(cfg);
    std::vector<fsolve::EvalDoc> docs;
    auto add = [&](int truth, const char* text) {
        fsolve::EvalDoc e;
        e.truth = truth;
        e.vec = fsolve::term_vector(fsolve::fold(text));
        e.d = clf.classify("x", ".txt", fsolve::fold(text));
        e.name = "x";
        e.file = text;
        docs.push_back(std::move(e));
    };
    add(0, "grafuri orientate drumuri minime muchii");
    add(0, "grafuri ponderate arbori partiali muchii");
    add(0, "flux maxim grafuri muchii retele");
    add(1, "functii de ordin inalt liste recursivitate foldr");
    add(1, "clase de tipuri functori monade liste");
    add(1, "functori monade recursivitate foldr");
    add(0, "");  // no text: abstains
    const fsolve::SemanticEval r = fsolve::evaluate_semantic(cfg, docs);
    CHECK_EQ(r.files, 7);
    CHECK(r.none >= 1);
    CHECK_EQ(r.propose + r.ambiguous + r.none, 7);
    CHECK(r.propose_correct >= 4);                   // held-out documents still land on their subject
    CHECK_EQ(r.keyword_undecided, 7);                // no keyword winner in any of them
    CHECK_EQ(r.rescued + r.rescued_wrong, r.propose);
}

TEST(eval_cache_round_trips_a_decision_and_respects_its_fingerprint) {
    tst::TempDir t("evalcache");
    const fs::path file = t.path / "eval-cache.tsv";
    EvalCacheEntry e;
    e.failed = false;
    e.vec = term_vector("grafuri algoritmi parcurgere arbori grafuri");
    e.d = decided(2, {0, 7, 31});
    e.d.best = 31;
    e.d.second = 7;
    e.d.anchored = {false, false, true};
    e.d.no_anchor = 1;
    {
        EvalCache c(file, 111);
        c.put("C:\\x\\a b.pdf", 500, 99, e);
        CHECK(c.save());
    }
    EvalCache same(file, 111);
    const EvalCacheEntry* hit = same.find("C:\\x\\a b.pdf", 500, 99);
    CHECK(hit != nullptr);
    if (hit) {
        CHECK_EQ(hit->d.subject, 2);
        CHECK_EQ(hit->d.best, 31);
        CHECK_EQ(hit->d.no_anchor, 1);
        CHECK_EQ(hit->d.scores.size(), size_t(3));
        CHECK_EQ(hit->d.scores[2], 31);
        CHECK(hit->d.anchored.size() == 3 && hit->d.anchored[2] && !hit->d.anchored[0]);
        CHECK_EQ(hit->vec.size(), e.vec.size());
    }
    // MinGW's file clock counts from 2174, so real mtimes are negative as int64: they must survive the trip.
    const uint64_t odd = static_cast<uint64_t>(-4667423319000000000ll);
    {
        EvalCache c(file, 333);
        c.put("k", 10, odd, e);
        CHECK(c.save());
    }
    CHECK(EvalCache(file, 333).find("k", 10, odd) != nullptr);
    CHECK(same.find("C:\\x\\a b.pdf", 501, 99) == nullptr);      // the file grew
    CHECK(same.find("C:\\x\\a b.pdf", 500, 100) == nullptr);     // the file was touched
    CHECK(EvalCache(file, 222).find("C:\\x\\a b.pdf", 500, 99) == nullptr);  // config/version changed
}
