#include "check.hpp"
#include "fold.hpp"

using fsolve::fold;
using fsolve::fold_append;

TEST(fold_lowercases_and_strips_romanian_diacritics) {
    CHECK_EQ(fold("Probabilități și Statistică"), std::string("probabilitati si statistica"));
}

TEST(fold_handles_cedilla_variants) {
    CHECK_EQ(fold("Şi Ţară"), std::string("si tara"));
}

TEST(fold_collapses_whitespace_and_separators) {
    CHECK_EQ(fold("  Dezvoltarea\r\n\tAplicațiilor-Web_utilizând "),
             std::string("dezvoltarea aplicatiilor web utilizand "));
}

TEST(fold_replaces_other_unicode_with_space) {
    CHECK_EQ(fold("fork() → exec ✓"), std::string("fork() exec "));
}

TEST(fold_append_respects_limit) {
    std::string out = "ab";
    fold_append(" CDEF", out, 5);
    CHECK_EQ(out, std::string("ab cd"));
}

TEST(fold_survives_invalid_utf8) {
    CHECK_EQ(fold(std::string("a\xFF" "b\xC3")), std::string("a b "));
}

TEST(path_utf8_round_trips) {
    const std::string s = "C:\\uni\\Probabilități";
    CHECK_EQ(fsolve::path_utf8(fsolve::utf8_path(s)), s);
}
