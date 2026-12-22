#include "tsv.hpp"
#include "seen_cache.hpp"
#include <windows.h>
#include <charconv>
#include <ctime>
#include <fstream>

namespace fsolve {

std::string tsv_escape(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '\t': o += "\\t"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\\': o += "\\\\"; break;
            default: o.push_back(c);
        }
    }
    return o;
}

std::string tsv_unescape(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) { o.push_back(s[i]); continue; }
        const char n = s[++i];
        o.push_back(n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n);
    }
    return o;
}

std::string tsv_join(const std::vector<std::string>& f) {
    std::string line;
    for (size_t i = 0; i < f.size(); ++i) {
        if (i) line.push_back('\t');
        line += tsv_escape(f[i]);
    }
    return line;
}

std::vector<std::string> tsv_split(std::string_view line) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t tab = line.find('\t', start);
        out.push_back(tsv_unescape(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start)));
        if (tab == std::string_view::npos) break;
        start = tab + 1;
    }
    return out;
}

bool tsv_append(const std::filesystem::path& file, const std::vector<std::string>& fields) {
    FILE* f = _wfopen(file.c_str(), L"ab");
    if (!f) return false;
    const std::string line = tsv_join(fields) + "\n";
    const bool ok = std::fwrite(line.data(), 1, line.size(), f) == line.size();
    std::fflush(f);
    std::fclose(f);
    return ok;
}

std::vector<std::vector<std::string>> tsv_read(const std::filesystem::path& file) {
    std::vector<std::vector<std::string>> rows;
    std::ifstream in(file, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        rows.push_back(tsv_split(line));
    }
    return rows;
}

bool tsv_rewrite(const std::filesystem::path& file, const std::vector<std::vector<std::string>>& rows) {
    std::filesystem::path tmp = file;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        for (const auto& r : rows) out << tsv_join(r) << '\n';
        if (!out) return false;
    }
    return MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

std::string new_record_id(std::string_view salt) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    static unsigned counter = 0;
    uint64_t h = fnv1a(salt.data(), salt.size());
    h = fnv1a(&t.QuadPart, sizeof t.QuadPart, h);
    const DWORD pid = GetCurrentProcessId();
    h = fnv1a(&pid, sizeof pid, h);
    ++counter;
    h = fnv1a(&counter, sizeof counter, h);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%08x", static_cast<unsigned>(h ^ (h >> 32)));
    return buf;
}

std::string now_stamp() {
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);
    return stamp;
}

int64_t parse_i64(std::string_view s, int64_t fallback) {
    int64_t v = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    return ec == std::errc{} && p == s.data() + s.size() ? v : fallback;
}

}  // namespace fsolve
