#include "sorter.hpp"
#include "fold.hpp"
#include "log.hpp"
#include "mover.hpp"
#include <cstdio>
#include <windows.h>
#include <initializer_list>
#include <algorithm>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

// False while another process holds the file open for writing.
bool is_quiescent(const fs::path& file) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return true;
    }
    const DWORD err = GetLastError();
    return err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION;
}

std::string describe(const Config& cfg, const Decision& d) {
    std::string s = "[";
    for (size_t i = 0; i < d.scores.size(); ++i) {
        if (d.scores[i] == 0) continue;
        if (s.size() > 1) s += ' ';
        s += cfg.subjects[i].code + "=" + std::to_string(d.scores[i]);
    }
    return s + "]";
}

}  // namespace

bool is_partial_download(std::string_view ext) {
    const std::initializer_list<std::string_view> partial = {".crdownload", ".part", ".partial", ".download",
                                                              ".opdownload", ".tmp", ".!ut"};
    return std::find(partial.begin(), partial.end(), ext) != partial.end();
}

bool no_academic_evidence(const Config& cfg, const Decision& d, std::string_view ext) {
    if (d.subject >= 0 || d.no_anchor >= 0 || d.best >= cfg.min_score) return false;
    for (size_t s = 0; s < cfg.subjects.size(); ++s) {
        const Subject& sub = cfg.subjects[s];
        if (sub.keep) continue;
        if (d.anchored[s]) return false;
        if (!ext.empty() && std::find(sub.exts.begin(), sub.exts.end(), ext) != sub.exts.end()) return false;
    }
    return true;
}

std::string algorithm_version(const SemanticIndex* idx, const AiProvider* ai) {
    char b[96];
    std::snprintf(b, sizeof b, "kw1/x%d/sem%d", kExtractorVersion, kSemanticVersion);
    std::string v = b;
    if (idx) {
        std::snprintf(b, sizeof b, "/prof-%08x", static_cast<unsigned>(idx->version()));
        v += b;
    }
    if (ai) v += "/ai-" + ai->name();
    return v;
}

Sorter::Sorter(const Config& cfg, SeenCache& cache, bool dry_run)
    : cfg_(cfg), clf_(cfg), cat_(cfg), cache_(cache), dry_run_(dry_run) {
    xopt_.pdftotext = cfg.pdftotext;
    xopt_.pdfinfo = cfg.pdfinfo;
}

void Sorter::attach(SorterServices s) {
    svc_ = std::move(s);
    xopt_.meta = svc_.semantic && cfg_.semantic;
}

fs::path Sorter::move_file(const fs::path& file, const Target& t, std::error_code& ec) {
    if (svc_.journal) return svc_.journal->move(file, t.dir, t.kind, t.label, ec);
    return move_into(file, t.dir, ec);
}

// Destinations not chosen by the keyword rules must be real (or configured) subject folders.
fs::path Sorter::checked_dest(const fs::path& rel) const {
    if (svc_.tree) return valid_destination(cfg_, *svc_.tree, rel);
    const AcademicTree none;
    return valid_destination(cfg_, none, rel);
}

Outcome Sorter::queue(const fs::path& file, uint64_t key, uint64_t size, uint64_t mtime, ReviewItem item) {
    const std::string name = path_utf8(file.filename());
    const std::string what = (item.label.empty() ? std::string("?") : item.label) + " (" + item.tier + ", " +
                             item.source + "): " + item.reason;
    if (dry_run_) {
        log_line("WOULD  review " + name + " -> " + what);
        return Outcome::Queued;
    }
    item.path = file;
    item.size = size;
    item.mtime = mtime;
    item.version = algorithm_version(svc_.semantic, svc_.ai);
    if (svc_.review->add(item)) log_line("review " + name + " -> " + what + "  [id " + item.id + "]");
    cache_.add(key);
    return Outcome::Queued;
}

