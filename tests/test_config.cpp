#include "check.hpp"
#include "config.hpp"
#include <stdexcept>

using fsolve::parse_config;

TEST(config_parses_globals_sections_and_keywords) {
    auto cfg = parse_config(
        "root = C:\\uni\n"
        "min_score = 9\n"
        "min_margin = 2\n"
        "[PF]\n"
        "dest = AN 2\\PF\n"
        "ext = .hs LHS\n"
        "6 Haskell\n"
        "4 functor*\n"
        "name 8 pf\n");
    CHECK(cfg.root == std::filesystem::path(L"C:\\uni"));
    CHECK_EQ(cfg.min_score, 9);
    CHECK(cfg.min_margin == 2.0);
    CHECK_EQ(cfg.subjects.size(), size_t(1));
    const auto& pf = cfg.subjects[0];
    CHECK_EQ(pf.code, std::string("PF"));
    CHECK(pf.dest == std::filesystem::path(L"AN 2\\PF"));
    CHECK(pf.exts == (std::vector<std::string>{".hs", ".lhs"}));
    CHECK_EQ(pf.keywords.size(), size_t(3));
    CHECK_EQ(pf.keywords[0].pattern, std::string("haskell"));
    CHECK_EQ(pf.keywords[0].weight, 6);
    CHECK(!pf.keywords[0].prefix);
    CHECK(pf.keywords[1].prefix);
    CHECK_EQ(pf.keywords[1].pattern, std::string("functor"));
    CHECK(pf.keywords[2].name_only);
    CHECK_EQ(pf.keywords[2].pattern, std::string("pf"));
}

TEST(config_folds_diacritics_and_skips_comments) {
    auto cfg = parse_config("\xEF\xBB\xBF# comment\nroot = x\n\n[PS]\ndest = a\n5 Probabilități\n");
    CHECK_EQ(cfg.subjects[0].keywords[0].pattern, std::string("probabilitati"));
}

TEST(config_reports_line_of_error) {
    bool threw = false;
    try {
        parse_config("root = x\n[A]\ndest = a\nbogus line\n");
    } catch (const std::runtime_error& e) {
        threw = true;
        CHECK(std::string(e.what()).find("line 4") != std::string::npos);
    }
    CHECK(threw);
}

TEST(config_requires_root_and_dest) {
    bool no_root = false, no_dest = false;
    try { parse_config("[A]\ndest = a\n"); } catch (const std::runtime_error&) { no_root = true; }
    try { parse_config("root = x\n[A]\n5 foo\n"); } catch (const std::runtime_error&) { no_dest = true; }
    CHECK(no_root);
    CHECK(no_dest);
}

TEST(config_rejects_keyword_outside_section) {
    bool threw = false;
    try { parse_config("root = x\n5 foo\n"); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
}

TEST(shipped_config_loads) {
    auto cfg = fsolve::load_config(FSOLVE_SOURCE_DIR "/config/subjects.cfg");
    CHECK_EQ(cfg.subjects.size(), size_t(32));
    int real = 0;
    for (const auto& s : cfg.subjects) real += !s.keep;
    CHECK_EQ(real, 27);
    CHECK(!cfg.root.empty());
}

static bool throws_line(const char* text, const char* needle) {
    try { parse_config(text); } catch (const std::runtime_error& e) {
        return std::string(e.what()).find(needle) != std::string::npos;
    }
    return false;
}

TEST(config_splits_on_tabs) {
    auto cfg = parse_config("root = x\n[PF]\ndest = a\next = .r\t.rmd\n6\tHaskell\nname\t6\tpf\n");
    CHECK(cfg.subjects[0].exts == (std::vector<std::string>{".r", ".rmd"}));
    CHECK_EQ(cfg.subjects[0].keywords.size(), size_t(2));
    CHECK_EQ(cfg.subjects[0].keywords[0].pattern, std::string("haskell"));
    CHECK(cfg.subjects[0].keywords[1].name_only);
}

TEST(config_rejects_empty_and_duplicate_sections) {
    CHECK(throws_line("root = x\n[ ]\ndest = a\n", "line 2:"));
    CHECK(throws_line("root = x\n[A]\ndest = a\n[A]\ndest = b\n", "line 4:"));
}

TEST(config_rejects_trailing_junk_in_min_margin) {
    CHECK(throws_line("root = x\nmin_margin = 1.5abc\n", "line 2:"));
    auto cfg = parse_config("root = x\nmin_margin = 1.5\n");
    CHECK(cfg.min_margin == 1.5);
}

TEST(config_dest_keep_marks_decoy) {
    auto cfg = parse_config("root = x\n[PF]\ndest = AN 2\\PF\n6 haskell\n[ASC]\ndest = keep\n6 assembly\n");
    CHECK_EQ(cfg.subjects.size(), size_t(2));
    CHECK(!cfg.subjects[0].keep);
    CHECK(cfg.subjects[1].keep);
    CHECK(cfg.subjects[1].dest.empty());
    CHECK(throws_line("root = x\n[A]\ndest =\n", "line 3:"));
}

TEST(config_bang_marks_anchor_keywords) {
    const auto c = parse_config("root = x\n[GAL]\ndest = g\n!10 geometrie analitica\n3 vectori\n"
                                  "name !6 gal.15\nname 6 gal\n");
    const auto& k = c.subjects.at(0).keywords;
    CHECK_EQ(k.size(), size_t(4));
    if (k.size() == 4) {
        CHECK(k[0].anchor && !k[0].name_only && k[0].weight == 10 && k[0].pattern == "geometrie analitica");
        CHECK(!k[1].anchor);
        CHECK(k[2].anchor && k[2].name_only && k[2].weight == 6 && k[2].pattern == "gal.15");
        CHECK(!k[3].anchor && k[3].name_only);
    }
    bool threw = false;
    try { parse_config("root = x\n[A]\ndest = a\n!x pattern\n"); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { parse_config("root = x\n[A]\ndest = a\n!!3 pattern\n"); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
}
