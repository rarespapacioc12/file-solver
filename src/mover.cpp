#include "mover.hpp"
#include <windows.h>

namespace fs = std::filesystem;

namespace fsolve {

fs::path candidate_name(const fs::path& filename, int attempt) {
    if (attempt == 0) return filename;
    fs::path name = filename.stem();
    name += L" (" + std::to_wstring(attempt) + L")";
    name += filename.extension();
    return name;
}

fs::path move_into(const fs::path& src, const fs::path& dir, std::error_code& ec) {
    return move_into_named(src, dir, src.filename(), ec);
}

fs::path move_into_named(const fs::path& src, const fs::path& dir, const fs::path& name, std::error_code& ec) {
    ec.clear();
    fs::create_directories(dir, ec);
    if (ec) return {};
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const fs::path dst = dir / candidate_name(name, attempt);
        // Same volume (Downloads and the uni folder) -> instant rename. No
        // MOVEFILE_COPY_ALLOWED: a cross-volume copy could leave the source
        // behind and cause repeated duplicate copies; instead it fails with
        // ERROR_NOT_SAME_DEVICE, which is safe.
        if (MoveFileExW(src.c_str(), dst.c_str(), 0)) return dst;
        const DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS && err != ERROR_FILE_EXISTS) {
            ec.assign(static_cast<int>(err), std::system_category());
            return {};
        }
    }
    ec = std::make_error_code(std::errc::file_exists);
    return {};
}

}  // namespace fsolve
