#include "watcher.hpp"
#include "fold.hpp"
#include "log.hpp"
#include <windows.h>
#include <algorithm>
#include <unordered_map>

namespace fs = std::filesystem;

namespace fsolve {

void trim_memory() {
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

std::string describe(const SortStats& s) {
    return "moved " + std::to_string(s.moved) + ", desktop " + std::to_string(s.filed) + ", review " + std::to_string(s.queued) + ", kept " + std::to_string(s.kept) + ", skipped " +
           std::to_string(s.skipped) + ", busy " + std::to_string(s.retry) + ", errors " + std::to_string(s.errors);
}

SortStats sort_existing(const fs::path& dir, Sorter& sorter, std::vector<fs::path>* retry) {
    std::vector<fs::path> files;  // snapshot first: we move files out while iterating
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
        files.push_back(it->path());
    SortStats st;
    if (ec) {
        log_line("cannot list " + path_utf8(dir) + ": " + ec.message());
        ++st.errors;
    }
    for (const auto& f : files) {
        switch (sorter.handle(f)) {
            case Outcome::Moved: ++st.moved; break;
            case Outcome::Filed: ++st.filed; break;
            case Outcome::Queued: ++st.queued; break;
            case Outcome::Kept: ++st.kept; break;
            case Outcome::Skipped: ++st.skipped; break;
            case Outcome::Retry: ++st.retry; if (retry) retry->push_back(f); break;
            case Outcome::Error: ++st.errors; break;
        }
    }
    return st;
}

bool watch_downloads(const fs::path& dir, Sorter& sorter, unsigned quiet_ms) {
    HANDLE h = CreateFileW(dir.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        log_line("cannot open " + path_utf8(dir) + " for watching");
        return false;
    }
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) {
        log_line("CreateEvent failed");
        CloseHandle(h);
        return false;
    }
    alignas(8) static BYTE buf[32 * 1024];
    const DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    auto arm = [&] {
        ResetEvent(ov.hEvent);
        return ReadDirectoryChangesW(h, buf, sizeof buf, FALSE, filter, nullptr, &ov, nullptr) != 0;
    };

    struct Pending { ULONGLONG due = 0; int attempts = 0; };
    std::unordered_map<std::wstring, Pending> pending;
    auto touch = [&](std::wstring name) { pending[std::move(name)].due = GetTickCount64() + quiet_ms; };
    constexpr int kMaxAttempts = 40;
    constexpr ULONGLONG kMaxBackoffMs = 5 * 60 * 1000;

    if (!arm()) {
        log_line("ReadDirectoryChangesW failed");
        CloseHandle(ov.hEvent);
        CloseHandle(h);
        return false;
    }
    // Armed first, then scan: nothing that arrives during the scan is missed.
    std::vector<fs::path> busy;
    log_line("startup scan: " + describe(sort_existing(dir, sorter, &busy)));
    for (const auto& p : busy) touch(p.filename().wstring());
    trim_memory();

    for (;;) {
        DWORD wait = INFINITE;
        if (!pending.empty()) {
            const ULONGLONG now = GetTickCount64();
            ULONGLONG next = ~0ull;
            for (const auto& [name, p] : pending) next = std::min(next, p.due);
            wait = next <= now ? 0 : static_cast<DWORD>(std::min<ULONGLONG>(next - now, kMaxBackoffMs));
        }
        const DWORD wr = WaitForSingleObject(ov.hEvent, wait);
        if (wr == WAIT_FAILED) {
            log_line("wait failed; exiting");
            break;
        }
        if (wr == WAIT_OBJECT_0) {
            DWORD bytes = 0;
            if (GetOverlappedResult(h, &ov, &bytes, FALSE) && bytes > 0) {
                auto* p = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buf);
                for (;;) {
                    std::wstring name(p->FileName, p->FileNameLength / sizeof(WCHAR));
                    switch (p->Action) {
                        case FILE_ACTION_ADDED:
                        case FILE_ACTION_MODIFIED:
                        case FILE_ACTION_RENAMED_NEW_NAME: touch(std::move(name)); break;
                        default: pending.erase(name); break;  // removed / renamed away
                    }
                    if (p->NextEntryOffset == 0) break;
                    p = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<BYTE*>(p) + p->NextEntryOffset);
                }
            } else {
                // Notification buffer overflowed: look at everything once.
                std::error_code ec;
                for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
                    touch(it->path().filename().wstring());
            }
            if (!arm()) {
                log_line("lost the directory watch; exiting");
                break;
            }
        }

        const ULONGLONG now = GetTickCount64();
        bool worked = false;
        for (auto it = pending.begin(); it != pending.end();) {
            if (it->second.due > now) { ++it; continue; }
            worked = true;
            const Outcome o = sorter.handle(dir / it->first);
            if (o == Outcome::Retry && ++it->second.attempts < kMaxAttempts) {
                const ULONGLONG backoff = static_cast<ULONGLONG>(quiet_ms) << std::min(it->second.attempts, 7);
                it->second.due = now + std::min(backoff, kMaxBackoffMs);
                ++it;
            } else {
                it = pending.erase(it);
            }
        }
        if (worked && pending.empty()) trim_memory();
    }
    CloseHandle(ov.hEvent);
    CloseHandle(h);
    return false;
}

}  // namespace fsolve
