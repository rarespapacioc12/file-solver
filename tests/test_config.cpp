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
    CHECK_EQ(cfg.subjects.size(), size_t(6));
    CHECK(!cfg.root.empty());
}
