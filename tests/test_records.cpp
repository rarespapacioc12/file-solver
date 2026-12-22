#include "check.hpp"
#include "fold.hpp"
#include "journal.hpp"
#include "review.hpp"
#include "tsv.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

TEST(tsv_round_trips_any_text) {
    const std::vector<std::string> f = {"a\tb", "line1\nline2", "back\\slash", "", "C:\\x\\y.pdf"};
    CHECK(tsv_split(tsv_join(f)) == f);
    tst::TempDir t("tsv");
    CHECK(tsv_append(t.path / "x.tsv", f));
    CHECK(tsv_append(t.path / "x.tsv", {"second"}));
    const auto rows = tsv_read(t.path / "x.tsv");
    CHECK_EQ(rows.size(), size_t(2));
    CHECK(rows[0] == f);
    CHECK(tsv_rewrite(t.path / "x.tsv", {{"only"}}));
    CHECK_EQ(tsv_read(t.path / "x.tsv").size(), size_t(1));
    CHECK(new_record_id("a") != new_record_id("a"));
}

TEST(journal_records_verified_moves_and_undoes_them) {
    tst::TempDir t("journal");
    fs::create_directories(t.path / "dl");
    tst::write_file(t.path / "dl" / "curs.pdf", "content");
    Journal j(t.path / "moves.tsv");
    std::error_code ec;
    std::string id;
    const fs::path dst = j.move(t.path / "dl" / "curs.pdf", t.path / "uni" / "AF", "subject", "AF", ec, &id);
    CHECK(!ec);
    CHECK(fs::exists(dst));
    auto recs = j.records();
    CHECK_EQ(recs.size(), size_t(1));
    CHECK(recs[0].state == MoveRecord::State::Done);
    CHECK(recs[0].id == id);
    CHECK(recs[0].final_path == dst);
    CHECK_EQ(recs[0].size, uint64_t(7));
    std::string msg;
    CHECK(j.undo("last", msg));
    CHECK(fs::exists(t.path / "dl" / "curs.pdf"));
    CHECK(!fs::exists(dst));
    recs = j.records();
    CHECK(recs[0].state == MoveRecord::State::Undone);
    CHECK(recs[1].kind == "undo" && recs[1].state == MoveRecord::State::Done);
    CHECK(!j.undo(id, msg));          // already undone
    CHECK(!j.undo("last", msg));      // undo records are not undone by "last"
}

TEST(journal_undo_refuses_changed_or_missing_files_and_never_overwrites) {
    tst::TempDir t("journal");
    fs::create_directories(t.path / "dl");
    Journal j(t.path / "moves.tsv");
    std::error_code ec;
    std::string a, b;
    tst::write_file(t.path / "dl" / "a.txt", "aaa");
    const fs::path da = j.move(t.path / "dl" / "a.txt", t.path / "d", "desktop", "Text", ec, &a);
    tst::write_file(t.path / "dl" / "b.txt", "bbb");
    const fs::path db = j.move(t.path / "dl" / "b.txt", t.path / "d", "desktop", "Text", ec, &b);
    std::string msg;
    tst::write_file(da, "changed!");  // edited after the move
    CHECK(!j.undo(a, msg));
    CHECK(msg.find("changed") != std::string::npos);
    fs::remove(da);
    CHECK(!j.undo(a, msg));
    tst::write_file(t.path / "dl" / "b.txt", "new file with the old name");
    CHECK(j.undo(b, msg));
    CHECK_EQ(tst::read_file(t.path / "dl" / "b.txt"), std::string("new file with the old name"));
    CHECK_EQ(tst::read_file(t.path / "dl" / "b (1).txt"), std::string("bbb"));
    CHECK(!j.undo("nope", msg));
    (void)db;
}

TEST(journal_failed_move_is_recorded) {
    tst::TempDir t("journal");
    Journal j(t.path / "moves.tsv");
    std::error_code ec;
    CHECK(j.move(t.path / "missing.pdf", t.path / "d", "subject", "AF", ec).empty());
    CHECK(static_cast<bool>(ec));
    CHECK(j.records()[0].state == MoveRecord::State::Failed);
}

