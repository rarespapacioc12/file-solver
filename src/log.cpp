#include "log.hpp"
#include <cstdio>
#include <ctime>

namespace fs = std::filesystem;

namespace fsolve {
namespace {
FILE* g_file = nullptr;
bool g_echo = false;
}  // namespace

void log_init(const fs::path& file, bool echo) {
    log_close();
    g_echo = echo;
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (!ec && size > (1u << 20)) {
        fs::path old = file;
        old += L".old";
        fs::remove(old, ec);
        fs::rename(file, old, ec);
    }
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
