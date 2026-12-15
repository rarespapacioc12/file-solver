#include "check.hpp"
#include "matcher.hpp"
#include <map>

using fsolve::Matcher;

static std::map<int, int> count_matches(const Matcher& m, std::string_view text) {
    std::map<int, int> hits;
    m.scan(text, [&](int id) { ++hits[id]; });
    return hits;
}

TEST(matcher_respects_word_boundaries) {
    Matcher m;
    const int prim = m.add("prim", false);
    m.build();
    auto h = count_matches(m, "prim primul reprim prim");
    CHECK_EQ(h[prim], 2);
}

TEST(matcher_prefix_pattern_ignores_right_boundary) {
    Matcher m;
    const int graf = m.add("graf", true);
    m.build();
    auto h = count_matches(m, "grafuri graf paragraf");
    CHECK_EQ(h[graf], 2);
}

TEST(matcher_symbol_edges_skip_boundary_check) {
    Matcher m;
    const int net = m.add(".net", false);
    const int cs = m.add("c#", false);
    m.build();
    auto h = count_matches(m, "asp.net core si c# 12");
    CHECK_EQ(h[net], 1);
    CHECK_EQ(h[cs], 1);
}

TEST(matcher_finds_overlapping_patterns) {
    Matcher m;
    const int a = m.add("flux maxim", false);
    const int b = m.add("maxim", false);
    const int c = m.add("flux", false);
    m.build();
    auto h = count_matches(m, "problema de flux maxim");
    CHECK_EQ(h[a], 1);
    CHECK_EQ(h[b], 1);
    CHECK_EQ(h[c], 1);
}

TEST(matcher_duplicate_patterns_both_fire) {
    Matcher m;
    const int a = m.add("sql", false);
    const int b = m.add("sql", false);
    m.build();
    auto h = count_matches(m, "pl sql");
    CHECK_EQ(h[a], 1);
    CHECK_EQ(h[b], 1);
}

TEST(matcher_ignores_chars_outside_patterns) {
    Matcher m;
    const int fork = m.add("fork", false);
    m.build();
    auto h = count_matches(m, "~~fork()~~ {fork}");
    CHECK_EQ(h[fork], 2);
}

TEST(matcher_with_no_patterns_matches_nothing) {
    Matcher m;
    m.build();
    CHECK(count_matches(m, "anything at all").empty());
}
