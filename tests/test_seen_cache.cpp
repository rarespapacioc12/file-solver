#include "check.hpp"
#include "log.hpp"
#include "seen_cache.hpp"

using namespace fsolve;

TEST(seen_cache_persists_across_reopen) {
    tst::TempDir t("seen");
    const uint64_t k = SeenCache::key_for(L"lista.txt", 17, 123456);
    {
        SeenCache c(t.path / "seen.txt", 42);
        CHECK(!c.contains(k));
        c.add(k);
        CHECK(c.contains(k));
    }
    SeenCache again(t.path / "seen.txt", 42);
    CHECK(again.contains(k));
}

TEST(seen_cache_resets_when_fingerprint_changes) {
    tst::TempDir t("seen");
    const uint64_t k = SeenCache::key_for(L"lista.txt", 17, 123456);
    { SeenCache c(t.path / "seen.txt", 1); c.add(k); }
    SeenCache other(t.path / "seen.txt", 2);
    CHECK(!other.contains(k));
}

TEST(seen_cache_key_depends_on_name_size_and_mtime) {
    const uint64_t a = SeenCache::key_for(L"a.pdf", 1, 1);
    CHECK(a != SeenCache::key_for(L"b.pdf", 1, 1));
    CHECK(a != SeenCache::key_for(L"a.pdf", 2, 1));
    CHECK(a != SeenCache::key_for(L"a.pdf", 1, 2));
}

TEST(log_appends_timestamped_lines) {
    tst::TempDir t("log");
    log_init(t.path / "x.log", false);
    log_line("moved Curs_5.pdf -> DAW");
    log_close();
    const std::string s = tst::read_file(t.path / "x.log");
    CHECK(s.find("] moved Curs_5.pdf -> DAW\n") != std::string::npos);
    CHECK(s.front() == '[');
}

TEST(log_rotates_during_operation) {
    tst::TempDir t("logrot");
    const auto f = t.path / "x.log";
    log_init(f, false);
    const std::string line(1000, 'x');
    for (int i = 0; i < 1200; ++i) log_line(line);
    log_close();
    std::error_code ec;
    CHECK(std::filesystem::exists(t.path / "x.log.old"));
    CHECK(std::filesystem::file_size(f, ec) < (1u << 20));
}
