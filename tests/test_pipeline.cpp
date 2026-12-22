// End-to-end Sorter tests with every service attached, on a temporary
// test_workspace/{Downloads,Desktop,Facultate}. No real folders, no network.
#include "check.hpp"
#include "fold.hpp"
#include "sorter.hpp"
#include <memory>

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
struct Pipeline {
    tst::TempDir t{"pipe"};
    fs::path dl = t.path / "Downloads", desk = t.path / "Desktop", root = t.path / "Facultate", data = t.path / "data";
    Config cfg;
    std::unique_ptr<SeenCache> cache;
    std::unique_ptr<Journal> journal;
    std::unique_ptr<ReviewQueue> review;
    std::unique_ptr<Corrections> corrections;
    AcademicTree tree;
    SemanticIndex idx;
    MockProvider mock;
    std::unique_ptr<AiCache> ai_cache;

    void file(const fs::path& p, std::string_view body) {
        fs::create_directories(p.parent_path());
        tst::write_file(p, body);
    }
    explicit Pipeline(const std::string& extra = "") {
        fs::create_directories(dl);
        fs::create_directories(data);
        file(root / "AN 2/Semestrul 1/AF/curs1.txt", "Grafuri orientate, parcurgere BFS si DFS, drumuri minime, Dijkstra.");
        file(root / "AN 2/Semestrul 1/AF/curs2.txt", "Arbori partiali de cost minim: Kruskal si Prim, grafuri ponderate, muchii.");
        file(root / "AN 2/Semestrul 1/AF/lab3.txt", "Flux maxim in retele de transport, Ford Fulkerson, grafuri bipartite.");
        file(root / "AN 1/Semestrul 2/SD/curs1.txt", "Arbori binari de cautare, heapuri, tabele de dispersie, stive si cozi.");
        file(root / "AN 1/Semestrul 2/SD/curs2.txt", "Arbori echilibrati AVL, treapuri, liste inlantuite si complexitate.");
        file(root / "AN 3/Optionale/Robotica/r1.txt", "Roboti mobili, senzori, cinematica bratelor robotice si navigatie.");
        cfg = parse_config("root = " + path_utf8(root) + "\nsemantic = on\nnon_academic = desktop\nmin_score = 12\n" + extra +
                           "\n[AF]\ndest = AN 2\\Semestrul 1\\AF\n!10 algoritmi fundamentali\n4 dijkstra\n"
                           "[SD]\ndest = AN 1\\Semestrul 2\\SD\n!10 structuri de date\n3 avl\n"
                           "[PC]\ndest = keep\n50 programare competitiva\n"
                           "[category Text]\ndest = Documents\next = .txt\n"
                           "[category Images]\ndest = Images\next = .png\n");
        cfg.downloads = dl;
        cfg.desktop = desk;
        cache = std::make_unique<SeenCache>(data / "seen.txt", 1);
        journal = std::make_unique<Journal>(data / "moves.tsv");
        review = std::make_unique<ReviewQueue>(data / "review.tsv");
        corrections = std::make_unique<Corrections>(data / "corrections.tsv");
        ai_cache = std::make_unique<AiCache>(data / "ai.tsv");
        rebuild();
    }
    void rebuild() {
        tree = scan_academic(cfg);
        DocCache dc;
        idx.build(cfg, tree, dc, ExtractOptions{});
    }
    SorterServices services(bool with_ai = false) {
        SorterServices s;
        s.journal = journal.get();
        s.review = review.get();
        s.corrections = corrections.get();
        s.semantic = &idx;
        s.tree = &tree;
        s.ai_cache = ai_cache.get();
        if (with_ai) s.ai = &mock;
        return s;
    }
};
}  // namespace

TEST(pipeline_keyword_winner_moves_and_is_journaled) {
    Pipeline p;
    p.file(p.dl / "curs.txt", "Algoritmi fundamentali: Dijkstra pe grafuri.");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "curs.txt") == Outcome::Moved);
    CHECK(fs::exists(p.root / "AN 2/Semestrul 1/AF/curs.txt"));
    const auto recs = p.journal->records();
    CHECK(recs.size() == 1 && recs[0].kind == "subject" && recs[0].label == "AF");
    std::string msg;
    CHECK(p.journal->undo("last", msg));
    CHECK(fs::exists(p.dl / "curs.txt"));
}

