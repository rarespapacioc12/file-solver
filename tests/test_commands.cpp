#include "check.hpp"
#include "commands.hpp"
#include "fold.hpp"
#include "journal.hpp"
#include <windows.h>

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
struct Cmd {
    tst::TempDir t{"cmd"};
    fs::path dl = t.path / "Downloads", root = t.path / "Facultate";
    AppContext ctx;
    fs::path outp = t.path / "out.txt";
    void file(const fs::path& p, std::string_view b) {
        fs::create_directories(p.parent_path());
        tst::write_file(p, b);
    }
    Cmd() {
        fs::create_directories(dl);
        file(root / "AN 2/Semestrul 1/AF/curs1.txt", "Grafuri orientate, drumuri minime, Dijkstra, muchii.");
        file(root / "AN 1/Semestrul 2/SD/curs1.txt", "Arbori binari de cautare, heapuri, stive si cozi.");
        file(root / "AN 3/Optionale/Robotica/r.txt", "roboti senzori");
        ctx.cfg = parse_config("root = " + path_utf8(root) + "\nsemantic = on\n[AF]\ndest = AN 2\\Semestrul 1\\AF\n!6 dijkstra\n"
                               "[SD]\ndest = AN 1\\Semestrul 2\\SD\n!6 heapuri\n[SABD]\ndest = AN 2\\Semestrul 1\\SABD\n6 plsql\n");
        ctx.cfg.downloads = dl;
        ctx.data = t.path / "data";
        fs::create_directories(ctx.data);
    }
    // Runs a command with its output captured.
    template <class F> std::string run(F f, int* code = nullptr) {
        FILE* o = _wfopen(outp.c_str(), L"wb");
        ctx.out = o;
        const int c = f();
        std::fclose(o);
        ctx.out = stdout;
        if (code) *code = c;
        return tst::read_file(outp);
    }
    std::string queue(const fs::path& p, const char* label, const char* rel, const char* tier = "propose") {
        ReviewQueue q(data_path(ctx, kReviewFile));
        ReviewItem it;
        WIN32_FILE_ATTRIBUTE_DATA fa;
        GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fa);
        it.path = p;
        it.size = (uint64_t(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
        it.mtime = (uint64_t(fa.ftLastWriteTime.dwHighDateTime) << 32) | fa.ftLastWriteTime.dwLowDateTime;
        it.label = label;
        it.rel = utf8_path(rel);
        it.tier = tier;
        it.source = "semantic";
        it.reason = "test";
        q.add(it);
        return it.id;
    }
};
}  // namespace

TEST(cmd_scan_lists_tree_missing_folders_and_profiles) {
    Cmd c;
    int code = -1;
    const std::string out = c.run([&] { return cmd_scan(c.ctx); }, &code);
    CHECK_EQ(code, 0);
    CHECK(out.find("AN 2\\Semestrul 1\\AF") != std::string::npos);
    CHECK(out.find("Robotica") != std::string::npos);
    CHECK(out.find("opt") != std::string::npos);
    CHECK(out.find("SABD") != std::string::npos);  // configured, folder missing
    CHECK(out.find("profiles:") != std::string::npos);
    CHECK(fs::exists(data_path(c.ctx, kDocCacheFile)));
}

TEST(cmd_accept_moves_through_journal_and_closes_item) {
    Cmd c;
    c.file(c.dl / "tema.txt", "grafuri");
    const std::string id = c.queue(c.dl / "tema.txt", "AF", "AN 2\\Semestrul 1\\AF");
    CHECK(c.run([&] { return cmd_review(c.ctx); }).find(id) != std::string::npos);
    int code = -1;
    c.run([&] { return cmd_accept(c.ctx, id, "", ""); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.root / "AN 2/Semestrul 1/AF/tema.txt"));
    CHECK(ReviewQueue(data_path(c.ctx, kReviewFile)).open_items().empty());
    CHECK(Corrections(data_path(c.ctx, kCorrectionsFile)).empty());  // accepted as suggested: no correction
    const auto recs = Journal(data_path(c.ctx, kJournalFile)).records();
    CHECK(recs.size() == 1 && recs[0].kind == "review");
    c.run([&] { return cmd_accept(c.ctx, id, "", ""); }, &code);
    CHECK_EQ(code, 1);  // already accepted
    c.run([&] { return cmd_undo(c.ctx, "last"); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.dl / "tema.txt"));
}

TEST(cmd_accept_with_other_subject_records_a_correction) {
    Cmd c;
    c.file(c.dl / "lab.txt", "arbori binari heapuri");
    const std::string id = c.queue(c.dl / "lab.txt", "AF", "AN 2\\Semestrul 1\\AF");
    int code = -1;
    c.run([&] { return cmd_accept(c.ctx, id, "sd", "heaps are SD"); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.root / "AN 1/Semestrul 2/SD/lab.txt"));
    const auto list = Corrections(data_path(c.ctx, kCorrectionsFile)).list();
    CHECK_EQ(list.size(), size_t(1));
    if (!list.empty()) {
        CHECK_EQ(list[0].predicted, std::string("AF"));
        CHECK_EQ(list[0].label, std::string("SD"));
        CHECK_EQ(list[0].reason, std::string("heaps are SD"));
        CHECK(list[0].terms.find("heapuri") != std::string::npos);
        CHECK(list[0].hash != 0);
    }
}

