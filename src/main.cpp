#include "categorize.hpp"
#include "classifier.hpp"
#include "commands.hpp"
#include "journal.hpp"
#include "cli.hpp"
#include "config.hpp"
#include "evaluate.hpp"
#include "extract.hpp"
#include "fold.hpp"
#include "log.hpp"
#include "seen_cache.hpp"
#include "sorter.hpp"
#include "watcher.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include <algorithm>
#include <iterator>
#include <chrono>
#include <memory>

#ifndef FSOLVE_CONSOLE
#define FSOLVE_CONSOLE 0
#endif

namespace fs = std::filesystem;
using namespace fsolve;

namespace {

constexpr uint64_t kCacheVersion = 1;  // bump when extraction/scoring logic changes
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"FileSolver";
constexpr DWORD kAutostartDelayMs = 30000;

void enter_background_mode() {
    // Lowest CPU, I/O and memory priority for this process.
    SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);
    // Windows 11 EcoQoS ("efficiency mode"): efficient cores, low clocks.
    struct { ULONG Version, ControlMask, StateMask; } eco{1, 1, 1};  // EXECUTION_SPEED throttling on
    SetProcessInformation(GetCurrentProcess(), static_cast<PROCESS_INFORMATION_CLASS>(4) /*ProcessPowerThrottling*/,
                          &eco, sizeof eco);
}

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    fs::path r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}

fs::path exe_dir() {
    wchar_t buf[4096];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return fs::path(std::wstring(buf, n)).parent_path();
}

// True if no running process has this PID (and it is not ours).
bool pid_is_dead(DWORD pid) {
    if (pid == GetCurrentProcessId()) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return GetLastError() != ERROR_ACCESS_DENIED;  // denied = exists
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return !alive;
}

// Leftover temp copies of PDFs (fsolve_<pid>_<n>.pdf) whose creating process is gone.
// Not judged by mtime: hard links/copies inherit the download's old timestamp.
void clean_stale_temp_files() {
    wchar_t buf[MAX_PATH + 2];
    const DWORD n = GetTempPathW(static_cast<DWORD>(std::size(buf)), buf);
    if (n == 0 || n >= std::size(buf)) return;
    const fs::path dir(std::wstring(buf, n));
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::wstring name = it->path().filename().wstring();
        std::error_code e2;
        if (!name.starts_with(L"fsolve_") || !name.ends_with(L".pdf")) continue;
        const wchar_t* p = name.c_str() + 7;
        wchar_t* endp = nullptr;
        const unsigned long pid = std::wcstoul(p, &endp, 10);
        if (endp == p || *endp != L'_') continue;
        if (it->is_regular_file(e2) && !e2 && pid_is_dead(static_cast<DWORD>(pid))) fs::remove(it->path(), e2);
    }
}

bool set_autostart(bool on) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return false;
    LSTATUS s;
    if (on) {
        const std::wstring cmd = L"\"" + (exe_dir() / L"filesolverw.exe").wstring() + L"\" --autostart";
        s = RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        s = RegDeleteValueW(key, kRunValue);
        if (s == ERROR_FILE_NOT_FOUND) s = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return s == ERROR_SUCCESS;
}

std::vector<std::wstring> command_line_args() {
    std::vector<std::wstring> out;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return {L"--invalid-command-line"};  // never fall through to watch mode
    for (int i = 1; i < argc; ++i) out.emplace_back(argv[i]);
    LocalFree(argv);
    return out;
}

const char* source_label(HitSource s) {
    switch (s) {
        case HitSource::Text: return "text";
        case HitSource::Filename: return "fname";
        case HitSource::Name: return "name";
        case HitSource::Ext: return "ext";
    }
    return "?";
}

