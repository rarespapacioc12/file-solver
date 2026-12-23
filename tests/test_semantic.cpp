#include "check.hpp"
#include "fold.hpp"
#include "semantic.hpp"
#include <algorithm>

using namespace fsolve;
namespace fs = std::filesystem;

TEST(semantic_term_vector_stems_drops_stop_words_and_normalizes) {
    const TermVec v = term_vector(fold("Algoritmul lui Dijkstra si algoritmii pe grafuri: 2026 the of"));
    auto has = [&](std::string_view t) {
        return std::any_of(v.begin(), v.end(), [&](const auto& p) { return p.first == t; });
    };
    CHECK(has("algorit"));
    CHECK(has("dijkstr"));
    CHECK(has("grafuri"));
    CHECK(!has("si"));
    CHECK(!has("2026"));
    CHECK(!has("the"));
    double n = 0;
    for (const auto& [t, w] : v) n += double(w) * w;
    CHECK(n > 0.999 && n < 1.001);
    CHECK(std::is_sorted(v.begin(), v.end()));
    CHECK(term_vector("").empty());
}

TEST(semantic_cosine_and_round_trip) {
    const TermVec a = term_vector("graf graf drum minim"), b = term_vector("graf drum");
    const TermVec c = term_vector("haskell monada functor");
    CHECK(cosine(a, a) > 0.999);
    CHECK(cosine(a, b) > 0.5);
    CHECK(cosine(a, c) == 0.0);
    const TermVec r = decode_terms(encode_terms(a));
    CHECK_EQ(r.size(), a.size());
    CHECK(cosine(a, r) > 0.999);
}

namespace {
// test_workspace with two subjects documented on disk, one configured without a folder, one decoy.
struct SemWs {
    tst::TempDir t{"sem"};
    fs::path root = t.path / "Facultate";
    Config cfg;
    void file(const fs::path& rel, std::string_view body) {
        fs::create_directories((root / rel).parent_path());
        tst::write_file(root / rel, body);
    }
    SemWs() {
        file("AN 2/Semestrul 1/AF/curs1.txt", "Grafuri orientate, parcurgere BFS si DFS, drumuri minime cu Dijkstra.");
        file("AN 2/Semestrul 1/AF/curs2.txt", "Arbori partiali de cost minim: Kruskal si Prim. Grafuri ponderate, muchii.");
        file("AN 2/Semestrul 1/AF/lab3.txt", "Flux maxim in retele, Ford Fulkerson, grafuri bipartite si cuplaje.");
        file("AN 2/Semestrul 1/PF/curs1.txt", "Haskell: functii de ordin inalt, map, foldr, liste si recursivitate.");
        file("AN 2/Semestrul 1/PF/curs2.txt", "Clase de tipuri in Haskell, functori, monade, Maybe si IO.");
        file("AN 3/Optionale/Robotica/r1.txt", "Roboti mobili, senzori, cinematica bratelor robotice, ROS.");
        cfg = parse_config("root = " + path_utf8(root) +
                           "\nsemantic = on\n[AF]\ndest = AN 2\\Semestrul 1\\AF\n!4 dijkstra\n"
                           "[PF]\ndest = AN 2\\Semestrul 1\\PF\n6 haskell\n"
                           "[SABD]\ndest = AN 2\\Semestrul 1\\SABD\n6 plsql\n4 cursoare\n4 proceduri stocate\n"
                           "[PC]\ndest = keep\n50 programare competitiva\n3 codeforces\n");
    }
    SemanticIndex build(DocCache& cache) const {
        SemanticIndex idx;
        idx.build(cfg, scan_academic(cfg), cache, ExtractOptions{});
        return idx;
    }
};
}  // namespace

TEST(semantic_builds_profiles_from_disk_config_and_decoys) {
    SemWs w;
    DocCache cache;
    const SemanticIndex idx = w.build(cache);
    CHECK(idx.find_label("AF") >= 0);
    CHECK(idx.find_label("SABD") >= 0);   // configured, no folder: keyword profile only
    CHECK(idx.find_label("Robotica") >= 0);  // discovered from disk only
    CHECK(idx.find_label("PC") >= 0);
    const auto& af = idx.profiles()[idx.find_label("AF")];
    CHECK_EQ(af.docs.size(), size_t(4));  // 3 files + keywords
    CHECK_EQ(af.year, 2);
    CHECK(idx.profiles()[idx.find_label("PC")].decoy);
    CHECK(idx.profiles()[idx.find_label("Robotica")].optional);
    CHECK(idx.find_rel(L"an 2\\semestrul 1\\af") == idx.find_label("AF"));
}

