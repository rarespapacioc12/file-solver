#include "sorter.hpp"
#include "fold.hpp"
#include "log.hpp"
#include "mover.hpp"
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

Sorter::Sorter(const Config& cfg, SeenCache& cache, bool dry_run)
    : cfg_(cfg), clf_(cfg), cache_(cache), dry_run_(dry_run) {
    xopt_.pdftotext = cfg.pdftotext;
}

Outcome Sorter::handle(const fs::path& file) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &fa)) return Outcome::Skipped;
    if (fa.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM |
                               FILE_ATTRIBUTE_TEMPORARY))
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
    int subject;
    if (auto it = pending_moves_.find(key); it != pending_moves_.end()) {
        subject = it->second;
    } else {
        const Extracted ex = extract_text(file, ext, xopt_);
        const Decision d = clf_.classify(fold(path_utf8(file.stem())), ext, ex.text);
        const std::string why = describe(cfg_, d);
        if (d.subject < 0 || cfg_.subjects[d.subject].keep) {
            const std::string decoy = d.subject < 0 ? "" : "  (" + cfg_.subjects[d.subject].code + ")";
            log_line("keep   " + name + decoy + "  " + why);
            if (!dry_run_ && ex.status != ExtractStatus::Failed) cache_.add(key);
            return Outcome::Kept;
        }
        subject = d.subject;
        log_line((dry_run_ ? "WOULD  " : "match  ") + name + " -> " + cfg_.subjects[subject].code + "  " + why);
        if (dry_run_) return Outcome::Moved;
    }

    std::error_code ec;
    const fs::path dst = move_into(file, cfg_.root / cfg_.subjects[subject].dest, ec);
    if (!ec) {
        pending_moves_.erase(key);
        log_line("moved  " + name + " -> " + path_utf8(dst));
        return Outcome::Moved;
    }
    if (ec.value() == ERROR_SHARING_VIOLATION || ec.value() == ERROR_ACCESS_DENIED ||
        ec.value() == ERROR_LOCK_VIOLATION) {
        if (pending_moves_.emplace(key, subject).second) log_line("busy   " + name + " (will retry)");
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
