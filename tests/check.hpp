#pragma once
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <process.h>
#include <string>
#include <string_view>
#include <vector>

namespace tst {
struct Case { const char* name; void (*fn)(); };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, void (*f)()) { registry().push_back({n, f}); } };

// A fresh, empty directory under %TEMP%, deleted when the test ends.
struct TempDir {
    std::filesystem::path path;
    explicit TempDir(const char* tag) {
        static int counter = 0;
        path = std::filesystem::temp_directory_path() /
               ("fsolve_" + std::string(tag) + "_" + std::to_string(_getpid()) + "_" +
                std::to_string(++counter));
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~TempDir() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};

inline void write_file(const std::filesystem::path& p, std::string_view bytes) {
    std::ofstream out(p, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
inline std::string read_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
}  // namespace tst

#define TEST(name)                                  \
    static void name();                             \
    static tst::Reg reg_##name(#name, name);        \
    static void name()

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            ++tst::failures();                                               \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                               \
    do {                                                                             \
        const auto _a = (a);                                                         \
        const auto _b = (b);                                                         \
        if (!(_a == _b)) {                                                           \
            std::printf("  FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b);     \
            ++tst::failures();                                                       \
        }                                                                            \
    } while (0)