TEST(semantic_ranks_unseen_document_and_judges_tiers) {
    SemWs w;
    DocCache cache;
    const SemanticIndex idx = w.build(cache);
    const Decision none = Classifier(w.cfg).classify("", "", "");
    // Graph material with no AF keyword: proposed for AF.
    const TermVec g = term_vector(fold("Tema: grafuri ponderate, arbore partial de cost minim, muchii si drumuri minime"));
    const auto top = idx.rank(g, 3);
    CHECK(!top.empty() && idx.profiles()[top[0].profile].label == "AF");
    SemanticVerdict v = judge(idx, w.cfg, g, "tema", none);
    CHECK(v.tier == SemanticVerdict::Tier::Propose);
    CHECK(idx.profiles()[v.profile].label == "AF");
    CHECK(v.confidence > 0 && v.confidence <= 1);
    CHECK(!v.reason.empty());
    // A folder-only subject is reachable too.
    v = judge(idx, w.cfg, term_vector(fold("senzori pentru roboti mobili si cinematica")), "x", none);
    CHECK(v.tier == SemanticVerdict::Tier::Propose && idx.profiles()[v.profile].label == "Robotica");
    // Unrelated text: nothing.
    v = judge(idx, w.cfg, term_vector(fold("reteta de clatite cu lapte si oua")), "reteta", none);
    CHECK(v.tier == SemanticVerdict::Tier::None);
    // No text: nothing.
    v = judge(idx, w.cfg, TermVec{}, "scan", none);
    CHECK(v.tier == SemanticVerdict::Tier::None);
    // Closest to a decoy (elective): nothing.
    v = judge(idx, w.cfg, term_vector(fold("probleme codeforces de programare competitiva")), "x", none);
    CHECK(v.tier == SemanticVerdict::Tier::None);
    CHECK(v.reason.find("PC") != std::string::npos);
}

TEST(semantic_mixed_document_is_ambiguous) {
    SemWs w;
    DocCache cache;
    const SemanticIndex idx = w.build(cache);
    const Decision none = Classifier(w.cfg).classify("", "", "");
    Config strict = w.cfg;
    strict.semantic_min_margin = 0.5;  // nothing clears a margin that wide
    const TermVec mix = term_vector(fold("grafuri Dijkstra muchii haskell monade functori"));
    const SemanticVerdict v = judge(idx, strict, mix, "mix", none);
    CHECK(v.tier == SemanticVerdict::Tier::Ambiguous);
    CHECK(v.top.size() >= 2);
}

TEST(semantic_doc_cache_makes_rebuild_incremental) {
    SemWs w;
    const fs::path cf = w.t.path / "docs.tsv";
    {
        DocCache cache(cf);
        w.build(cache);
        CHECK_EQ(cache.hits, size_t(0));
        CHECK_EQ(cache.misses, size_t(6));
        CHECK(cache.save());
    }
    w.file("AN 2/Semestrul 1/AF/lab4.txt", "Componente tare conexe, Tarjan si Kosaraju pe grafuri orientate.");
    DocCache cache(cf);
    const SemanticIndex idx = w.build(cache);
    CHECK_EQ(cache.hits, size_t(6));
    CHECK_EQ(cache.misses, size_t(1));  // only the new file was read
    CHECK_EQ(idx.profiles()[idx.find_label("AF")].docs.size(), size_t(5));
}

