#include "commands.hpp"
#include "classifier.hpp"
#include "fold.hpp"
#include "journal.hpp"
#include "sorter.hpp"
#include <windows.h>
#include <algorithm>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

bool stat_file(const fs::path& p, uint64_t& size, uint64_t& mtime) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    size = (uint64_t(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    mtime = (uint64_t(fa.ftLastWriteTime.dwHighDateTime) << 32) | fa.ftLastWriteTime.dwLowDateTime;
    return true;
}

// Top terms of a document: what a correction remembers instead of its text.
std::string characteristic_terms(const Config& cfg, const fs::path& file) {
    const Extracted ex = extract_text(file, lower_ext(file), extract_options(cfg, true));
    return encode_terms(term_vector(ex.meta + " " + fold(path_utf8(file.stem())) + " " + ex.text, 32));
}

std::string keyword_prediction(const Config& cfg, const fs::path& file) {
    const Extracted ex = extract_text(file, lower_ext(file), extract_options(cfg, false));
    const Decision d = Classifier(cfg).classify(fold(path_utf8(file.stem())), lower_ext(file), ex.text);
    return d.subject >= 0 && !cfg.subjects[d.subject].keep ? cfg.subjects[d.subject].code : "-";
}

}  // namespace

fs::path data_path(const AppContext& ctx, const char* name) { return ctx.data / name; }

ExtractOptions extract_options(const Config& cfg, bool meta) {
    ExtractOptions o;
    o.pdftotext = cfg.pdftotext;
    o.pdfinfo = cfg.pdfinfo;
    o.meta = meta;
    return o;
}

std::string build_semantic(const AppContext& ctx, const AcademicTree& tree, SemanticIndex& idx,
                           const std::function<void(const std::string&)>& progress) {
    DocCache cache(data_path(ctx, kDocCacheFile));
    idx.build(ctx.cfg, tree, cache, extract_options(ctx.cfg, true), progress);
    cache.save();
    int used = 0;
    for (const Correction& c : Corrections(data_path(ctx, kCorrectionsFile)).list()) {
        int p = idx.find_rel(c.rel);
        if (p < 0) p = idx.find_label(c.label);
        if (p < 0) continue;
        idx.add_example(p, decode_terms(c.terms), 2);
        ++used;
    }
    if (used) idx.finalize();
    size_t docs = 0;
    for (const SubjectProfile& p : idx.profiles())
        docs += std::count(p.doc_kind.begin(), p.doc_kind.end(), 0);
    return "profiles: " + std::to_string(idx.profiles().size()) + " subjects, " + std::to_string(docs) +
           " documents (" + std::to_string(cache.misses) + " read, " + std::to_string(cache.hits) + " cached), " +
           std::to_string(used) + " corrections";
}

int cmd_scan(const AppContext& ctx) {
    const AcademicTree tree = scan_academic(ctx.cfg);
    FILE* o = ctx.out;
    if (!tree.root_exists) {
        std::fprintf(o, "root does not exist: %s\n", path_utf8(ctx.cfg.root).c_str());
        return 1;
    }
    std::fprintf(o, "root: %s\n\n", path_utf8(tree.root).c_str());
    std::fprintf(o, "%-5s %-4s %-6s %-6s %5s  %s\n", "year", "sem", "config", "kind", "files", "folder");
    for (const AcademicSubject& s : tree.subjects) {
        std::string types;
        for (const std::string& t : s.resource_types) types += (types.empty() ? "" : ",") + t;
        std::fprintf(o, "%-5s %-4s %-6s %-6s %5d  %s%s%s\n", s.year ? std::to_string(s.year).c_str() : "-",
                     s.semester ? std::to_string(s.semester).c_str() : "-",
                     s.config_subject >= 0 ? ctx.cfg.subjects[s.config_subject].code.c_str() : "-",
                     s.optional ? "opt" : (s.year && s.semester) ? "core" : "other", s.files, path_utf8(s.rel).c_str(),
                     types.empty() ? "" : "  [", types.empty() ? "" : (types + "]").c_str());
    }
    if (!tree.missing_config.empty()) {
        std::fprintf(o, "\nconfigured subjects without a folder yet (created on the first move):\n");
        for (int c : tree.missing_config)
            std::fprintf(o, "  %-6s %s\n", ctx.cfg.subjects[c].code.c_str(), path_utf8(ctx.cfg.subjects[c].dest).c_str());
    }
    if (!ctx.cfg.semantic) {
        std::fprintf(o, "\nsemantic = off: no subject profiles built\n");
        return 0;
    }
    std::fprintf(o, "\nbuilding subject profiles...\n");
    std::fflush(o);
    SemanticIndex idx;
    const std::string summary = build_semantic(ctx, tree, idx, [&](const std::string& l) {
        std::fprintf(o, "  reading %s\n", l.c_str());
        std::fflush(o);
    });
    std::fprintf(o, "%s\n\n", summary.c_str());
    for (int p = 0; p < static_cast<int>(idx.profiles().size()); ++p) {
        const SubjectProfile& sp = idx.profiles()[p];
        std::string terms;
        for (const std::string& t : idx.top_terms(p, 10)) terms += " " + t;
        std::fprintf(o, "%-8s %3zu docs%s:%s\n", sp.label.c_str(), sp.docs.size(), sp.decoy ? " (decoy)" : "", terms.c_str());
    }
    return 0;
}