TEST(cmd_accept_refuses_changed_files_invalid_targets_and_missing_choice) {
    Cmd c;
    c.file(c.dl / "a.txt", "x");
    const std::string id = c.queue(c.dl / "a.txt", "AF", "AN 2\\Semestrul 1\\AF");
    int code = -1;
    std::string out = c.run([&] { return cmd_accept(c.ctx, id, "Invented", ""); }, &code);
    CHECK_EQ(code, 1);
    CHECK(fs::exists(c.dl / "a.txt"));
    out = c.run([&] { return cmd_accept(c.ctx, id, "..\\..\\x", ""); }, &code);
    CHECK_EQ(code, 1);
    c.file(c.dl / "b.txt", "y");
    const std::string amb = c.queue(c.dl / "b.txt", "", "", "ambiguous");
    out = c.run([&] { return cmd_accept(c.ctx, amb, "", ""); }, &code);
    CHECK_EQ(code, 1);
    CHECK(out.find("--to") != std::string::npos);
    c.run([&] { return cmd_accept(c.ctx, amb, "Robotica", ""); }, &code);  // folder-only subject by name
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.root / "AN 3/Optionale/Robotica/b.txt"));
    tst::write_file(c.dl / "a.txt", "changed content");
    c.run([&] { return cmd_accept(c.ctx, id, "", ""); }, &code);
    CHECK_EQ(code, 1);
    CHECK(fs::exists(c.dl / "a.txt"));
    ReviewItem it;
    CHECK(ReviewQueue(data_path(c.ctx, kReviewFile)).find(id, it) && it.status == "gone");
}

TEST(cmd_reject_keeps_file) {
    Cmd c;
    c.file(c.dl / "a.txt", "x");
    const std::string id = c.queue(c.dl / "a.txt", "AF", "AN 2\\Semestrul 1\\AF");
    int code = -1;
    c.run([&] { return cmd_reject(c.ctx, id, "not uni"); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.dl / "a.txt"));
    CHECK(ReviewQueue(data_path(c.ctx, kReviewFile)).open_items().empty());
    c.run([&] { return cmd_reject(c.ctx, "nope", ""); }, &code);
    CHECK_EQ(code, 1);
}

TEST(cmd_correct_remembers_moves_and_can_be_forgotten) {
    Cmd c;
    c.file(c.root / "AN 2/Semestrul 1/AF/heap.txt", "arbori binari si heapuri");  // wrongly sorted
    int code = -1;
    std::string out = c.run([&] { return cmd_correct(c.ctx, c.root / "AN 2/Semestrul 1/AF/heap.txt", "SD", "heaps"); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.root / "AN 1/Semestrul 2/SD/heap.txt"));
    CHECK(!fs::exists(c.root / "AN 2/Semestrul 1/AF/heap.txt"));
    auto list = Corrections(data_path(c.ctx, kCorrectionsFile)).list();
    CHECK(list.size() == 1 && list[0].label == "SD" && list[0].predicted == "-");  // keywords alone could not place it
    CHECK(c.run([&] { return cmd_corrections(c.ctx); }).find(list[0].id) != std::string::npos);
    c.run([&] { return cmd_journal(c.ctx); }, &code);
    CHECK_EQ(code, 0);
    c.run([&] { return cmd_forget(c.ctx, list[0].id); }, &code);
    CHECK_EQ(code, 0);
    CHECK(Corrections(data_path(c.ctx, kCorrectionsFile)).empty());
    // Outside the configured folders: remembered, never moved.
    c.file(c.t.path / "elsewhere" / "x.txt", "heapuri");
    out = c.run([&] { return cmd_correct(c.ctx, c.t.path / "elsewhere" / "x.txt", "SD", ""); }, &code);
    CHECK_EQ(code, 0);
    CHECK(fs::exists(c.t.path / "elsewhere" / "x.txt"));
    CHECK(out.find("not moved") != std::string::npos);
    c.run([&] { return cmd_correct(c.ctx, c.dl / "missing.txt", "SD", ""); }, &code);
    CHECK_EQ(code, 1);
}

TEST(cmd_build_semantic_uses_corrections_as_examples) {
    Cmd c;
    Correction k;
    k.name = "x";
    k.label = "SABD";
    k.rel = L"AN 2\\Semestrul 1\\SABD";
    k.terms = encode_terms(term_vector("declansatori exceptii blocuri anonime"));
    Corrections(data_path(c.ctx, kCorrectionsFile)).add(k);
    SemanticIndex idx;
    const std::string summary = build_semantic(c.ctx, scan_academic(c.ctx.cfg), idx);
    CHECK(summary.find("1 corrections") != std::string::npos);
    const auto top = idx.rank(term_vector("declansatori si exceptii"), 1);
    CHECK(!top.empty() && idx.profiles()[top[0].profile].label == "SABD");
}