// Classify one file (no move, no cache) and print where every point came from.
int explain_file(const AppContext& ctx, const fs::path& file) {
    const Config& cfg = ctx.cfg;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        std::fprintf(stderr, "not a file: %s\n", path_utf8(file).c_str());
        return 1;
    }
    const ExtractOptions xopt = extract_options(cfg, cfg.semantic);
    const std::string ext = lower_ext(file);
    const Extracted ex = extract_text(file, ext, xopt);
    const Classifier clf(cfg);
    std::vector<HitInfo> hits;
    const Decision d = clf.classify(fold(path_utf8(file.stem())), ext, ex.text, &hits);

    const char* status = ex.status == ExtractStatus::Ok ? "ok" : ex.status == ExtractStatus::Failed ? "FAILED" : "unsupported";
    std::printf("file: %s\nextract: %s, %zu folded bytes\n", path_utf8(file).c_str(), status, ex.text.size());
    for (size_t s = 0; s < cfg.subjects.size(); ++s) {
        if (d.scores[s] == 0) continue;
        const char* tag = cfg.subjects[s].keep ? "  (decoy: keep)" : d.anchored[s] ? "  (anchored)" : "  (no anchor)";
        std::printf("\n%-6s %4d%s\n", cfg.subjects[s].code.c_str(), d.scores[s], tag);
        std::vector<const HitInfo*> mine;
        for (const HitInfo& h : hits)
            if (h.subject == static_cast<int>(s)) mine.push_back(&h);
        std::stable_sort(mine.begin(), mine.end(), [](const HitInfo* a, const HitInfo* b) { return a->points > b->points; });
        for (const HitInfo* h : mine)
            std::printf("  %+4d  %-5s x%d %c %s\n", h->points, source_label(h->source), h->hits, h->anchor ? '!' : ' ',
                        h->pattern.c_str());
    }
    std::printf("\nbest %d, second %d (min_score %d, min_margin %.2f)\n", d.best, d.second, cfg.min_score, cfg.min_margin);
    if (d.no_anchor >= 0)
        std::printf("verdict: keep (no anchor: %s passes the thresholds but no course-specific '!' keyword hit)\n",
                    cfg.subjects[d.no_anchor].code.c_str());
    else if (d.subject < 0) std::printf("verdict: keep (no subject passes the thresholds)\n");
    else if (cfg.subjects[d.subject].keep) std::printf("verdict: keep (decoy %s wins)\n", cfg.subjects[d.subject].code.c_str());
    else std::printf("verdict: move -> %s\n", cfg.subjects[d.subject].code.c_str());

    // What would happen to it as non-uni material (shown even when non_academic = keep).
    if (!cfg.categories.empty() && (d.subject < 0 || cfg.subjects[d.subject].keep)) {
        const char* mode = cfg.non_academic == NonAcademic::Desktop ? "" : " [non_academic = keep: not applied]";
        if (ex.status == ExtractStatus::Failed) {
            std::printf("desktop: no (extraction failed; retried later)%s\n", mode);
        } else if (!no_academic_evidence(cfg, d, ext)) {
            std::printf("desktop: no (academic evidence: stays in Downloads)%s\n", mode);
        } else {
            const int c = Categorizer(cfg).categorize(fold(path_utf8(file.stem())), ext);
            const FileKind kind = file_kind(file);
            if (c < 0) std::printf("desktop: no category matches%s\n", mode);
            else if (!kind_agrees(ext, kind))
                std::printf("desktop: no (type mismatch: %s but content is %s)%s\n", ext.c_str(), kind_name(kind), mode);
            else
                std::printf("desktop: -> %s (%s)%s\n", cfg.categories[c].name.c_str(),
                            path_utf8(cfg.categories[c].dest).c_str(), mode);
        }
    }

    // The semantic stage's opinion (only consulted when the keyword rules do not move the file).
    if (cfg.semantic) {
        const AcademicTree tree = scan_academic(cfg);
        SemanticIndex idx;
        const std::string summary = build_semantic(ctx, tree, idx);
        if (!ex.meta.empty()) std::printf("\nmetadata: %s\n", ex.meta.c_str());
        const bool no_text = term_vector(ex.text, 8).size() < 3;
        const std::string stem = fold(path_utf8(file.stem()));
        const TermVec doc = no_text ? TermVec{} : term_vector(ex.meta + " " + stem + " " + ex.text);
        const SemanticVerdict v = judge(idx, cfg, doc, stem, d);
        std::printf("\nsemantic (%s):\n", summary.c_str());
        for (const Candidate& c : v.top)
            std::printf("  %-10s %.3f\n", idx.profiles()[c.profile].label.c_str(), c.score);
        std::printf("semantic verdict: %s%s%s (score %.2f): %s\n", tier_name(v.tier), v.profile >= 0 ? " " : "",
                    v.profile >= 0 ? idx.profiles()[v.profile].label.c_str() : "", v.confidence, v.reason.c_str());
        if (d.subject >= 0 && !cfg.subjects[d.subject].keep) std::printf("  (not used: the keyword verdict wins)\n");
    }
    return 0;
}