int cmd_review(const AppContext& ctx) {
    const auto items = ReviewQueue(data_path(ctx, kReviewFile)).open_items();
    if (items.empty()) {
        std::fprintf(ctx.out, "review queue is empty\n");
        return 0;
    }
    for (const ReviewItem& it : items) {
        uint64_t size, mtime;
        const bool here = stat_file(it.path, size, mtime) && size == it.size && mtime == it.mtime;
        std::fprintf(ctx.out, "[%s] %s%s\n    suggestion: %s (%s via %s, score %.2f)\n    why: %s\n", it.id.c_str(),
                     path_utf8(it.path).c_str(), here ? "" : "  (moved or changed since)",
                     it.label.empty() ? "none - choose with --to" : it.label.c_str(), it.tier.c_str(), it.source.c_str(),
                     it.confidence, it.reason.c_str());
        if (!it.alternatives.empty()) std::fprintf(ctx.out, "    candidates: %s\n", it.alternatives.c_str());
    }
    std::fprintf(ctx.out, "\n%zu open. Accept: --accept ID [--to SUBJECT]; reject: --reject ID [--reason TEXT]\n", items.size());
    return 0;
}

int cmd_accept(const AppContext& ctx, const std::string& id, const std::string& to, const std::string& reason) {
    ReviewQueue q(data_path(ctx, kReviewFile));
    ReviewItem it;
    if (!q.find(id, it)) { std::fprintf(ctx.out, "no review item %s\n", id.c_str()); return 1; }
    if (it.status != "open") { std::fprintf(ctx.out, "item %s is already %s\n", id.c_str(), it.status.c_str()); return 1; }
    uint64_t size, mtime;
    if (!stat_file(it.path, size, mtime) || size != it.size || mtime != it.mtime) {
        q.resolve(id, "gone", "file moved or changed before review");
        std::fprintf(ctx.out, "%s was moved or changed since it was queued: item closed\n", path_utf8(it.path).c_str());
        return 1;
    }
    const AcademicTree tree = scan_academic(ctx.cfg);
    std::string label = it.label;
    fs::path rel = it.rel;
    if (!to.empty()) {
        std::string err;
        if (!resolve_subject(ctx.cfg, tree, to, label, rel, err)) { std::fprintf(ctx.out, "%s\n", err.c_str()); return 1; }
    } else if (label.empty()) {
        std::fprintf(ctx.out, "item %s has no single suggestion: give one with --to SUBJECT\n", id.c_str());
        return 1;
    }
    const fs::path dir = valid_destination(ctx.cfg, tree, rel);
    if (dir.empty()) { std::fprintf(ctx.out, "%s is not a valid subject folder\n", path_utf8(rel).c_str()); return 1; }
    // The user chose something else than suggested: that is a correction worth remembering.
    if (label != it.label) {
        Correction c;
        c.name = path_utf8(it.path.filename());
        c.hash = quick_hash(it.path);
        c.predicted = it.label.empty() ? "-" : it.label;
        c.label = label;
        c.rel = rel;
        c.reason = reason;
        c.version = it.version;
        c.terms = characteristic_terms(ctx.cfg, it.path);
        Corrections(data_path(ctx, kCorrectionsFile)).add(c);
    }
    std::error_code ec;
    Journal j(data_path(ctx, kJournalFile));
    const fs::path dst = j.move(it.path, dir, "review", label, ec);
    if (dst.empty()) { std::fprintf(ctx.out, "move failed: %s\n", ec.message().c_str()); return 1; }
    q.resolve(id, "accepted", label);
    std::fprintf(ctx.out, "moved %s -> %s%s\n", path_utf8(it.path).c_str(), path_utf8(dst).c_str(),
                 ec ? " (verification warning)" : "");
    return 0;
}

int cmd_reject(const AppContext& ctx, const std::string& id, const std::string& reason) {
    ReviewQueue q(data_path(ctx, kReviewFile));
    ReviewItem it;
    if (!q.find(id, it)) { std::fprintf(ctx.out, "no review item %s\n", id.c_str()); return 1; }
    if (it.status != "open") { std::fprintf(ctx.out, "item %s is already %s\n", id.c_str(), it.status.c_str()); return 1; }
    q.resolve(id, "rejected", reason);
    std::fprintf(ctx.out, "rejected %s: %s stays where it is\n", id.c_str(), path_utf8(it.path).c_str());
    return 0;
}

