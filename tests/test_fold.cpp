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

TEST(fold_rejects_bad_continuation_bytes) {
    CHECK_EQ(fold("a\xC3" "bc"), std::string("a bc"));
    const std::string r = fold("Distribu\xFEia binomial\xE3 Poisson");
    CHECK(r.find("poisson") != std::string::npos);
}

TEST(fold_drops_combining_marks_and_soft_hyphen) {
    CHECK_EQ(fold("t\xCC\xA6" "ara"), std::string("tara"));      // t + U+0326
    CHECK_EQ(fold("co\xC2\xAD" "operare"), std::string("cooperare"));
}

TEST(fold_expands_ligatures) {
    CHECK_EQ(fold("\xEF\xAC\x81" "le \xEF\xAC\x82ow"), std::string("file flow"));
    std::string out;
    fold_append("\xEF\xAC\x81", out, 1);
    CHECK_EQ(out, std::string("f"));
}