TEST(pipeline_semantic_proposal_goes_to_review_not_moved) {
    Pipeline p;
    // AF material without any AF keyword: the keyword rules cannot place it.
    p.file(p.dl / "tema.txt", "Tema: grafuri ponderate, arbore partial de cost minim, muchii si drumuri minime.");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "tema.txt") == Outcome::Queued);
    CHECK(fs::exists(p.dl / "tema.txt"));      // not moved
    CHECK(!fs::exists(p.desk));                 // and not filed on the Desktop either
    const auto items = p.review->open_items();
    CHECK_EQ(items.size(), size_t(1));
    if (!items.empty()) {
        CHECK_EQ(items[0].label, std::string("AF"));
        CHECK_EQ(items[0].tier, std::string("propose"));
        CHECK(items[0].rel == fs::path(L"AN 2\\Semestrul 1\\AF"));
        CHECK(items[0].version.find("sem") != std::string::npos);
    }
    CHECK(s.handle(p.dl / "tema.txt") == Outcome::Skipped);  // judged once
    CHECK(p.journal->records().empty());
}

TEST(pipeline_semantic_auto_move_when_enabled) {
    Pipeline p("semantic_auto_move = on");
    p.file(p.dl / "tema.txt", "Tema: grafuri ponderate, arbore partial de cost minim, muchii si drumuri minime.");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "tema.txt") == Outcome::Moved);
    CHECK(fs::exists(p.root / "AN 2/Semestrul 1/AF/tema.txt"));
    CHECK(p.journal->records()[0].kind == "semantic");
}

TEST(pipeline_folder_only_subject_is_reachable) {
    Pipeline p;
    p.file(p.dl / "proiect.txt", "Proiect: senzori pentru roboti mobili, navigatie si cinematica.");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "proiect.txt") == Outcome::Queued);
    const auto items = p.review->open_items();
    CHECK(!items.empty() && items[0].label == "Robotica");
}

TEST(pipeline_unrelated_files_still_go_to_desktop_and_electives_stay) {
    Pipeline p;
    p.file(p.dl / "lista.txt", "lapte, oua, paine, mere");
    p.file(p.dl / "pc.txt", "programare competitiva: grafuri si drumuri minime");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "lista.txt") == Outcome::Filed);
    CHECK(fs::exists(p.desk / "Documents" / "lista.txt"));
    CHECK(s.handle(p.dl / "pc.txt") == Outcome::Kept);  // the decoy won: no semantic proposal either
    CHECK(fs::exists(p.dl / "pc.txt"));
    CHECK(p.review->open_items().empty());
    CHECK(p.journal->records()[0].kind == "desktop");
}

TEST(pipeline_ambiguous_without_ai_is_queued_with_alternatives) {
    Pipeline p("semantic_min_margin = 0.9\nsemantic_min_similarity = 0.05");
    p.file(p.dl / "mix.txt", "grafuri drumuri minime arbori binari de cautare heapuri");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "mix.txt") == Outcome::Queued);
    const auto items = p.review->open_items();
    CHECK(!items.empty() && items[0].tier == "ambiguous" && items[0].label.empty());
    CHECK(!items.empty() && items[0].alternatives.find("AF") != std::string::npos);
}

TEST(pipeline_ai_picks_among_candidates_and_is_cached) {
    Pipeline p("semantic_min_margin = 0.9\nsemantic_min_similarity = 0.05");
    p.mock.respond = [](const AiRequest& r) {
        for (const AiCandidate& c : r.candidates)
            if (c.label == "SD") return R"({"subject":")" + c.id + R"(","confidence":0.8,"reason":"heaps and BSTs"})";
        return std::string(R"({"subject":"none"})");
    };
    p.file(p.dl / "mix.txt", "grafuri drumuri minime arbori binari de cautare heapuri");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services(true));
    CHECK(s.handle(p.dl / "mix.txt") == Outcome::Queued);  // AI suggestions are reviewed, never moved
    CHECK(fs::exists(p.dl / "mix.txt"));
    auto items = p.review->open_items();
    CHECK(!items.empty() && items[0].label == "SD" && items[0].source == "ai");
    CHECK(!items.empty() && items[0].reason.find("heaps") != std::string::npos);
    CHECK(!items.empty() && items[0].version.find("ai-mock") != std::string::npos);
    CHECK_EQ(p.mock.calls, 1);
    // Same content again (new name, new seen key): answered from the cache.
    p.file(p.dl / "mix copy.txt", "grafuri drumuri minime arbori binari de cautare heapuri");
    CHECK(s.handle(p.dl / "mix copy.txt") == Outcome::Queued);
    CHECK_EQ(p.mock.calls, 1);
}