int cmd_journal(const AppContext& ctx, size_t last) {
    const auto recs = Journal(data_path(ctx, kJournalFile)).records();
    if (recs.empty()) { std::fprintf(ctx.out, "no moves recorded\n"); return 0; }
    const size_t from = recs.size() > last ? recs.size() - last : 0;
    for (size_t i = from; i < recs.size(); ++i) {
        const MoveRecord& m = recs[i];
        std::fprintf(ctx.out, "%s  %s  %-7s %-10s %-12s %s -> %s%s%s\n", m.id.c_str(), m.time.c_str(), state_name(m.state),
                     m.kind.c_str(), m.label.c_str(), path_utf8(m.src).c_str(),
                     m.final_path.empty() ? path_utf8(m.dest_dir).c_str() : path_utf8(m.final_path).c_str(),
                     m.error.empty() ? "" : "  ! ", m.error.c_str());
    }
    std::fprintf(ctx.out, "\nundo one with --undo ID (or --undo last)\n");
    return 0;
}

int cmd_undo(const AppContext& ctx, const std::string& spec) {
    std::string msg;
    const bool ok = Journal(data_path(ctx, kJournalFile)).undo(spec, msg);
    std::fprintf(ctx.out, "%s\n", msg.c_str());
    return ok ? 0 : 1;
}

int cmd_correct(const AppContext& ctx, const fs::path& file, const std::string& to, const std::string& reason) {
    uint64_t size, mtime;
    if (!stat_file(file, size, mtime)) { std::fprintf(ctx.out, "not a file: %s\n", path_utf8(file).c_str()); return 1; }
    const AcademicTree tree = scan_academic(ctx.cfg);
    std::string label, err;
    fs::path rel;
    if (!resolve_subject(ctx.cfg, tree, to, label, rel, err)) { std::fprintf(ctx.out, "%s\n", err.c_str()); return 1; }
    const fs::path dir = valid_destination(ctx.cfg, tree, rel);
    Correction c;
    c.name = path_utf8(file.filename());
    c.hash = quick_hash(file);
    c.predicted = keyword_prediction(ctx.cfg, file);
    c.label = label;
    c.rel = rel;
    c.reason = reason;
    c.version = algorithm_version(nullptr, nullptr);
    c.terms = characteristic_terms(ctx.cfg, file);
    if (!Corrections(data_path(ctx, kCorrectionsFile)).add(c)) {
        std::fprintf(ctx.out, "cannot write the corrections file\n");
        return 1;
    }
    std::fprintf(ctx.out, "remembered [%s]: %s is %s (FileSolver said %s)\n", c.id.c_str(), c.name.c_str(), label.c_str(),
                 c.predicted.c_str());
    if (path_within(file.parent_path(), dir) && path_within(dir, file.parent_path())) return 0;  // already there
    const bool inside = path_within(file, ctx.cfg.downloads) || path_within(file, ctx.cfg.root);
    if (!inside) {
        std::fprintf(ctx.out, "not moved: the file is outside Downloads and the faculty folder\n");
        return 0;
    }
    std::error_code ec;
    const fs::path dst = Journal(data_path(ctx, kJournalFile)).move(file, dir, "correction", label, ec);
    if (dst.empty()) { std::fprintf(ctx.out, "move failed: %s\n", ec.message().c_str()); return 1; }
    std::fprintf(ctx.out, "moved -> %s\n", path_utf8(dst).c_str());
    return 0;
}

int cmd_corrections(const AppContext& ctx) {
    const auto list = Corrections(data_path(ctx, kCorrectionsFile)).list();
    if (list.empty()) { std::fprintf(ctx.out, "no corrections\n"); return 0; }
    for (const Correction& c : list)
        std::fprintf(ctx.out, "[%s] %s  %s: %s -> %s%s%s\n", c.id.c_str(), c.time.c_str(), c.name.c_str(),
                     c.predicted.c_str(), c.label.c_str(), c.reason.empty() ? "" : "  because: ", c.reason.c_str());
    std::fprintf(ctx.out, "\nremove one with --forget ID\n");
    return 0;
}

int cmd_forget(const AppContext& ctx, const std::string& id) {
    const bool ok = Corrections(data_path(ctx, kCorrectionsFile)).forget(id);
    std::fprintf(ctx.out, ok ? "forgot correction %s\n" : "no active correction %s\n", id.c_str());
    return ok ? 0 : 1;
}

}  // namespace fsolve