Outcome Sorter::handle(const fs::path& file) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &fa)) return Outcome::Skipped;
    // Links/junctions are never followed or moved; cloud placeholders are not
    // read (that would download them).
    if (fa.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM |
                               FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE |
                               FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS))
        return Outcome::Skipped;
    const std::wstring wname = file.filename().wstring();
    if (wname.starts_with(L"~$") || wname == L"desktop.ini") return Outcome::Skipped;
    const std::string ext = lower_ext(file);
    if (is_partial_download(ext)) return Outcome::Skipped;

    const uint64_t size = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    // Firefox creates the final name as an empty placeholder while downloading to ".part".
    if (size == 0) return Outcome::Retry;
    const uint64_t mtime =
        (static_cast<uint64_t>(fa.ftLastWriteTime.dwHighDateTime) << 32) | fa.ftLastWriteTime.dwLowDateTime;
    const uint64_t key = SeenCache::key_for(wname, size, mtime);
    if (cache_.contains(key)) return Outcome::Skipped;
    if (!is_quiescent(file)) return Outcome::Retry;

    const std::string name = path_utf8(file.filename());
    Target target;
    if (auto it = pending_moves_.find(key); it != pending_moves_.end()) {
        target = it->second;
    } else {
        const Extracted ex = extract_text(file, ext, xopt_);
        const std::string stem = fold(path_utf8(file.stem()));
        const bool cacheable = ex.status != ExtractStatus::Failed;

        // 1. The user already said where this exact content belongs.
        bool corrected = false;
        if (svc_.corrections && !svc_.corrections->empty()) {
            Correction c;
            if (svc_.corrections->find_hash(quick_hash(file), c)) {
                const fs::path dir = checked_dest(c.rel);
                if (!dir.empty()) {
                    target = {dir, c.label, "correction"};
                    corrected = true;
                    log_line((dry_run_ ? "WOULD  " : "known  ") + name + " -> " + c.label + "  (your correction " + c.id + ")");
                    if (dry_run_) return Outcome::Moved;
                } else {
                    log_line("warn   " + name + ": correction " + c.id + " points at a folder that no longer exists");
                }
            }
        }

        const Decision d = clf_.classify(stem, ext, ex.text);
        const std::string why = describe(cfg_, d);
        const bool decoy_won = d.subject >= 0 && cfg_.subjects[d.subject].keep;
        if (corrected) {
            // handled above
        } else if (d.subject >= 0 && !decoy_won) {
            // 2. Keyword rules: a clear, anchored winner.
            const Subject& sub = cfg_.subjects[d.subject];
            target = {cfg_.root / sub.dest, sub.code, "subject"};
            log_line((dry_run_ ? "WOULD  " : "match  ") + name + " -> " + sub.code + "  " + why);
            if (dry_run_) return Outcome::Moved;
        } else {
            // 3. Semantic stage (never for electives the decoys caught).
            if (svc_.semantic && svc_.review && cfg_.semantic && cacheable && !decoy_won) {
                if (svc_.refresh) svc_.refresh();
                const SemanticIndex& idx = *svc_.semantic;
                // Too little text to judge by content (scans, images): the name alone is not enough.
                const bool no_text = term_vector(ex.text, 8).size() < 3;
                const TermVec doc = no_text ? TermVec{} : term_vector(ex.meta + " " + stem + " " + ex.text);
                const SemanticVerdict v = judge(idx, cfg_, doc, stem, d);
                std::string alts;
                for (const Candidate& c : v.top) {
                    char b[96];
                    std::snprintf(b, sizeof b, "%s%s %.2f", alts.empty() ? "" : ", ", idx.profiles()[c.profile].label.c_str(), c.score);
                    alts += b;
                }
                if (v.tier == SemanticVerdict::Tier::Propose) {
                    const SubjectProfile& p = idx.profiles()[v.profile];
                    const fs::path dir = checked_dest(p.rel);
                    if (!dir.empty() && (cfg_.semantic_auto_move || (cfg_.semantic_auto_confident && v.confident))) {
                        target = {dir, p.label, "semantic"};
                        log_line((dry_run_ ? "WOULD  " : "sem    ") + name + " -> " + p.label + "  " + v.reason);
                        if (dry_run_) return Outcome::Moved;
                    } else if (!dir.empty()) {
                        ReviewItem it;
                        it.label = p.label;
                        it.rel = p.rel;
                        it.confidence = v.confidence;
                        it.tier = "propose";
                        it.source = "semantic";
                        it.reason = v.reason;
                        it.alternatives = alts;
                        return queue(file, key, size, mtime, std::move(it));
                    }
                } else if (v.tier == SemanticVerdict::Tier::Ambiguous) {
                    ReviewItem it;
                    it.tier = "ambiguous";
                    it.source = "semantic";
                    it.reason = v.reason;
                    it.alternatives = alts;
                    it.confidence = v.confidence;
                    if (svc_.ai) {
                        // 4. Ask the model to pick among the real candidates (cached per content + model + profiles).
                        AiRequest req;
                        req.file_name = name;
                        req.excerpt = (ex.meta.empty() ? "" : ex.meta + " | ") + ex.text;
                        if (req.excerpt.size() > cfg_.ai_max_input_chars) req.excerpt.resize(cfg_.ai_max_input_chars);
                        std::vector<int> ids;
                        for (const Candidate& c : v.top) {
                            const SubjectProfile& p = idx.profiles()[c.profile];
                            if (p.decoy) continue;
                            ids.push_back(c.profile);
                            req.candidates.push_back({"c" + std::to_string(ids.size()), p.label, p.year, p.semester,
                                                      p.optional, idx.top_terms(c.profile, 8)});
                        }
                        uint64_t ck = quick_hash(file);
                        const std::string pn = svc_.ai->name();
                        ck = fnv1a(pn.data(), pn.size(), ck);
                        const uint64_t pv = idx.version();
                        ck = fnv1a(&pv, sizeof pv, ck);
                        for (const AiCandidate& c : req.candidates) ck = fnv1a(c.label.data(), c.label.size(), ck);
                        AiAnswer a;
                        const bool cached = svc_.ai_cache && svc_.ai_cache->find(ck, a);
                        if (!cached && !dry_run_) {
                            a = svc_.ai->classify(req);
                            if (svc_.ai_cache) svc_.ai_cache->put(ck, a);
                        }
                        if (!cached && dry_run_) {
                            log_line("WOULD  ask " + pn + " about " + name);
                        } else if (a.ok && !a.candidate_id.empty()) {
                            const int k = std::stoi(a.candidate_id.substr(1)) - 1;
                            const SubjectProfile& p = idx.profiles()[ids[k]];
                            if (!checked_dest(p.rel).empty()) {
                                it.label = p.label;
                                it.rel = p.rel;
                                it.source = "ai";
                                it.confidence = a.confidence;
                                it.reason = "model: " + a.reason + " | semantic: " + v.reason;
                            }
                        } else if (a.ok) {
                            it.reason = "model: none of the candidates (" + a.reason + ") | semantic: " + v.reason;
                        } else {
                            log_line("ai     " + name + ": unusable answer (" + a.error + "); semantic verdict kept");
                        }
                    }
                    return queue(file, key, size, mtime, std::move(it));
                } else if (no_text && !no_academic_evidence(cfg_, d, ext)) {
                    // Academic hints but nothing to read (scan, image): a human decides.
                    ReviewItem it;
                    it.tier = "no-text";
                    it.source = "semantic";
                    it.reason = "academic hints in name/extension but no extractable text  " + why;
                    int best = -1;
                    for (size_t s2 = 0; s2 < d.scores.size(); ++s2)
                        if (!cfg_.subjects[s2].keep && d.scores[s2] > 0 && (best < 0 || d.scores[s2] > d.scores[best]))
                            best = static_cast<int>(s2);
                    if (best >= 0) {
                        it.label = cfg_.subjects[best].code;
                        it.rel = cfg_.subjects[best].dest;
                    }
                    return queue(file, key, size, mtime, std::move(it));
                }
            }
            if (target.dir.empty()) {
                // 5. Not uni material: Desktop category or stay.
                int c = -1;
                if (cfg_.non_academic == NonAcademic::Desktop && cacheable && no_academic_evidence(cfg_, d, ext))
                    c = cat_.categorize(stem, ext);
                if (c >= 0) {
                    const FileKind kind = file_kind(file);
                    if (!kind_agrees(ext, kind)) {
                        log_line("keep   " + name + "  (type mismatch: " + ext + " but content is " + kind_name(kind) + ")");
                        if (!dry_run_) cache_.add(key);
                        return Outcome::Kept;
                    }
                    const Category& cat = cfg_.categories[c];
                    target = {cfg_.desktop / cat.dest, "desktop:" + cat.name, "desktop"};
                    log_line((dry_run_ ? "WOULD  " : "file   ") + name + " -> " + target.label + " (" +
                             path_utf8(cat.dest) + ")");
                    if (dry_run_) return Outcome::Filed;
                } else {
                    const std::string decoy = d.subject < 0 ? "" : "  (" + cfg_.subjects[d.subject].code + ")";
                    log_line("keep   " + name + decoy + "  " + why);
                    if (!dry_run_ && cacheable) cache_.add(key);
                    return Outcome::Kept;
                }
            }
        }
    }

    std::error_code ec;
    const fs::path dst = move_file(file, target, ec);
    if (!dst.empty()) {
        pending_moves_.erase(key);
        if (ec) log_line("warn   " + name + ": moved to " + path_utf8(dst) + " but verification failed");
        else log_line("moved  " + name + " -> " + path_utf8(dst));
        return target.kind == "desktop" ? Outcome::Filed : Outcome::Moved;
    }
    if (ec.value() == ERROR_SHARING_VIOLATION || ec.value() == ERROR_ACCESS_DENIED ||
        ec.value() == ERROR_LOCK_VIOLATION) {
        if (pending_moves_.emplace(key, target).second) log_line("busy   " + name + " (will retry)");
        return Outcome::Retry;
    }
    pending_moves_.erase(key);
    if (ec.value() == ERROR_FILE_NOT_FOUND || ec.value() == ERROR_PATH_NOT_FOUND) {
        // Only "gone" if the source itself vanished (not e.g. an uncreatable destination).
        if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) {
            const DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) {
                log_line("gone   " + name);
                return Outcome::Skipped;
            }
        }
    }
    log_line("error  " + name + ": " + ec.message());
    return Outcome::Error;
}

}  // namespace fsolve
