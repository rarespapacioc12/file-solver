#pragma once
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <unordered_set>

namespace fsolve {

uint64_t fnv1a(const void* data, size_t len, uint64_t h = 14695981039346656037ull);

// Persistent set of files already judged "not uni material", so they are never
// re-read. The first line stores a fingerprint (of the config); a different
// fingerprint starts an empty cache, so editing subjects.cfg re-checks everything.
class SeenCache {
public:
    SeenCache(std::filesystem::path file, uint64_t fingerprint);
    bool contains(uint64_t key) const { return keys_.count(key) != 0; }
    void add(uint64_t key);
    static uint64_t key_for(std::wstring_view name, uint64_t size, uint64_t mtime);

private:
    std::filesystem::path file_;
    std::unordered_set<uint64_t> keys_;
};

}  // namespace fsolve
