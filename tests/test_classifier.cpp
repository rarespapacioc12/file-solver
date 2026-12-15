#include "check.hpp"
#include "classifier.hpp"
#include "fold.hpp"

using namespace fsolve;

static const Config& test_cfg() {
    static const Config cfg = parse_config(
        "root = C:\\uni\nmin_score = 8\nmin_margin = 1.5\n"
        "[AF]\ndest = AF\n5 dijkstra\n3 graf*\nname 8 af\n"
        "[PF]\ndest = PF\next = .hs\n6 haskell\n4 functor*\n");
    return cfg;
}

static Decision run(std::string_view name, std::string_view ext, std::string_view text) {
    static const Classifier clf(test_cfg());
    return clf.classify(fold(name), ext, fold(text));
}

TEST(classifier_picks_subject_with_enough_evidence) {
    auto d = run("tema", ".txt", "Algoritmul lui Dijkstra pe grafuri orientate");
    CHECK_EQ(d.subject, 0);
    CHECK_EQ(d.best, 8);
}

TEST(classifier_leaves_weak_evidence_alone) {
    CHECK_EQ(run("x", ".pdf", "un graf simplu").subject, -1);
}

TEST(classifier_caps_repeated_keyword) {
    auto d = run("x", ".txt", "graf graf graf graf graf");
    CHECK_EQ(d.scores[0], 9);
    CHECK_EQ(d.subject, 0);
}

TEST(classifier_uses_extension) {
    auto d = run("tema", ".hs", "");
    CHECK_EQ(d.subject, 1);
    CHECK_EQ(d.scores[1], 10);
}

TEST(classifier_counts_name_keywords) {
    CHECK_EQ(run("af-lab-3", ".pdf", "").subject, 0);
}

TEST(classifier_text_keywords_in_name_count_double) {
    auto d = run("Haskell notes", ".pdf", "");
    CHECK_EQ(d.scores[1], 12);
    CHECK_EQ(d.subject, 1);
}

TEST(classifier_requires_margin_over_runner_up) {
    CHECK_EQ(run("x", ".txt", "dijkstra haskell functor").subject, 1);           // 10 vs 5
    CHECK_EQ(run("x", ".txt", "dijkstra grafuri haskell functor").subject, -1);  // 10 vs 8
}
