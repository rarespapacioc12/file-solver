#include "config.hpp"
#include "fold.hpp"
#include "log.hpp"
#include "seen_cache.hpp"
#include "sorter.hpp"
#include "watcher.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include <iterator>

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

struct Args {
    bool once = false, dry_run = false, rescan = false, install = false, uninstall = false, autostart = false;
    bool bad = false;
    fs::path config;
};

Args parse_args() {
    Args a;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view s = argv[i];
        if (s == L"--once") a.once = true;
        else if (s == L"--dry-run") a.dry_run = a.once = true;
        else if (s == L"--rescan") a.rescan = true;
        else if (s == L"--install") a.install = true;
        else if (s == L"--uninstall") a.uninstall = true;
        else if (s == L"--autostart") a.autostart = true;
        else if (s == L"--config" && i + 1 < argc) a.config = argv[++i];
        else a.bad = true;
    }
    LocalFree(argv);
    return a;
}

}  // namespace

int main() {
#if FSOLVE_CONSOLE
    SetConsoleOutputCP(CP_UTF8);
#endif
    const Args args = parse_args();
    if (args.bad || (args.install && args.uninstall)) {
        std::fprintf(stderr,
                     "usage: filesolver [--once] [--dry-run] [--rescan] [--config FILE] [--install | --uninstall]\n"
                     "  (no flags)   watch Downloads and sort new files (use filesolverw.exe for no window)\n"
                     "  --once       sort what is in Downloads now, then exit\n"
                     "  --dry-run    like --once, but only print what would be moved\n"
                     "  --rescan     forget files already judged as not uni material\n"
                     "  --install    start filesolverw.exe (next to this exe) at login\n"
                     "  --uninstall  remove the login entry\n");
        return 64;
    }
    if (args.install || args.uninstall) {
        const bool ok = set_autostart(args.install);
        std::printf("%s %s\n", args.install ? "autostart install" : "autostart removal", ok ? "ok" : "FAILED");
        return ok ? 0 : 1;
    }

    enter_background_mode();
    const fs::path data = known_folder(FOLDERID_LocalAppData) / L"FileSolver";
    std::error_code ec;
    fs::create_directories(data, ec);
    log_init(data / L"filesolver.log", FSOLVE_CONSOLE != 0);

    const fs::path cfg_path = args.config.empty() ? exe_dir() / L"subjects.cfg" : args.config;
    std::string cfg_text;
    Config cfg;
    try {
        cfg_text = read_text_file(cfg_path);
        cfg = parse_config(cfg_text);
    } catch (const std::exception& e) {
        log_line("config error (" + path_utf8(cfg_path) + "): " + e.what());
        return 2;
    }
    if (cfg.downloads.empty()) cfg.downloads = known_folder(FOLDERID_Downloads);

    const fs::path seen_file = data / L"seen.txt";
    if (args.rescan) fs::remove(seen_file, ec);
    SeenCache cache(seen_file, fnv1a(cfg_text.data(), cfg_text.size()) ^ kCacheVersion);
    Sorter sorter(cfg, cache, args.dry_run);

    if (args.once) {
        log_line(std::string(args.dry_run ? "dry run" : "sorting") + " " + path_utf8(cfg.downloads));
        log_line("done: " + describe(sort_existing(cfg.downloads, sorter, nullptr)));
        return 0;
    }

    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\FileSolver.Watcher");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // already running
    if (args.autostart) Sleep(kAutostartDelayMs);           // let login settle first
    log_line("watching " + path_utf8(cfg.downloads));
    watch_downloads(cfg.downloads, sorter);
    CloseHandle(mutex);
    return 1;
}