std::string score_list(const Config& cfg, const std::vector<int>& scores) {
    std::string s;
    for (size_t i = 0; i < scores.size(); ++i) {
        if (scores[i] == 0) continue;
        if (!s.empty()) s += ' ';
        s += cfg.subjects[i].code + "=" + std::to_string(scores[i]);
    }
    return "[" + s + "]";
}

// Classify every file of the hand-sorted subject folders under `dir` (read-only:
// no move, no cache) and report how often the classifier agrees with the user.
int evaluate_dir(const Config& cfg, const fs::path& dir, const fs::path& cache_file, uint64_t fingerprint) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        std::fprintf(stderr, "not a folder: %s\n", path_utf8(dir).c_str());
        return 1;
    }
    const ExtractOptions xopt = extract_options(cfg, cfg.semantic);
    std::vector<EvalDoc> docs;
    int failed = 0;
    EvalCache cache(cache_file, fingerprint);
    const Classifier clf(cfg);
    const EvalLimits lim;
    std::vector<SubjectEval> results(cfg.subjects.size());
    for (int s = 0; s < static_cast<int>(cfg.subjects.size()); ++s) {
        const Subject& sub = cfg.subjects[s];
        if (sub.keep) continue;
        const fs::path folder = dir / sub.dest;
        for (const fs::path& file : eval_candidates(folder, lim)) {
            const std::string ext = lower_ext(file);
            const std::string stem = fold(path_utf8(file.stem()));
            std::error_code fe;
            const uint64_t fsize = fs::file_size(file, fe);
            const uint64_t fmtime = static_cast<uint64_t>(fs::last_write_time(file, fe).time_since_epoch().count());
            const std::string ckey = path_utf8(file);
            EvalCacheEntry entry;
            if (const EvalCacheEntry* hit = fe ? nullptr : cache.find(ckey, fsize, fmtime)) {
                entry = *hit;
                ++cache.hits;
            } else {
                const Extracted ex = extract_text(file, ext, xopt);
                entry.failed = ex.status == ExtractStatus::Failed;
                entry.d = clf.classify(stem, ext, ex.text);
                entry.vec = term_vector(ex.text, 8).size() < 3 ? TermVec{} : term_vector(ex.meta + " " + stem + " " + ex.text);
                ++cache.misses;
                if (!fe) cache.put(ckey, fsize, fmtime, entry);
            }
            if (entry.failed) ++failed;
            const Decision& d = entry.d;
            tally(cfg, s, d, path_utf8(file.lexically_relative(folder)), results[s]);
            if (cfg.semantic) {
                EvalDoc e;
                e.truth = s;
                e.vec = entry.vec;
                e.d = d;
                e.name = stem;
                e.file = sub.code + "/" + path_utf8(file.lexically_relative(folder));
                docs.push_back(std::move(e));
            }
        }
        const SubjectEval& r = results[s];
        std::printf("%-6s files %4d  correct %4d  wrong %3d  undecided %4d\n", sub.code.c_str(), r.files, r.correct,
                    r.wrong, r.undecided);
        for (const EvalWrong& w : r.wrongs)
            std::printf("    WRONG %s -> %s  %s\n", w.file.c_str(), cfg.subjects[w.predicted].code.c_str(),
                        score_list(cfg, w.scores).c_str());
        std::fflush(stdout);
    }
    cache.save();
    if (cache.hits) std::printf("(%zu of %zu files came from the evaluation cache)\n", cache.hits, cache.hits + cache.misses);
    const EvalTotals t = totals(results);
    char precision[16] = "n/a";
    if (t.moved() > 0) std::snprintf(precision, sizeof precision, "%.1f%%", 100.0 * t.precision());
    std::printf("\noverall: files %d, correct %d, wrong %d, undecided %d; precision %s (correct/moved), "
                "recall %.1f%% (correct/files)\n",
                t.files, t.correct, t.wrong, t.undecided, precision, 100.0 * t.recall());
    if (failed) std::printf("note: %d files could not be extracted this run (timeouts?) and count as undecided\n", failed);
    if (cfg.semantic) {
        const SemanticEval r = evaluate_semantic(cfg, docs);
        auto pct = [](int a, int b) { return b ? 100.0 * a / b : 0.0; };
        std::printf("\nsemantic stage (leave-one-out, min_similarity %.2f, min_margin %.2f):\n", cfg.semantic_min_similarity,
                    cfg.semantic_min_margin);
        std::printf("  propose   %4d  correct %d (precision %.1f%%)\n", r.propose, r.propose_correct, pct(r.propose_correct, r.propose));
        std::printf("  ambiguous %4d  truth among candidates %d\n", r.ambiguous, r.ambiguous_has_truth);
        std::printf("  none      %4d  (abstained: %.1f%%)\n", r.none, pct(r.none, r.files));
        std::printf("  keyword-undecided files %d: rescued correctly %d, wrongly %d (they would be review proposals)\n",
                    r.keyword_undecided, r.rescued, r.rescued_wrong);
        std::printf("  file-name shape pointed at one subject for %d files, rightly for %d\n", r.hint_strong, r.hint_correct);
        std::printf("  by confidence (proposals at or above):\n");
        for (const SemanticEval::Bucket& b : r.buckets)
            std::printf("    >= %.2f  %4d proposals, %4d correct, %3d wrong  (precision %.1f%%, would move %.1f%% of all files)\n",
                        b.min_confidence, b.proposals, b.correct, b.proposals - b.correct, pct(b.correct, b.proposals),
                        pct(b.proposals, r.files));
        for (const std::string& w : r.wrong) std::printf("    WRONG %s\n", w.c_str());
    }
    return 0;
}

}  // namespace

