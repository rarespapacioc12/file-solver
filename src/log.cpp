#include "log.hpp"
#include <cstdio>
#include <ctime>

namespace fs = std::filesystem;

namespace fsolve {
namespace {
FILE* g_file = nullptr;
bool g_echo = false;
fs::path g_path;
constexpr long kMaxLogBytes = 1L << 20;
long g_rotate_at = kMaxLogBytes;  // size that triggers rotation; pushed out after a failed rename
constexpr long kRetryGrowth = 256L << 10;

// Moves a log over 1 MB to "<file>.old" (replacing any previous one).
bool rotate(const fs::path& file) {
    std::error_code ec;
    fs::path old = file;
    old += L".old";
    fs::remove(old, ec);
    fs::rename(file, old, ec);
    return !ec;
}
}  // namespace

void log_init(const fs::path& file, bool echo) {
    log_close();
    g_echo = echo;
    g_path = file;
    g_rotate_at = kMaxLogBytes;
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (!ec && size > static_cast<uintmax_t>(kMaxLogBytes)) rotate(file);
    g_file = _wfopen(file.c_str(), L"ab");
}

void log_line(std::string_view msg) {
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);
    if (g_file) {
        std::fprintf(g_file, "[%s] %.*s\n", stamp, static_cast<int>(msg.size()), msg.data());
        std::fflush(g_file);
        const long pos = std::ftell(g_file);
        if (pos > g_rotate_at) {
            std::fclose(g_file);
            // On failure (another process holds the log) retry after 256 KB more growth.
            g_rotate_at = rotate(g_path) ? kMaxLogBytes : pos + kRetryGrowth;
            g_file = _wfopen(g_path.c_str(), L"ab");
        }
    }
    if (g_echo) {
        std::printf("%.*s\n", static_cast<int>(msg.size()), msg.data());
        std::fflush(stdout);
    }
}

void log_close() {
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
}

}  // namespace fsolve