TEST(pipeline_ai_invalid_or_unavailable_falls_back_to_semantic) {
    Pipeline p("semantic_min_margin = 0.9\nsemantic_min_similarity = 0.05");
    p.mock.respond = [](const AiRequest&) { return std::string(R"({"subject":"..\\..\\Windows"})"); };
    p.file(p.dl / "a.txt", "grafuri drumuri minime arbori binari de cautare heapuri");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services(true));
    CHECK(s.handle(p.dl / "a.txt") == Outcome::Queued);
    auto items = p.review->open_items();
    CHECK(!items.empty() && items[0].source == "semantic" && items[0].label.empty());
    p.mock.fail = true;
    p.file(p.dl / "b.txt", "grafuri muchii arbori heapuri cozi drumuri");
    CHECK(s.handle(p.dl / "b.txt") == Outcome::Queued);
    CHECK_EQ(p.review->open_items().size(), size_t(2));
    CHECK(!fs::exists(p.root / "Windows"));
}

TEST(pipeline_no_text_with_academic_hints_needs_review) {
    Pipeline p;
    p.cfg = parse_config("root = " + path_utf8(p.root) +
                         "\nsemantic = on\n[AF]\ndest = AN 2\\Semestrul 1\\AF\n!10 algoritmi fundamentali\nname !4 af\n"
                         "[category Images]\ndest = Images\next = .png\n");
    p.cfg.desktop = p.desk;
    p.rebuild();
    p.file(p.dl / "AF scan.png", std::string("\x89PNG\r\n\x1A\n", 8) + "pixels");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "AF scan.png") == Outcome::Queued);
    const auto items = p.review->open_items();
    CHECK(!items.empty() && items[0].tier == "no-text" && items[0].label == "AF");
}

TEST(pipeline_correction_for_identical_content_wins) {
    Pipeline p;
    const std::string body = "Algoritmi fundamentali: Dijkstra pe grafuri.";  // keywords say AF
    p.file(p.t.path / "probe.txt", body);
    Correction c;
    c.name = "lab.txt";
    c.hash = quick_hash(p.t.path / "probe.txt");
    c.predicted = "AF";
    c.label = "SD";
    c.rel = L"AN 1\\Semestrul 2\\SD";
    CHECK(p.corrections->add(c));
    p.file(p.dl / "lab.txt", body);
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "lab.txt") == Outcome::Moved);
    CHECK(fs::exists(p.root / "AN 1/Semestrul 2/SD/lab.txt"));
    CHECK(p.journal->records()[0].kind == "correction");
}

TEST(pipeline_correction_to_vanished_folder_is_ignored) {
    Pipeline p;
    p.file(p.t.path / "probe.txt", "Algoritmi fundamentali: Dijkstra.");
    Correction c;
    c.name = "x.txt";
    c.hash = quick_hash(p.t.path / "probe.txt");
    c.label = "Gone";
    c.rel = L"AN 9\\Nowhere";
    p.corrections->add(c);
    p.file(p.dl / "x.txt", "Algoritmi fundamentali: Dijkstra.");
    Sorter s(p.cfg, *p.cache, false);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "x.txt") == Outcome::Moved);  // keyword verdict instead
    CHECK(fs::exists(p.root / "AN 2/Semestrul 1/AF/x.txt"));
    CHECK(!fs::exists(p.root / "AN 9"));
}

TEST(pipeline_dry_run_writes_nothing) {
    Pipeline p;
    p.file(p.dl / "tema.txt", "Tema: grafuri ponderate, arbore partial de cost minim, muchii si drumuri minime.");
    p.file(p.dl / "lista.txt", "lapte oua paine");
    Sorter s(p.cfg, *p.cache, true);
    s.attach(p.services());
    CHECK(s.handle(p.dl / "tema.txt") == Outcome::Queued);
    CHECK(s.handle(p.dl / "lista.txt") == Outcome::Filed);
    CHECK(p.review->items().empty());
    CHECK(p.journal->records().empty());
    CHECK(fs::exists(p.dl / "tema.txt") && fs::exists(p.dl / "lista.txt"));
}