int main() {
#if FSOLVE_CONSOLE
    SetConsoleOutputCP(CP_UTF8);
#endif
    const Args args = parse_args(command_line_args());
    const Mode mode = select_mode(args);
    if (mode == Mode::Usage) {
        std::fprintf(stderr,
                     "usage: filesolver [--config FILE] [--autostart]          watch Downloads\n"
                     "       filesolver [--config FILE] (--once | --dry-run) [--rescan]\n"
                     "       filesolver [--config FILE] --explain FILE\n"
                     "       filesolver [--config FILE] --evaluate DIR\n"
                     "       filesolver [--config FILE] --scan | --review | --journal | --corrections\n"
                     "       filesolver [--config FILE] --accept ID [--to SUBJECT] [--reason TEXT]\n"
                     "       filesolver [--config FILE] --reject ID [--reason TEXT] | --undo ID|last | --forget ID\n"
                     "       filesolver [--config FILE] --correct FILE --to SUBJECT [--reason TEXT]\n"
                     "       filesolver --install | --uninstall\n"
                     "  (no flags)   watch Downloads and sort new files (use filesolverw.exe for no window)\n"
                     "  --once       sort what is in Downloads now, then exit\n"
                     "  --dry-run    like --once, but only print what would be moved (subject and Desktop moves)\n"
                     "  --rescan     with --once/--dry-run: forget files already judged as not uni material\n"
                     "  --install    start filesolverw.exe (next to this exe) at login\n"
                     "  --uninstall  remove the login entry\n"
                     "  --explain    classify one file (no move): keyword hits, verdict and Desktop category\n"
                     "  --evaluate   classify the files of already-sorted subject folders under DIR (no move)\n"
                     "               and report per-subject accuracy (plus the semantic stage, leave-one-out)\n"
                     "  --scan       show the faculty folder tree as discovered; rebuild subject profiles\n"
                     "  --review     list suggestions waiting for a decision\n"
                     "  --accept     move a suggested file (--to: to another subject; remembered as a correction)\n"
                     "  --reject     close a suggestion; the file stays where it is\n"
                     "  --journal    recent moves with their ids;  --undo ID|last: put a move back (verified)\n"
                     "  --correct    tell FileSolver where FILE really belongs (remembered, file moved there)\n"
                     "  --corrections / --forget ID   list / delete remembered corrections\n");
        return 64;
    }
    if (mode == Mode::Install || mode == Mode::Uninstall) {
        const bool install = mode == Mode::Install;
        const bool ok = set_autostart(install);
        std::printf("%s %s\n", install ? "autostart install" : "autostart removal", ok ? "ok" : "FAILED");
        return ok ? 0 : 1;
    }

    // Per-user state (log, journal, review queue, caches). FILESOLVER_DATA overrides it (tests, portable use).
    const fs::path data = [] {
        const wchar_t* env = _wgetenv(L"FILESOLVER_DATA");
        return env && *env ? fs::path(env) : known_folder(FOLDERID_LocalAppData) / L"FileSolver";
    }();
    const fs::path cfg_path = args.has_config ? args.config : exe_dir() / L"subjects.cfg";
    auto load = [&](AppContext& ctx, std::string* text) -> bool {
        try {
            const std::string t = read_text_file(cfg_path);
            ctx.cfg = parse_config(t);
            if (text) *text = t;
        } catch (const std::exception& e) {
            const std::string msg = "config error (" + path_utf8(cfg_path) + "): " + e.what();
            if (text) log_line(msg);
            else std::fprintf(stderr, "%s\n", msg.c_str());
            return false;
        }
        ctx.data = data;
        if (ctx.cfg.downloads.empty()) ctx.cfg.downloads = known_folder(FOLDERID_Downloads);
        if (ctx.cfg.desktop.empty()) ctx.cfg.desktop = known_folder(FOLDERID_Desktop);
        if (ctx.cfg.pdfinfo.empty()) {
            const fs::path guess = ctx.cfg.pdftotext.parent_path() / L"pdfinfo.exe";
            std::error_code e;
            if (!ctx.cfg.pdftotext.parent_path().empty() && fs::exists(guess, e)) ctx.cfg.pdfinfo = guess;
        }
        return true;
    };

    if (mode != Mode::Once && mode != Mode::Watch) {
        // One-shot tools: they print to the console and share the data folder with the watcher.
        AppContext ctx;
        if (!load(ctx, nullptr)) return 2;
        std::error_code ec;
        fs::create_directories(data, ec);
        auto w = [](const std::wstring& s) { return path_utf8(fs::path(s)); };
        try {
            switch (mode) {
                case Mode::Explain: return explain_file(ctx, args.explain);
                case Mode::Evaluate: {
                    const std::string cfg_text = read_text_file(cfg_path);
                    uint64_t fp = fnv1a(cfg_text.data(), cfg_text.size());
                    const int versions[] = {kExtractorVersion, kSemanticVersion};
                    fp = fnv1a(versions, sizeof versions, fp);
                    return evaluate_dir(ctx.cfg, args.evaluate, data / L"eval-cache.tsv", fp);
                }
                case Mode::Scan: return cmd_scan(ctx);
                case Mode::Review: return cmd_review(ctx);
                case Mode::Accept: return cmd_accept(ctx, w(args.accept), w(args.to), w(args.reason));
                case Mode::Reject: return cmd_reject(ctx, w(args.reject), w(args.reason));
                case Mode::Journal: return cmd_journal(ctx);
                case Mode::Undo: return cmd_undo(ctx, w(args.undo));
                case Mode::Correct: return cmd_correct(ctx, args.correct, w(args.to), w(args.reason));
                case Mode::Corrections: return cmd_corrections(ctx);
                case Mode::Forget: return cmd_forget(ctx, w(args.forget));
                default: return 64;
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "error: %s\n", e.what());
            return 3;
        }
    }
    const bool once = mode == Mode::Once;

    enter_background_mode();
    // Watch mode owns the shared state (log, seen caches): take the single-instance
    // mutex before touching any of it.
    HANDLE mutex = nullptr;
    if (!once) {
        mutex = CreateMutexW(nullptr, FALSE, L"Local\\FileSolver.Watcher");
        if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // already running
    }
    std::error_code ec;
    fs::create_directories(data, ec);
    log_init(data / L"filesolver.log", FSOLVE_CONSOLE != 0);

    AppContext ctx;
    std::string cfg_text;
    if (!load(ctx, &cfg_text)) return 2;
    Config& cfg = ctx.cfg;
    if (const std::string err = check_folders(cfg); !err.empty()) {
        log_line("config error (" + path_utf8(cfg_path) + "): " + err);
        return 2;
    }

    const uint64_t fp = fnv1a(cfg_text.data(), cfg_text.size()) ^ kCacheVersion;
    wchar_t seen_name[48];
    std::swprintf(seen_name, std::size(seen_name), L"seen-%016llx.txt", static_cast<unsigned long long>(fp));
    const fs::path seen_file = data / seen_name;
    if (mutex) {
        clean_stale_temp_files();
        // Only the single watcher may prune: other seen files belong to old configs.
        for (fs::directory_iterator it(data, ec), end; !ec && it != end; it.increment(ec)) {
            const std::wstring n = it->path().filename().wstring();
            if (n != seen_name && n.starts_with(L"seen") && n.ends_with(L".txt")) {
                std::error_code rec;  // a locked file must not stop the loop
                fs::remove(it->path(), rec);
            }
        }
        ec.clear();
    }
    if (args.rescan) fs::remove(seen_file, ec);
    SeenCache cache(seen_file, fp);
    Sorter sorter(cfg, cache, args.dry_run);

    // Reliability and learning services: journal (undo/recovery), review queue,
    // corrections, folder tree; semantic profiles and AI only when configured.
    Journal journal(data_path(ctx, kJournalFile));
    if (!args.dry_run)
        if (const int n = journal.recover()) log_line("journal: settled " + std::to_string(n) + " interrupted move(s)");
    ReviewQueue review(data_path(ctx, kReviewFile));
    Corrections corrections(data_path(ctx, kCorrectionsFile));
    AcademicTree tree = scan_academic(cfg);
    SemanticIndex index;
    std::unique_ptr<AiProvider> ai;
    AiCache ai_cache(data_path(ctx, kAiCacheFile));
    ULONGLONG built_at = 0;
    if (cfg.semantic) {
        log_line("semantic: building subject profiles");
        log_line(build_semantic(ctx, tree, index));
        built_at = GetTickCount64();
        std::string why;
        ai = make_provider(cfg, why);
        if (ai) log_line("ai: " + ai->name() + " for ambiguous documents (suggestions only, reviewed)");
        else if (cfg.ai_provider != "none") log_line("ai: disabled: " + why);
    }
    SorterServices svc;
    svc.journal = args.dry_run ? nullptr : &journal;
    svc.review = &review;
    svc.corrections = &corrections;
    svc.tree = &tree;
    if (cfg.semantic) {
        svc.semantic = &index;
        svc.ai = ai.get();
        svc.ai_cache = &ai_cache;
        // Folders change (new subject, new documents): rebuild at most every 10 minutes,
        // cheaply, since unchanged files come from the term-vector cache.
        svc.refresh = [&] {
            if (GetTickCount64() - built_at < 10 * 60 * 1000) return;
            tree = scan_academic(cfg);
            log_line("semantic: refresh: " + build_semantic(ctx, tree, index));
            built_at = GetTickCount64();
        };
    } else {
        svc.refresh = [&] {};
    }
    sorter.attach(std::move(svc));

    if (once) {
        log_line(std::string(args.dry_run ? "dry run" : "sorting") + " " + path_utf8(cfg.downloads) +
                 (cfg.non_academic == NonAcademic::Desktop ? " (non-uni files -> " + path_utf8(cfg.desktop) + ")" : ""));
        const SortStats st = sort_existing(cfg.downloads, sorter, nullptr);
        log_line("done: " + describe(st));
        if (st.queued > 0 && !args.dry_run) log_line(std::to_string(st.queued) + " suggestion(s) waiting: filesolver --review");
        return st.errors > 0 ? 1 : 0;
    }

    if (args.autostart) Sleep(kAutostartDelayMs);           // let login settle first
    log_line("watching " + path_utf8(cfg.downloads));
    watch_downloads(cfg.downloads, sorter);
    CloseHandle(mutex);
    return 1;
}
