#include "check.hpp"
#include "classifier.hpp"
#include "fold.hpp"

using namespace fsolve;

static const Config& test_cfg() {
    static const Config cfg = parse_config(
        "root = C:\\uni\nmin_score = 8\nmin_margin = 1.5\n"
        "[AF]\ndest = AF\n!5 dijkstra\n3 graf*\nname 8 af\nname !2 af-lab\n"
        "[PF]\ndest = PF\next = .hs\n!6 haskell\n4 functor*\n");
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
    auto d = run("x", ".txt", "graf graf graf graf graf dijkstra");
    CHECK_EQ(d.scores[0], 14);
    CHECK_EQ(d.subject, 0);
}

TEST(classifier_uses_extension) {
    auto d = run("tema", ".hs", "functori");
    CHECK_EQ(d.scores[1], 14);
    CHECK_EQ(d.subject, -1);  // no anchor
    CHECK_EQ(run("tema", ".hs", "haskell").subject, 1);
}

TEST(classifier_counts_name_keywords) {
    const Decision d = run("af-lab-3", ".pdf", "");
    CHECK_EQ(d.scores[0], 10);
    CHECK(d.anchored[0]);  // `name !2 af-lab`
    CHECK_EQ(d.subject, 0);
}

TEST(classifier_without_anchor_never_moves) {
    // 12 points of generic evidence, well over min_score and margin, but no anchor.
    const Decision d = run("af", ".pdf", "graf graf");
    CHECK_EQ(d.scores[0], 14);
    CHECK(!d.anchored[0]);
    CHECK_EQ(d.subject, -1);
    CHECK_EQ(d.no_anchor, 0);
    // The same file with one anchor hit moves.
    CHECK_EQ(run("af", ".pdf", "graf graf dijkstra").subject, 0);
    // An anchor in the file name counts too.
    CHECK_EQ(run("Dijkstra", ".pdf", "graf").subject, 0);
}

TEST(classifier_non_anchor_hits_still_score_and_block) {
    // PF's generic hits (functori, .hs) are not enough to move, but they still
    // count as the runner-up against AF: 8 vs 14 fails the 1.5 margin.
    const Decision d = run("x", ".hs", "dijkstra graf functori");
    CHECK_EQ(d.scores[0], 8);
    CHECK_EQ(d.scores[1], 14);
    CHECK_EQ(d.subject, -1);
    CHECK_EQ(d.no_anchor, 1);
}

TEST(classifier_blocked_winner_is_not_replaced_by_runner_up) {
    // PF wins on generic hits but has no anchor; AF (anchored) is second: nothing moves.
    const Decision d = run("x", ".hs", "functori functori functori dijkstra");
    CHECK(d.scores[1] > d.scores[0]);
    CHECK(d.anchored[0] && !d.anchored[1]);
    CHECK_EQ(d.subject, -1);
}

TEST(classifier_decoys_need_no_anchor) {
    const Config cfg = parse_config("root = x\nmin_score = 8\n[PF]\ndest = PF\n!6 haskell\n"
                                    "[ASC]\ndest = keep\n6 assembly\n6 registri\n");
    const Classifier clf(cfg);
    const Decision d = clf.classify("x", ".txt", fold("assembly registri haskell"));
    CHECK_EQ(d.subject, 1);  // the decoy wins: the file stays
    CHECK_EQ(d.no_anchor, -1);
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

TEST(classifier_explain_lists_every_contribution) {
    std::vector<HitInfo> hits;
    static const Classifier clf(test_cfg());
    const Decision d = clf.classify(fold("af haskell"), ".hs", fold("graf grafuri graf graf dijkstra"), &hits);
    auto find = [&](HitSource src, std::string_view pat) -> const HitInfo* {
        for (const auto& h : hits)
            if (h.source == src && h.pattern == pat) return &h;
        return nullptr;
    };
    const HitInfo* graf = find(HitSource::Text, "graf*");
    CHECK(graf != nullptr);
    if (graf) { CHECK_EQ(graf->subject, 0); CHECK_EQ(graf->hits, 3); CHECK_EQ(graf->points, 9); }
    const HitInfo* dij = find(HitSource::Text, "dijkstra");
    CHECK(dij != nullptr);
    if (dij) { CHECK_EQ(dij->hits, 1); CHECK_EQ(dij->points, 5); CHECK(dij->anchor); }
    if (graf) CHECK(!graf->anchor);
    const HitInfo* hsk = find(HitSource::Filename, "haskell");
    CHECK(hsk != nullptr);
    if (hsk) { CHECK_EQ(hsk->subject, 1); CHECK_EQ(hsk->points, 12); }
    const HitInfo* af = find(HitSource::Name, "af");
    CHECK(af != nullptr);
    if (af) CHECK_EQ(af->points, 8);
    const HitInfo* ext = find(HitSource::Ext, ".hs");
    CHECK(ext != nullptr);
    if (ext) { CHECK_EQ(ext->subject, 1); CHECK_EQ(ext->points, 10); }
    CHECK_EQ(hits.size(), size_t(5));
    // The breakdown adds up to the scores.
    std::vector<int> sum(d.scores.size(), 0);
    for (const auto& h : hits) sum[h.subject] += h.points;
    CHECK(sum == d.scores);
    // Without the out-param the decision is identical.
    const Decision d2 = clf.classify(fold("af haskell"), ".hs", fold("graf grafuri graf graf dijkstra"));
    CHECK(d2.scores == d.scores);
    CHECK_EQ(d2.subject, d.subject);
}