TEST(semantic_leave_one_out_and_examples_shift_profiles) {
    SemWs w;
    DocCache cache;
    SemanticIndex idx = w.build(cache);
    const int af = idx.find_label("AF");
    const TermVec d0 = idx.profiles()[af].docs[1];
    const double with = idx.rank(d0, 10)[0].score;
    double without = 0;
    for (const Candidate& c : idx.rank(d0, 10, {af, 1}))
        if (c.profile == af) without = c.score;
    CHECK(without < with);
    // A correction example pulls new vocabulary into a profile.
    const int sabd = idx.find_label("SABD");
    const TermVec q = term_vector(fold("declansatori si exceptii in blocuri anonime"));
    double before = 0, after = 0;
    for (const Candidate& c : idx.rank(q, 10)) if (c.profile == sabd) before = c.score;
    const uint64_t v1 = idx.version();
    idx.add_example(sabd, term_vector(fold("declansatori exceptii blocuri anonime")), 2);
    idx.finalize();
    for (const Candidate& c : idx.rank(q, 10)) if (c.profile == sabd) after = c.score;
    CHECK(after > before);
    CHECK(idx.version() != v1);
}

TEST(name_template_keeps_the_shape_of_a_series_and_drops_generic_names) {
    CHECK(!name_template("tema seminar_5 (2026)").empty());
    CHECK_EQ(name_template("tema seminar_5 (2026)"), name_template("tema seminar_6"));
    CHECK_EQ(name_template("curs11_poo_2025-2026"), name_template("curs10_poo_2025-2026"));
    CHECK_EQ(name_template("lab 3 pb 2"), name_template("lab 7 pb 9"));
    CHECK(name_template("curs 1") != name_template("lab 1"));
    // Names from phones, cameras and editors say nothing about a subject.
    CHECK(name_template("main").empty());
    CHECK(name_template("scan 12").empty());
    CHECK(name_template("img_2034").empty());
    CHECK(name_template("whatsapp image 2026-03-29 at 13.28.29").empty());
    CHECK(name_template("document (3)").empty());
    CHECK(name_template("12345").empty());
    CHECK(name_template("").empty());
}

namespace {
SemanticIndex named_index() {
    SemanticIndex idx;
    SubjectProfile a, b;
    a.label = "POO";
    b.label = "SD";
    const int pa = idx.add_profile(a), pb = idx.add_profile(b);
    idx.add_example(pa, term_vector("clase obiecte mostenire"), 0, "curs poo 1");
    idx.add_example(pa, term_vector("polimorfism virtuale abstracte"), 0, "curs poo 2");
    idx.add_example(pa, term_vector("sabloane template stl"), 0, "lab 1");
    idx.add_example(pb, term_vector("arbori heapuri liste"), 0, "lab 2");
    idx.add_example(pb, term_vector("tabele dispersie stive"), 0, "tema structuri 1");
    idx.finalize();
    return idx;
}
}  // namespace

TEST(name_hint_is_strong_only_for_a_series_that_one_subject_owns) {
    const SemanticIndex idx = named_index();
    const int poo = idx.find_label("POO");
    NameHint h = idx.name_hint("curs poo 7");
    CHECK(h.strong());
    CHECK_EQ(h.profile, poo);
    CHECK_EQ(h.count, 2);
    // "lab" exists in both subjects: a number alone does not say where it goes.
    h = idx.name_hint("lab 5");
    CHECK(!h.strong());
    CHECK_EQ(h.others, 1);
    CHECK(!idx.name_hint("scan 4").strong());
    CHECK(!idx.name_hint("something else entirely").strong());
    // The left-out document does not vouch for itself.
    h = idx.name_hint("curs poo 1", {poo, 0});
    CHECK_EQ(h.count, 1);
    CHECK(!h.strong());
}

TEST(judge_with_no_text_proposes_only_for_a_series_of_three_or_more) {
    Config cfg = parse_config("root = x\n[AF]\ndest = a\n6 graf\n");
    SemanticIndex idx;
    SubjectProfile a;
    a.label = "AF";
    const int pa = idx.add_profile(a);
    for (int i = 1; i <= 3; ++i)
        idx.add_example(pa, term_vector("grafuri parcurgere arbori numarul " + std::to_string(i)), 0,
                        "seminar graf " + std::to_string(i));
    idx.finalize();
    Decision none;
    SemanticVerdict v = judge(idx, cfg, TermVec{}, "seminar graf 9", none);
    CHECK(v.tier == SemanticVerdict::Tier::Propose);
    CHECK_EQ(v.profile, pa);
    CHECK(!v.confident);  // a name alone never moves a file
    v = judge(idx, cfg, TermVec{}, "poza 9", none);
    CHECK(v.tier == SemanticVerdict::Tier::None);
}
