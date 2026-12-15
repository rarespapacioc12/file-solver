#include "seen_cache.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace fsolve {

uint64_t fnv1a(const void* data, size_t len, uint64_t h) {
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

uint64_t SeenCache::key_for(std::wstring_view name, uint64_t size, uint64_t mtime) {
    uint64_t h = fnv1a(name.data(), name.size() * sizeof(wchar_t));
    h = fnv1a(&size, sizeof size, h);
    return fnv1a(&mtime, sizeof mtime, h);
}

SeenCache::SeenCache(std::filesystem::path file, uint64_t fingerprint) : file_(std::move(file)) {
    char header[48];
    std::snprintf(header, sizeof header, "fsolve-seen v1 %016llx", static_cast<unsigned long long>(fingerprint));
    {
        std::ifstream in(file_);
        std::string line;
        if (in && std::getline(in, line) && line == header) {
            while (std::getline(in, line))
                if (!line.empty()) keys_.insert(std::strtoull(line.c_str(), nullptr, 16));
            return;
        }
    }
    std::ofstream out(file_, std::ios::trunc);
    out << header << '\n';
}

void SeenCache::add(uint64_t key) {
    if (!keys_.insert(key).second) return;
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx\n", static_cast<unsigned long long>(key));
    std::ofstream(file_, std::ios::app) << buf;
}

}  // namespace fsolve