TEST(journal_recovers_interrupted_intents) {
    tst::TempDir t("journal");
    fs::create_directories(t.path / "dl");
    fs::create_directories(t.path / "d");
    tst::write_file(t.path / "dl" / "still.txt", "s");    // never moved
    tst::write_file(t.path / "d" / "moved.txt", "mmm");    // moved, "done" never written
    uint64_t size = 0;
    const uint64_t h = quick_hash(t.path / "d" / "moved.txt", &size);
    char hx[24];
    std::snprintf(hx, sizeof hx, "%016llx", static_cast<unsigned long long>(h));
    const fs::path jf = t.path / "moves.tsv";
    tsv_append(jf, {"intent", "i1", "t", path_utf8(t.path / "dl" / "still.txt"), path_utf8(t.path / "d"), "subject", "A", "1", "0"});
    tsv_append(jf, {"intent", "i2", "t", path_utf8(t.path / "dl" / "moved.txt"), path_utf8(t.path / "d"), "subject", "A",
                    std::to_string(size), hx});
    tsv_append(jf, {"intent", "i3", "t", path_utf8(t.path / "dl" / "lost.txt"), path_utf8(t.path / "d"), "subject", "A", "9", "1"});
    Journal j(jf);
    CHECK_EQ(j.recover(), 3);
    const auto r = j.records();
    CHECK(r[0].state == MoveRecord::State::Failed);
    CHECK(r[1].state == MoveRecord::State::Done && r[1].final_path == t.path / "d" / "moved.txt");
    CHECK(r[2].state == MoveRecord::State::Failed);
    CHECK_EQ(j.recover(), 0);
    std::string msg;
    CHECK(j.undo("i2", msg));  // a recovered move is undoable
    CHECK(fs::exists(t.path / "dl" / "moved.txt"));
}

TEST(quick_hash_depends_on_content) {
    tst::TempDir t("qh");
    tst::write_file(t.path / "a", "hello");
    tst::write_file(t.path / "b", "hellp");
    uint64_t s = 0;
    CHECK(quick_hash(t.path / "a", &s) != quick_hash(t.path / "b"));
    CHECK_EQ(s, uint64_t(5));
    CHECK_EQ(quick_hash(t.path / "missing"), uint64_t(0));
}

TEST(review_queue_add_dedupe_and_resolve) {
    tst::TempDir t("review");
    ReviewQueue q(t.path / "review.tsv");
    ReviewItem it;
    it.path = t.path / "x.pdf";
    it.size = 10;
    it.mtime = 20;
    it.label = "AF";
    it.rel = L"AN 2\\Semestrul 1\\AF";
    it.confidence = 0.61;
    it.tier = "propose";
    it.source = "semantic";
    it.reason = "similar\tto AF";
    CHECK(q.add(it));
    ReviewItem dup = it;
    CHECK(!q.add(dup));  // same file, still open
    CHECK_EQ(q.open_items().size(), size_t(1));
    ReviewItem got;
    CHECK(q.find(it.id, got));
    CHECK(got.reason == "similar\tto AF");
    CHECK(got.rel == it.rel);
    CHECK(got.confidence > 0.60 && got.confidence < 0.62);
    CHECK(q.resolve(it.id, "rejected", "not uni"));
    CHECK(q.open_items().empty());
    CHECK(q.find(it.id, got) && got.status == "rejected");
    ReviewItem again = it;
    CHECK(q.add(again));  // resolved items do not block a new entry
}

TEST(corrections_add_find_forget) {
    tst::TempDir t("corr");
    Corrections c(t.path / "corrections.tsv");
    CHECK(c.empty());
    Correction a;
    a.name = "lab.pdf";
    a.hash = 0xabc;
    a.predicted = "SD";
    a.label = "AF";
    a.rel = L"AN 2\\Semestrul 1\\AF";
    a.reason = "graph lab";
    CHECK(c.add(a));
    Correction b = a;
    b.label = "PA";
    CHECK(c.add(b));
    Correction got;
    CHECK(c.find_hash(0xabc, got));
    CHECK(got.label == "PA");  // newest wins
    CHECK(c.forget(b.id));
    CHECK(c.find_hash(0xabc, got) && got.label == "AF");
    CHECK(!c.forget("missing"));
    CHECK(!c.find_hash(0, got));
    CHECK_EQ(c.list().size(), size_t(1));
}
