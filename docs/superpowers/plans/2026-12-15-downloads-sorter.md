# FileSolver (Downloads → Uni Subject Sorter) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A tiny native Windows background app that watches `C:\Users\papac\Downloads`, reads each new file, decides which university subject it belongs to (AF, PS, PF, DAW, SABD, SO) and moves it into `C:\Users\papac\OneDrive\Desktop\uni\facultate\AN 2\Semestrul 1\<SUBJECT>`. Files that are not uni material stay in Downloads.

**Architecture:** A C++20 static library (`fsolve_core`) holds all logic and is linked into three executables: `filesolver.exe` (console: `--once`, `--dry-run`, `--install`), `filesolverw.exe` (windowless background watcher, started at login) and `filesolver_tests.exe`. The pipeline per file is **extract → fold → score → move**:
- **extract:** take text from the first pages or first 64 KB only. PDFs go through `pdftotext`; docx, pptx, xlsx and zip go through miniz; source and text files are read directly; legacy doc and ppt files get a string scan.
- **fold:** lowercase the text, remove Romanian diacritics and collapse whitespace.
- **score:** run a single Aho-Corasick pass against weighted keywords from `subjects.cfg`.
- **move:** call `MoveFileExW`, which never overwrites an existing file.

**Performance measures (the "don't slow my PC" requirement):**
1. **No polling.** `ReadDirectoryChangesW` (overlapped) blocks with 0% CPU until Downloads changes. Retries use timed waits with exponential backoff instead of a fixed tick.
2. **Background mode.** The process runs with `PROCESS_MODE_BACKGROUND_BEGIN` (lowest CPU, I/O and memory priority) and Windows 11 EcoQoS ("efficiency mode").
3. **Contained helper processes.** `pdftotext` runs at `IDLE_PRIORITY_CLASS` inside a Job Object with a 512 MB memory cap, a timeout and kill-on-close. It reads only the first 3 pages, and its output pipe is cut at 128 KB.
4. **One-pass matching.** All keywords are compiled into one Aho-Corasick DFA over a compressed alphabet: 16-bit states and roughly 40 symbol classes, so the table is under 200 KB and fits in L2 cache. Every file gets one linear pass. Each keyword counts at most 3 times.
5. **Bounded reads.** At most 64 KB of folded text is kept per file and at most 4 MB is scanned for binaries. Archives over 32 MB are classified by name only. Reads use `FILE_FLAG_SEQUENTIAL_SCAN` and full sharing, so the app never blocks the browser.
6. **Seen cache.** Files already judged "not uni" are recorded in a seen-cache (FNV-1a hash of name, size and mtime). They are never re-read after a restart. Changing `subjects.cfg` invalidates the cache automatically.
7. **Decision memo.** When a file can't be moved yet (for example, open in a PDF viewer), the subject decision is remembered, so retries don't re-run `pdftotext`.
8. **Low idle memory.** The working set is trimmed after each batch, so the app sits at about 1–2 MB while idle.
9. **Startup delay.** At login the app waits 30 s before its first scan so it doesn't compete with boot.
10. **Lean binary.** The build uses `-O2 -march=native`, LTO, `--gc-sections`, static linking (no DLLs to load) and stripped symbols.

**Tech Stack:** C++20, MinGW-w64 g++ 15.2 (`C:\mingw64\bin`), CMake + Ninja, Win32 API, miniz 3.0.2 (vendored, MIT), Poppler `pdftotext` (already installed through MiKTeX). Tests use a tiny self-made harness run by CTest; no test framework is needed.

**Conventions used throughout:**
- Project root: `C:\Users\papac\OneDrive\Desktop\Proiecte personale\file solver` (all paths below are relative to it).
- Run all commands from the project root in PowerShell.
- Build and test commands (used in every task):
  - Configure (once, and again after editing `CMakeLists.txt`; CMake usually re-runs automatically): `cmake -S . -B build -G Ninja`
  - Build: `cmake --build build`
  - Test: `.\build\filesolver_tests.exe` (all) or `.\build\filesolver_tests.exe <name-substring>` (filtered)
- Namespace: `fsolve`. Test helpers live in namespace `tst`.

---

## File Structure

| File | Responsibility |
|---|---|
| `CMakeLists.txt` | Build: `miniz`, `fsolve_core`, `filesolver`, `filesolverw`, `filesolver_tests`, install rules |
| `.gitignore` | Ignore `build/` |
| `third_party/miniz/miniz.{c,h}` | Vendored zip/deflate reader |
| `config/subjects.cfg` | Subjects, destination folders, weighted keywords, thresholds (user-tunable, no recompile) |
| `src/fold.{hpp,cpp}` | Text normalization (lowercase, strip diacritics, collapse whitespace) + UTF-8 ⇄ path helpers |
| `src/matcher.{hpp,cpp}` | Aho-Corasick multi-pattern matcher with word-boundary + prefix rules |
| `src/config.{hpp,cpp}` | Parse `subjects.cfg` into `Config` |
| `src/classifier.{hpp,cpp}` | Score a file (name, extension, text) against subjects → `Decision` |
| `src/process.{hpp,cpp}` | Run a child process (idle priority, job-limited, timeout, capped stdout) |
| `src/extract.{hpp,cpp}` | Get folded text from pdf / office / zip / plain / legacy binary files |
| `src/mover.{hpp,cpp}` | Move a file into a folder without overwriting (`x (1).pdf` naming) |
| `src/seen_cache.{hpp,cpp}` | Persistent set of "already judged, keep in Downloads" files + FNV-1a |
| `src/log.{hpp,cpp}` | Timestamped log file (rotates at 1 MB), optional console echo |
| `src/sorter.{hpp,cpp}` | Handle one file end-to-end: filters, cache, extract, classify, move |
| `src/watcher.{hpp,cpp}` | Initial scan + `ReadDirectoryChangesW` loop with quiet-period debounce/backoff |
| `src/main.cpp` | CLI args, background priority, config/cache/log setup, autostart registry key |
| `tests/check.hpp`, `tests/test_main.cpp` | Minimal test harness |
| `tests/test_*.cpp` | One test file per module, plus `test_golden.cpp` (real-material snippets vs shipped config) |

---

### Task 1: Project scaffold, test harness, text folding

**Files:**
- Create: `.gitignore`, `CMakeLists.txt`, `third_party/miniz/miniz.c`, `third_party/miniz/miniz.h`
- Create: `tests/check.hpp`, `tests/test_main.cpp`, `tests/test_fold.cpp`
- Create: `src/fold.hpp`, `src/fold.cpp`

- [ ] **Step 1: Initialize git and ignore the build folder**

```powershell
git init
Set-Content -Encoding utf8 .gitignore "build/`n"
```

- [ ] **Step 2: Vendor miniz 3.0.2**

```powershell
New-Item -ItemType Directory -Force third_party\miniz, "$env:TEMP\miniz-dl" | Out-Null
curl.exe -L -o "$env:TEMP\miniz-dl\miniz.zip" https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
tar -tf "$env:TEMP\miniz-dl\miniz.zip"
tar -xf "$env:TEMP\miniz-dl\miniz.zip" -C third_party\miniz miniz.c miniz.h LICENSE
Get-ChildItem third_party\miniz
```
Expected: the listing contains `miniz.c`, `miniz.h` (if `LICENSE` is not in the listing, drop it from the `tar -xf` command). `third_party\miniz` ends up containing `miniz.c` and `miniz.h`.

- [ ] **Step 3: Write `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.20)
project(FileSolver LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Speed and size: tuned for this CPU, whole-program optimization,
# dead code stripped, fully static so there are no DLLs to load.
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
add_compile_options(-O2 -march=native -ffunction-sections -fdata-sections)
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
add_link_options(-static -s -Wl,--gc-sections)

add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)

set(FSOLVE_SOURCES
  src/fold.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
)

add_library(fsolve_core STATIC ${FSOLVE_SOURCES})
target_include_directories(fsolve_core PUBLIC src)
target_compile_options(fsolve_core PRIVATE -Wall -Wextra)
target_link_libraries(fsolve_core PUBLIC miniz shell32 ole32 advapi32 uuid)

enable_testing()
add_executable(filesolver_tests ${FSOLVE_TESTS})
target_include_directories(filesolver_tests PRIVATE tests)
target_compile_definitions(filesolver_tests PRIVATE FSOLVE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(filesolver_tests PRIVATE fsolve_core)
add_test(NAME unit COMMAND filesolver_tests)
```

- [ ] **Step 4: Write the test harness `tests/check.hpp`**

```cpp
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
```

- [ ] **Step 5: Write `tests/test_main.cpp`**

```cpp
#include "check.hpp"
#include <cstring>
#include <exception>

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : "";
    int run = 0;
    for (const auto& c : tst::registry()) {
        if (*filter && !std::strstr(c.name, filter)) continue;
        const int before = tst::failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            std::printf("  FAIL %s: exception: %s\n", c.name, e.what());
            ++tst::failures();
        }
        std::printf("%s %s\n", tst::failures() == before ? "ok  " : "FAIL", c.name);
        ++run;
    }
    std::printf("\n%d tests, %d failed checks\n", run, tst::failures());
    return (tst::failures() == 0 && run > 0) ? 0 : 1;
}
```

- [ ] **Step 6: Write the failing fold tests `tests/test_fold.cpp`**

```cpp
#include "check.hpp"
#include "fold.hpp"

using fsolve::fold;
using fsolve::fold_append;

TEST(fold_lowercases_and_strips_romanian_diacritics) {
    CHECK_EQ(fold("Probabilități și Statistică"), std::string("probabilitati si statistica"));
}

TEST(fold_handles_cedilla_variants) {
    CHECK_EQ(fold("Şi Ţară"), std::string("si tara"));
}

TEST(fold_collapses_whitespace_and_separators) {
    CHECK_EQ(fold("  Dezvoltarea\r\n\tAplicațiilor-Web_utilizând "),
             std::string("dezvoltarea aplicatiilor web utilizand "));
}

TEST(fold_replaces_other_unicode_with_space) {
    CHECK_EQ(fold("fork() → exec ✓"), std::string("fork() exec "));
}

TEST(fold_append_respects_limit) {
    std::string out = "ab";
    fold_append(" CDEF", out, 5);
    CHECK_EQ(out, std::string("ab cd"));
}

TEST(fold_survives_invalid_utf8) {
    CHECK_EQ(fold(std::string("a\xFF" "b\xC3")), std::string("a b "));
}

TEST(path_utf8_round_trips) {
    const std::string s = "C:\\uni\\Probabilități";
    CHECK_EQ(fsolve::path_utf8(fsolve::utf8_path(s)), s);
}
```

- [ ] **Step 7: Run to verify it fails**

Run: `cmake -S . -B build -G Ninja; cmake --build build`
Expected: FAIL. The compile error says `fold.hpp: No such file or directory`, or CMake reports that `src/fold.cpp` is missing.

- [ ] **Step 8: Write `src/fold.hpp`**

```cpp
#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace fsolve {

// Normalizes UTF-8 text for keyword matching and appends it to `out`, never
// letting `out` grow past `max_out` bytes:
//  - ASCII letters are lowercased; '-' and '_' become spaces;
//  - Romanian letters (ă â î ș ț, also the cedilla forms ş ţ) become a a i s t;
//  - every other non-ASCII code point and every control char becomes a space;
//  - runs of spaces collapse to one, and leading spaces of `out` are dropped.
void fold_append(std::string_view utf8, std::string& out, size_t max_out);

inline std::string fold(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    fold_append(utf8, out, static_cast<size_t>(-1));
    return out;
}

inline std::string path_utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

inline std::filesystem::path utf8_path(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

}  // namespace fsolve
```

- [ ] **Step 9: Write `src/fold.cpp`**

```cpp
#include "fold.hpp"

namespace fsolve {
namespace {

char fold_cp(char32_t cp) {
    if (cp < 0x80) {
        const char c = static_cast<char>(cp);
        if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
        if (c == '-' || c == '_' || cp < 0x20 || cp == 0x7F) return ' ';
        return c;
    }
    switch (cp) {
        case 0x0102: case 0x0103: case 0x00C2: case 0x00E2: return 'a';  // Ă ă Â â
        case 0x00CE: case 0x00EE: return 'i';                            // Î î
        case 0x0218: case 0x0219: case 0x015E: case 0x015F: return 's';  // Ș ș Ş ş
        case 0x021A: case 0x021B: case 0x0162: case 0x0163: return 't';  // Ț ț Ţ ţ
        default: return ' ';
    }
}

}  // namespace

void fold_append(std::string_view s, std::string& out, size_t max_out) {
    const size_t n = s.size();
    size_t i = 0;
    char prev = out.empty() ? ' ' : out.back();
    while (i < n && out.size() < max_out) {
        const auto b0 = static_cast<unsigned char>(s[i]);
        char32_t cp;
        size_t len;
        auto cont = [&](size_t k) { return static_cast<char32_t>(static_cast<unsigned char>(s[i + k]) & 0x3F); };
        if (b0 < 0x80) {
            cp = b0; len = 1;
        } else if ((b0 >> 5) == 0x6 && i + 1 < n) {
            cp = (static_cast<char32_t>(b0 & 0x1F) << 6) | cont(1); len = 2;
        } else if ((b0 >> 4) == 0xE && i + 2 < n) {
            cp = (static_cast<char32_t>(b0 & 0x0F) << 12) | (cont(1) << 6) | cont(2); len = 3;
        } else if ((b0 >> 3) == 0x1E && i + 3 < n) {
            cp = (static_cast<char32_t>(b0 & 0x07) << 18) | (cont(1) << 12) | (cont(2) << 6) | cont(3); len = 4;
        } else {
            cp = 0xFFFD; len = 1;  // invalid or truncated sequence
        }
        i += len;
        const char c = fold_cp(cp);
        if (c == ' ' && prev == ' ') continue;
        out.push_back(c);
        prev = c;
    }
}

}  // namespace fsolve
```

- [ ] **Step 10: Run tests to verify they pass**

Run: `cmake -S . -B build -G Ninja; cmake --build build; .\build\filesolver_tests.exe`
Expected: 7 `ok` lines, `7 tests, 0 failed checks`.

- [ ] **Step 11: Commit**

```powershell
git add .gitignore CMakeLists.txt third_party src tests
git commit -m "feat: project scaffold, test harness, text folding"
```

---

### Task 2: Aho-Corasick keyword matcher

**Files:**
- Create: `src/matcher.hpp`, `src/matcher.cpp`, `tests/test_matcher.cpp`
- Modify: `CMakeLists.txt` (source lists)

- [ ] **Step 1: Write the failing tests `tests/test_matcher.cpp`**

```cpp
#include "check.hpp"
#include "matcher.hpp"
#include <map>

using fsolve::Matcher;

static std::map<int, int> count_matches(const Matcher& m, std::string_view text) {
    std::map<int, int> hits;
    m.scan(text, [&](int id) { ++hits[id]; });
    return hits;
}

TEST(matcher_respects_word_boundaries) {
    Matcher m;
    const int prim = m.add("prim", false);
    m.build();
    auto h = count_matches(m, "prim primul reprim prim");
    CHECK_EQ(h[prim], 2);
}

TEST(matcher_prefix_pattern_ignores_right_boundary) {
    Matcher m;
    const int graf = m.add("graf", true);
    m.build();
    auto h = count_matches(m, "grafuri graf paragraf");
    CHECK_EQ(h[graf], 2);
}

TEST(matcher_symbol_edges_skip_boundary_check) {
    Matcher m;
    const int net = m.add(".net", false);
    const int cs = m.add("c#", false);
    m.build();
    auto h = count_matches(m, "asp.net core si c# 12");
    CHECK_EQ(h[net], 1);
    CHECK_EQ(h[cs], 1);
}

TEST(matcher_finds_overlapping_patterns) {
    Matcher m;
    const int a = m.add("flux maxim", false);
    const int b = m.add("maxim", false);
    const int c = m.add("flux", false);
    m.build();
    auto h = count_matches(m, "problema de flux maxim");
    CHECK_EQ(h[a], 1);
    CHECK_EQ(h[b], 1);
    CHECK_EQ(h[c], 1);
}

TEST(matcher_duplicate_patterns_both_fire) {
    Matcher m;
    const int a = m.add("sql", false);
    const int b = m.add("sql", false);
    m.build();
    auto h = count_matches(m, "pl sql");
    CHECK_EQ(h[a], 1);
    CHECK_EQ(h[b], 1);
}

TEST(matcher_ignores_chars_outside_patterns) {
    Matcher m;
    const int fork = m.add("fork", false);
    m.build();
    auto h = count_matches(m, "~~fork()~~ {fork}");
    CHECK_EQ(h[fork], 2);
}

TEST(matcher_with_no_patterns_matches_nothing) {
    Matcher m;
    m.build();
    CHECK(count_matches(m, "anything at all").empty());
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

Replace the two source-list blocks with:
```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `matcher.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/matcher.hpp`**

```cpp
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// Multi-pattern matcher: Aho-Corasick compiled into a dense DFA over a
// compressed alphabet (only the characters used by patterns get their own
// column), with 16-bit states. Text and patterns must already be folded.
//
// A match only counts at word edges: an alphanumeric first/last pattern char
// must not touch [a-z0-9] in the text. A prefix pattern ("graf" added with
// prefix=true) skips the right-edge check, so it also matches "grafuri".
// Call build() once after all add() calls and before scan().
class Matcher {
public:
    int add(std::string_view pattern, bool prefix);
    void build();
    int size() const { return static_cast<int>(pats_.size()); }

    template <class OnMatch>
    void scan(std::string_view text, OnMatch&& on_match) const {
        uint32_t s = 0;
        const size_t n = text.size();
        const uint32_t nc = nclass_;
        for (size_t i = 0; i < n; ++i) {
            s = delta_[s * nc + cls_[static_cast<unsigned char>(text[i])]];
            for (uint32_t k = out_begin_[s], e = out_begin_[s + 1]; k < e; ++k) {
                const uint32_t id = outs_[k];
                const Pat& p = pats_[id];
                const size_t start = i + 1 - p.len;
                if (p.check_left && start > 0 && is_word(text[start - 1])) continue;
                if (p.check_right && i + 1 < n && is_word(text[i + 1])) continue;
                on_match(static_cast<int>(id));
            }
        }
    }

    static bool is_word(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

private:
    struct Pat { uint32_t len; bool check_left; bool check_right; };
    std::vector<std::string> raw_;
    std::vector<Pat> pats_;
    std::array<uint8_t, 256> cls_{};
    uint32_t nclass_ = 1;
    std::vector<uint16_t> delta_;      // nodes * nclass_ transitions
    std::vector<uint32_t> out_begin_;  // CSR offsets into outs_, size nodes + 1
    std::vector<uint32_t> outs_;       // pattern ids ending at each node
};

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/matcher.cpp`**

```cpp
#include "matcher.hpp"
#include <stdexcept>

namespace fsolve {

int Matcher::add(std::string_view pattern, bool prefix) {
    if (pattern.empty()) throw std::invalid_argument("empty pattern");
    raw_.emplace_back(pattern);
    pats_.push_back({static_cast<uint32_t>(pattern.size()), is_word(pattern.front()),
                     !prefix && is_word(pattern.back())});
    return static_cast<int>(pats_.size()) - 1;
}

void Matcher::build() {
    // 1. Alphabet compression: class 0 = any char no pattern uses.
    cls_.fill(0);
    nclass_ = 1;
    for (const auto& s : raw_)
        for (unsigned char c : s)
            if (cls_[c] == 0) cls_[c] = static_cast<uint8_t>(nclass_++);
    const size_t nc = nclass_;

    // 2. Trie.
    std::vector<int32_t> go(nc, -1);
    std::vector<std::vector<uint32_t>> ends(1);
    for (uint32_t p = 0; p < raw_.size(); ++p) {
        size_t v = 0;
        for (unsigned char c : raw_[p]) {
            const size_t slot = v * nc + cls_[c];
            if (go[slot] < 0) {
                go[slot] = static_cast<int32_t>(ends.size());
                ends.emplace_back();
                go.resize(ends.size() * nc, -1);
            }
            v = static_cast<size_t>(go[slot]);
        }
        ends[v].push_back(p);
    }
    const size_t nodes = ends.size();
    if (nodes > 0xFFFF) throw std::length_error("too many keywords for a 16-bit DFA");

    // 3. BFS: failure links, full DFA transitions, merged outputs.
    std::vector<uint32_t> fail(nodes, 0), order;
    order.reserve(nodes);
    for (size_t c = 0; c < nc; ++c) {
        if (go[c] < 0) go[c] = 0;
        else order.push_back(static_cast<uint32_t>(go[c]));
    }
    for (size_t qi = 0; qi < order.size(); ++qi) {
        const uint32_t v = order[qi];
        if (fail[v] != 0)
            ends[v].insert(ends[v].end(), ends[fail[v]].begin(), ends[fail[v]].end());
        for (size_t c = 0; c < nc; ++c) {
            const size_t slot = v * nc + c;
            const int32_t via_fail = go[fail[v] * nc + c];
            if (go[slot] < 0) {
                go[slot] = via_fail;
            } else {
                fail[go[slot]] = static_cast<uint32_t>(via_fail);
                order.push_back(static_cast<uint32_t>(go[slot]));
            }
        }
    }

    // 4. Pack: 16-bit transitions, outputs in CSR layout.
    delta_.resize(go.size());
    for (size_t i = 0; i < go.size(); ++i) delta_[i] = static_cast<uint16_t>(go[i]);
    out_begin_.assign(nodes + 1, 0);
    outs_.clear();
    for (size_t v = 0; v < nodes; ++v) {
        out_begin_[v] = static_cast<uint32_t>(outs_.size());
        outs_.insert(outs_.end(), ends[v].begin(), ends[v].end());
    }
    out_begin_[nodes] = static_cast<uint32_t>(outs_.size());
}

}  // namespace fsolve
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe matcher`
Expected: 7 `ok` lines, `7 tests, 0 failed checks`.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/matcher.hpp src/matcher.cpp tests/test_matcher.cpp
git commit -m "feat: Aho-Corasick keyword matcher with word boundaries"
```

---

### Task 3: Config parser and shipped `subjects.cfg`

**Files:**
- Create: `src/config.hpp`, `src/config.cpp`, `config/subjects.cfg`, `tests/test_config.cpp`
- Modify: `CMakeLists.txt`

**Config format (one directive per line, UTF-8):**
- Global `key = value` lines before the first section: `root`, `downloads`, `pdftotext`, `min_score`, `min_margin`, `ext_weight`.
- `[CODE]` starts a subject. Inside it:
  - `dest = <folder relative to root>`
  - `ext = .a .b` (extensions that alone give `ext_weight` points)
  - `<weight> <pattern>`: matched in the file text; matches in the filename count double.
  - `name <weight> <pattern>`: matched in the filename only.
- A pattern ending in `*` is a prefix pattern. Patterns are folded the same way the text is.

- [ ] **Step 1: Write the failing tests `tests/test_config.cpp`**

```cpp
#include "check.hpp"
#include "config.hpp"
#include <stdexcept>

using fsolve::parse_config;

TEST(config_parses_globals_sections_and_keywords) {
    auto cfg = parse_config(
        "root = C:\\uni\n"
        "min_score = 9\n"
        "min_margin = 2\n"
        "[PF]\n"
        "dest = AN 2\\PF\n"
        "ext = .hs LHS\n"
        "6 Haskell\n"
        "4 functor*\n"
        "name 8 pf\n");
    CHECK(cfg.root == std::filesystem::path(L"C:\\uni"));
    CHECK_EQ(cfg.min_score, 9);
    CHECK(cfg.min_margin == 2.0);
    CHECK_EQ(cfg.subjects.size(), size_t(1));
    const auto& pf = cfg.subjects[0];
    CHECK_EQ(pf.code, std::string("PF"));
    CHECK(pf.dest == std::filesystem::path(L"AN 2\\PF"));
    CHECK(pf.exts == (std::vector<std::string>{".hs", ".lhs"}));
    CHECK_EQ(pf.keywords.size(), size_t(3));
    CHECK_EQ(pf.keywords[0].pattern, std::string("haskell"));
    CHECK_EQ(pf.keywords[0].weight, 6);
    CHECK(!pf.keywords[0].prefix);
    CHECK(pf.keywords[1].prefix);
    CHECK_EQ(pf.keywords[1].pattern, std::string("functor"));
    CHECK(pf.keywords[2].name_only);
    CHECK_EQ(pf.keywords[2].pattern, std::string("pf"));
}

TEST(config_folds_diacritics_and_skips_comments) {
    auto cfg = parse_config("\xEF\xBB\xBF# comment\nroot = x\n\n[PS]\ndest = a\n5 Probabilități\n");
    CHECK_EQ(cfg.subjects[0].keywords[0].pattern, std::string("probabilitati"));
}

TEST(config_reports_line_of_error) {
    bool threw = false;
    try {
        parse_config("root = x\n[A]\ndest = a\nbogus line\n");
    } catch (const std::runtime_error& e) {
        threw = true;
        CHECK(std::string(e.what()).find("line 4") != std::string::npos);
    }
    CHECK(threw);
}

TEST(config_requires_root_and_dest) {
    bool no_root = false, no_dest = false;
    try { parse_config("[A]\ndest = a\n"); } catch (const std::runtime_error&) { no_root = true; }
    try { parse_config("root = x\n[A]\n5 foo\n"); } catch (const std::runtime_error&) { no_dest = true; }
    CHECK(no_root);
    CHECK(no_dest);
}

TEST(config_rejects_keyword_outside_section) {
    bool threw = false;
    try { parse_config("root = x\n5 foo\n"); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
}

TEST(shipped_config_loads) {
    auto cfg = fsolve::load_config(FSOLVE_SOURCE_DIR "/config/subjects.cfg");
    CHECK_EQ(cfg.subjects.size(), size_t(6));
    CHECK(!cfg.root.empty());
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `config.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/config.hpp`**

```cpp
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

struct Keyword {
    std::string pattern;   // folded
    bool prefix = false;   // pattern was written with a trailing '*'
    int weight = 0;
    bool name_only = false;
};

struct Subject {
    std::string code;                 // "AF", "PS", ...
    std::filesystem::path dest;       // relative to Config::root
    std::vector<std::string> exts;    // lowercase, with leading dot
    std::vector<Keyword> keywords;
};

struct Config {
    std::filesystem::path root;
    std::filesystem::path downloads;  // empty = the user's Downloads known folder
    std::filesystem::path pdftotext = L"pdftotext.exe";
    int min_score = 8;
    double min_margin = 1.5;
    int ext_weight = 10;
    std::vector<Subject> subjects;
};

// Throws std::runtime_error ("line N: ...") on malformed input.
Config parse_config(std::string_view text);
std::string read_text_file(const std::filesystem::path& file);  // throws if unreadable
inline Config load_config(const std::filesystem::path& file) { return parse_config(read_text_file(file)); }

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/config.cpp`**

```cpp
#include "config.hpp"
#include "fold.hpp"
#include <cctype>
#include <charconv>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fsolve {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool parse_int(std::string_view s, int& out) {
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && p == s.data() + s.size();
}

}  // namespace

std::string read_text_file(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path_utf8(file));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Config parse_config(std::string_view text) {
    Config cfg;
    Subject* cur = nullptr;
    int lineno = 0;
    size_t pos = text.starts_with("\xEF\xBB\xBF") ? 3 : 0;  // UTF-8 BOM
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        const std::string_view line = trim(text.substr(pos, nl - pos));
        pos = nl + 1;
        ++lineno;
        if (line.empty() || line.front() == '#') continue;
        auto fail = [&](const std::string& msg) {
            throw std::runtime_error("line " + std::to_string(lineno) + ": " + msg);
        };

        if (line.front() == '[') {
            if (line.back() != ']' || line.size() < 3) fail("bad section header");
            cfg.subjects.emplace_back();
            cur = &cfg.subjects.back();
            cur->code = std::string(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(line.front())) || line.starts_with("name ")) {
            if (!cur) fail("keyword outside a [SUBJECT] section");
            Keyword kw;
            std::string_view rest = line;
            if (rest.starts_with("name ")) {
                kw.name_only = true;
                rest = trim(rest.substr(5));
            }
            const size_t sp = rest.find(' ');
            if (sp == std::string_view::npos) fail("expected '<weight> <pattern>'");
            if (!parse_int(rest.substr(0, sp), kw.weight) || kw.weight <= 0) fail("bad weight");
            std::string pat = fold(trim(rest.substr(sp + 1)));
            if (!pat.empty() && pat.back() == '*') {
                kw.prefix = true;
                pat.pop_back();
            }
            pat = std::string(trim(pat));
            if (pat.empty()) fail("empty pattern");
            kw.pattern = std::move(pat);
            cur->keywords.push_back(std::move(kw));
            continue;
        }

        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) fail("expected 'key = value'");
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view val = trim(line.substr(eq + 1));
        if (cur) {
            if (key == "dest") {
                cur->dest = utf8_path(val);
            } else if (key == "ext") {
                std::string_view rest = val;
                while (!rest.empty()) {
                    const size_t sp = rest.find(' ');
                    std::string e(trim(rest.substr(0, sp)));
                    rest = sp == std::string_view::npos ? std::string_view{} : trim(rest.substr(sp + 1));
                    if (e.empty()) continue;
                    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (e.front() != '.') e.insert(e.begin(), '.');
                    cur->exts.push_back(std::move(e));
                }
            } else {
                fail("unknown subject key '" + std::string(key) + "'");
            }
        } else {
            if (key == "root") cfg.root = utf8_path(val);
            else if (key == "downloads") cfg.downloads = utf8_path(val);
            else if (key == "pdftotext") cfg.pdftotext = utf8_path(val);
            else if (key == "min_score") { if (!parse_int(val, cfg.min_score)) fail("bad min_score"); }
            else if (key == "ext_weight") { if (!parse_int(val, cfg.ext_weight)) fail("bad ext_weight"); }
            else if (key == "min_margin") {
                try { cfg.min_margin = std::stod(std::string(val)); } catch (...) { fail("bad min_margin"); }
            } else {
                fail("unknown key '" + std::string(key) + "'");
            }
        }
    }
    if (cfg.root.empty()) throw std::runtime_error("config: 'root' is required");
    for (const auto& s : cfg.subjects)
        if (s.dest.empty()) throw std::runtime_error("config: [" + s.code + "] has no dest");
    return cfg;
}

}  // namespace fsolve
```

- [ ] **Step 6: Write the shipped `config/subjects.cfg`**

```ini
# FileSolver configuration (UTF-8). Edit freely; no recompile needed.
#
# Global keys come before the first [SUBJECT] section.
# Inside a section:
#   dest = folder relative to root (created if missing)
#   ext  = extensions that alone give ext_weight points to this subject
#   <weight> <pattern>        matched in the file's text (filename hits count double)
#   name <weight> <pattern>   matched only in the filename
# A pattern ending in * also matches longer words ("graf*" -> "grafuri").
# Matching ignores case and Romanian diacritics and respects word edges.
# A file moves only if its best score >= min_score AND >= min_margin x the runner-up.

root = C:\Users\papac\OneDrive\Desktop\uni\facultate
# downloads = C:\Users\papac\Downloads     (default: your Downloads folder)
pdftotext = C:\Users\papac\AppData\Local\Programs\MiKTeX\miktex\bin\x64\pdftotext.exe
min_score = 8
min_margin = 1.5
ext_weight = 10

[AF]
dest = AN 2\Semestrul 1\AF
10 algoritmi fundamentali
8 algoritmica grafurilor
3 graf*
2 muchi*
2 varf*
2 noduri
4 dijkstra
4 kruskal
4 bellman
4 ford fulkerson
4 edmonds karp
4 floyd warshall
4 roy floyd
4 tarjan
4 kosaraju
3 bfs
3 dfs
4 sortare topologica
4 tare conex*
4 arbore partial
4 apcm
3 flux maxim
3 drum minim
3 drumuri minime
3 cuplaj*
3 bipartit*
3 eulerian*
3 hamiltonian*
2 lista de adiacenta
2 matrice de adiacenta
2 infoarena
1 recursivitate
name 8 af

[PS]
dest = AN 2\Semestrul 1\PS
ext = .r .rmd
10 probabilitati si statistica
4 probabilitat*
5 variabila aleatoare
5 variabile aleatoare
5 variabilei aleatoare
3 distributi*
3 binomial*
3 poisson
3 geometric*
3 hipergeometric*
2 exponential*
2 normala
4 speranta matematica
3 dispersi*
4 functia de repartitie
3 densitat*
4 legea numerelor mari
4 limita centrala
3 bayes
4 intervalul de incredere
4 intervale de incredere
3 estimator*
3 verosimilitat*
2 esantion*
1 statistic*
3 monte carlo
3 evenimente independente
4 rnorm
4 runif
4 rbinom
4 dbinom
4 pbinom
4 pnorm
4 qnorm
4 dpois
4 rpois
3 set.seed
3 rstudio
name 8 ps

[PF]
dest = AN 2\Semestrul 1\PF
ext = .hs .lhs
10 programare functionala
10 programarea functionala
6 haskell
5 ghci
4 functor*
4 monad*
4 applicative
4 foldr
4 foldl
4 fmap
3 newtype
3 typeclass*
3 deriving
3 putstrln
3 mapm
3 list comprehension*
3 currying
2 pattern matching
2 lambda
name 8 pf
name 6 haskell

[DAW]
dest = AN 2\Semestrul 1\DAW
ext = .cs .cshtml .razor .csproj .sln
10 dezvoltarea aplicatiilor web
6 asp.net
5 entity framework
4 razor
3 mvc
3 controller*
3 dependency injection
2 migrati*
3 dotnet
3 .net
2 c#
2 sql server
3 viewbag
3 viewdata
3 tempdata
4 cshtml
3 dbcontext
3 identityuser
3 nuget
2 linq
2 visual studio
name 8 daw

[SABD]
dest = AN 2\Semestrul 1\SABD
ext = .sql .pks .pkb .pls .plsql
10 sisteme avansate de baze de date
6 pl/sql
6 plsql
5 dbms_output
4 put_line
4 bulk collect
4 forall
4 %rowtype
3 %type
4 create or replace
3 cursor*
3 trigger*
1 exception
2 when others
2 pachet*
4 proceduri stocate
4 procedura stocata
3 oracle
2 sql developer
2 sqlplus
3 colectii
3 varray
3 index by
3 nested table
3 raise_application_error
name 8 sabd
name 6 plsql

[SO]
dest = AN 2\Semestrul 1\SO
ext = .sh
10 sisteme de operare
10 sistemelor de operare
4 fork
4 execve
4 execvp
4 execlp
4 waitpid
4 getpid
4 pthread*
3 mutex*
3 semafor*
3 pipe
4 mmap
4 shm_open
4 unistd
4 apeluri de sistem
4 apel de sistem
4 apelul de sistem
3 syscall*
3 kernel
3 nucleu
4 openbsd
2 posix
2 shell
2 bash
3 deadlock
2 planificare
3 memorie virtuala
3 paginare
3 descriptori de fisier
3 descriptorul de fisier
2 thread*
1 proces*
1 printf
name 8 so
```

- [ ] **Step 7: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe config`
Expected: 6 `ok` lines, `6 tests, 0 failed checks`.

- [ ] **Step 8: Commit**

```powershell
git add CMakeLists.txt src/config.hpp src/config.cpp config/subjects.cfg tests/test_config.cpp
git commit -m "feat: config parser and shipped subject keyword table"
```

---

### Task 4: Classifier

**Files:**
- Create: `src/classifier.hpp`, `src/classifier.cpp`, `tests/test_classifier.cpp`
- Modify: `CMakeLists.txt`

**Scoring rules:**
- Each text keyword adds its `weight` per occurrence in the text, but counts at most 3 times.
- A text keyword found in the filename adds `2 × weight`, once.
- A `name` keyword found in the filename adds its weight, once.
- A matching extension adds `ext_weight`.
- The winner is accepted when `best >= min_score`, `best > second` and `best >= min_margin × second`. Otherwise the result is −1, meaning the file stays in Downloads.

- [ ] **Step 1: Write the failing tests `tests/test_classifier.cpp`**

```cpp
#include "check.hpp"
#include "classifier.hpp"
#include "fold.hpp"

using namespace fsolve;

static const Config& test_cfg() {
    static const Config cfg = parse_config(
        "root = C:\\uni\nmin_score = 8\nmin_margin = 1.5\n"
        "[AF]\ndest = AF\n5 dijkstra\n3 graf*\nname 8 af\n"
        "[PF]\ndest = PF\next = .hs\n6 haskell\n4 functor*\n");
    return cfg;
}

static Decision run(std::string_view name, std::string_view ext, std::string_view text) {
    static const Classifier clf(test_cfg());
    return clf.classify(fold(name), ext, fold(text));
}

TEST(classifier_picks_subject_with_enough_evidence) {
    auto d = run("tema", ".txt", "Algoritmul lui Dijkstra pe grafuri orientate");
    CHECK_EQ(d.subject, 0);
    CHECK_EQ(d.best, 8);
}

TEST(classifier_leaves_weak_evidence_alone) {
    CHECK_EQ(run("x", ".pdf", "un graf simplu").subject, -1);
}

TEST(classifier_caps_repeated_keyword) {
    auto d = run("x", ".txt", "graf graf graf graf graf");
    CHECK_EQ(d.scores[0], 9);
    CHECK_EQ(d.subject, 0);
}

TEST(classifier_uses_extension) {
    auto d = run("tema", ".hs", "");
    CHECK_EQ(d.subject, 1);
    CHECK_EQ(d.scores[1], 10);
}

TEST(classifier_counts_name_keywords) {
    CHECK_EQ(run("af-lab-3", ".pdf", "").subject, 0);
}

TEST(classifier_text_keywords_in_name_count_double) {
    auto d = run("Haskell notes", ".pdf", "");
    CHECK_EQ(d.scores[1], 12);
    CHECK_EQ(d.subject, 1);
}

TEST(classifier_requires_margin_over_runner_up) {
    CHECK_EQ(run("x", ".txt", "dijkstra haskell functor").subject, 1);           // 10 vs 5
    CHECK_EQ(run("x", ".txt", "dijkstra grafuri haskell functor").subject, -1);  // 10 vs 8
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `classifier.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/classifier.hpp`**

```cpp
#pragma once
#include "config.hpp"
#include "matcher.hpp"
#include <string_view>
#include <vector>

namespace fsolve {

struct Decision {
    int subject = -1;         // index into Config::subjects; -1 = not uni material
    int best = 0;
    int second = 0;
    std::vector<int> scores;  // per subject
};

// Holds a reference to `cfg`: the Config must outlive the Classifier.
class Classifier {
public:
    explicit Classifier(const Config& cfg);
    // name: folded file stem; ext: lowercase extension with dot; text: folded content.
    Decision classify(std::string_view name, std::string_view ext, std::string_view text) const;

private:
    struct Hit { int subject; int weight; };
    const Config& cfg_;
    Matcher text_, name_;
    std::vector<Hit> text_hits_, name_hits_;  // indexed by Matcher pattern id
};

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/classifier.cpp`**

```cpp
#include "classifier.hpp"
#include <algorithm>
#include <cstdint>

namespace fsolve {
namespace {
constexpr uint8_t kMaxHitsPerKeyword = 3;
constexpr int kNameMultiplier = 2;
}  // namespace

Classifier::Classifier(const Config& cfg) : cfg_(cfg) {
    for (int s = 0; s < static_cast<int>(cfg.subjects.size()); ++s) {
        for (const Keyword& k : cfg.subjects[s].keywords) {
            if (k.name_only) {
                name_.add(k.pattern, k.prefix);
                name_hits_.push_back({s, k.weight});
            } else {
                text_.add(k.pattern, k.prefix);
                text_hits_.push_back({s, k.weight});
            }
        }
    }
    text_.build();
    name_.build();
}

Decision Classifier::classify(std::string_view name, std::string_view ext, std::string_view text) const {
    Decision d;
    d.scores.assign(cfg_.subjects.size(), 0);

    std::vector<uint8_t> hits(text_hits_.size(), 0);
    text_.scan(text, [&](int id) {
        if (hits[id] < kMaxHitsPerKeyword) {
            ++hits[id];
            d.scores[text_hits_[id].subject] += text_hits_[id].weight;
        }
    });

    std::fill(hits.begin(), hits.end(), 0);
    text_.scan(name, [&](int id) {
        if (!hits[id]) {
            hits[id] = 1;
            d.scores[text_hits_[id].subject] += kNameMultiplier * text_hits_[id].weight;
        }
    });

    std::vector<uint8_t> name_seen(name_hits_.size(), 0);
    name_.scan(name, [&](int id) {
        if (!name_seen[id]) {
            name_seen[id] = 1;
            d.scores[name_hits_[id].subject] += name_hits_[id].weight;
        }
    });

    if (!ext.empty())
        for (size_t s = 0; s < cfg_.subjects.size(); ++s)
            for (const auto& e : cfg_.subjects[s].exts)
                if (e == ext) d.scores[s] += cfg_.ext_weight;

    int best_i = -1;
    for (int s = 0; s < static_cast<int>(d.scores.size()); ++s) {
        const int v = d.scores[s];
        if (v > d.best) {
            d.second = d.best;
            d.best = v;
            best_i = s;
        } else if (v > d.second) {
            d.second = v;
        }
    }
    if (best_i >= 0 && d.best >= cfg_.min_score && d.best > d.second &&
        d.best >= cfg_.min_margin * d.second)
        d.subject = best_i;
    return d;
}

}  // namespace fsolve
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe classifier`
Expected: 7 `ok` lines, `7 tests, 0 failed checks`.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/classifier.hpp src/classifier.cpp tests/test_classifier.cpp
git commit -m "feat: weighted keyword classifier with score and margin thresholds"
```

---

### Task 5: Golden tests (real material vs shipped config)

These tests take snippets of the actual course material (`Curs_5.pdf`, `lab11.pdf`, `model-so.pdf`) and similar text, and check that the shipped `subjects.cfg` sorts them correctly while leaving non-uni files alone. If a test fails, change keyword weights in `config/subjects.cfg`, not the test.

**Files:**
- Create: `tests/test_golden.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the tests `tests/test_golden.cpp`**

```cpp
#include "check.hpp"
#include "classifier.hpp"
#include "fold.hpp"

using namespace fsolve;

static std::string verdict(std::string_view name, std::string_view ext, std::string_view text) {
    static const Config cfg = load_config(FSOLVE_SOURCE_DIR "/config/subjects.cfg");
    static const Classifier clf(cfg);
    const Decision d = clf.classify(fold(name), ext, fold(text));
    return d.subject < 0 ? "-" : cfg.subjects[d.subject].code;
}

TEST(golden_daw_course_pdf) {
    CHECK_EQ(verdict("Curs_5", ".pdf",
                     "1\n\nDezvoltarea Aplicațiilor Web utilizând ASP.NET Core MVC\nCurs 5\n\nCuprins\n"
                     "Model (Stratul business – prelucrarea datelor) ....... 2\n"
                     "Entity Framework Core ....... 3\nInstalare Entity Framework Core ....... 4\n"),
             std::string("DAW"));
}

TEST(golden_pf_haskell_lab) {
    CHECK_EQ(verdict("lab11", ".pdf",
                     "Laboratorul 11: Functori\n\n-- class Functor f where\n"
                     "-- fmap :: ( a -> b ) -> f a -> f b\n"
                     "Scrieți instanțe ale clasei Functor pentru tipurile de date descrise mai jos.\n"
                     "newtype Identity a = Identity a\ndata Pair a = Pair a a\n"),
             std::string("PF"));
}

TEST(golden_so_model) {
    CHECK_EQ(verdict("model-so", ".pdf",
                     "Laborator Sisteme de operare — Model\n1. Se dă următorul program:\n"
                     "# include <unistd .h>\n\nint main(void)\n{\nint n = 5;\nwhile (n > 0)\n"
                     "n -= (fork () == 0 ? 2 : 1);\nreturn 0;\n}\n"),
             std::string("SO"));
}

TEST(golden_so_by_filename_only) {
    CHECK_EQ(verdict("so-lab-9", ".pdf", ""), std::string("SO"));
}

TEST(golden_af_graph_homework) {
    CHECK_EQ(verdict("Tema_3", ".pdf",
                     "Tema laborator: implementați algoritmul lui Dijkstra pentru drum minim "
                     "într-un graf orientat cu costuri pe muchii. Comparați cu Bellman-Ford."),
             std::string("AF"));
}

TEST(golden_ps_random_variables) {
    CHECK_EQ(verdict("Seminar_4", ".pdf",
                     "Fie X o variabilă aleatoare cu distribuția binomială de parametri n și p. "
                     "Calculați speranța matematică și dispersia. În R: rbinom(10, 5, 0.3)"),
             std::string("PS"));
}

TEST(golden_sabd_plsql) {
    CHECK_EQ(verdict("Lab 7", ".pdf",
                     "CREATE OR REPLACE PROCEDURE afiseaza IS\n CURSOR c IS SELECT * FROM emp;\n"
                     " v c%ROWTYPE;\nBEGIN\n OPEN c; FETCH c INTO v;\n DBMS_OUTPUT.PUT_LINE(v.nume);\n"
                     "EXCEPTION WHEN OTHERS THEN NULL;\nEND;"),
             std::string("SABD"));
}

TEST(golden_non_uni_presentation_stays) {
    CHECK_EQ(verdict("Prezentare Pre-Caravană-2", ".pdf",
                     "Prezentare Pre-Caravană. Oportunități de internship și voluntariat pentru studenți. "
                     "Înscrieri până pe 30 noiembrie."),
             std::string("-"));
}

TEST(golden_non_uni_invoice_stays) {
    CHECK_EQ(verdict("factura_noiembrie", ".pdf",
                     "Factură fiscală nr. 123. Total de plată: 250 lei. Servicii de internet și televiziune."),
             std::string("-"));
}

TEST(golden_photo_stays) {
    CHECK_EQ(verdict("WhatsApp Image 2026-11-21 at 04.22.00", ".jpeg", ""), std::string("-"));
}
```

- [ ] **Step 2: Add `tests/test_golden.cpp` to `FSOLVE_TESTS` in `CMakeLists.txt`**

```cmake
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
)
```

- [ ] **Step 3: Run the golden tests**

Run: `cmake --build build; .\build\filesolver_tests.exe golden`
Expected: 10 `ok` lines, `10 tests, 0 failed checks`. These pass straight away if Tasks 1–4 are correct. If one fails, print its scores by temporarily adding `for (int s : d.scores) std::printf("%d ", s);` in `verdict`, adjust weights in `config/subjects.cfg`, remove the print, and re-run.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt tests/test_golden.cpp config/subjects.cfg
git commit -m "test: golden classification tests against real course material"
```

---

### Task 6: Low-impact child process runner

**Files:**
- Create: `src/process.hpp`, `src/process.cpp`, `tests/test_process.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing tests `tests/test_process.cpp`**

```cpp
#include "check.hpp"
#include "process.hpp"
#include <windows.h>

using fsolve::run_capture;

TEST(run_capture_reads_stdout) {
    auto r = run_capture(L"cmd.exe /c echo hello", 1024, 5000);
    CHECK(r.started);
    CHECK(!r.timed_out);
    CHECK(r.out.find("hello") != std::string::npos);
    CHECK_EQ(r.exit_code, 0ul);
}

TEST(run_capture_times_out_and_kills_tree) {
    const ULONGLONG t0 = GetTickCount64();
    auto r = run_capture(L"cmd.exe /c ping -n 6 127.0.0.1 >nul", 1024, 300);
    CHECK(r.timed_out);
    CHECK(GetTickCount64() - t0 < 3000);
}

TEST(run_capture_caps_output) {
    auto r = run_capture(L"cmd.exe /c dir /s C:\\Windows\\System32", 1000, 20000);
    CHECK_EQ(r.out.size(), size_t(1000));
    CHECK(!r.timed_out);
}

TEST(run_capture_reports_missing_program) {
    auto r = run_capture(L"\"C:\\nope\\missing.exe\"", 10, 1000);
    CHECK(!r.started);
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `process.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/process.hpp`**

```cpp
#pragma once
#include <string>

namespace fsolve {

struct RunResult {
    bool started = false;
    bool timed_out = false;
    unsigned long exit_code = 0;
    std::string out;  // stdout, at most max_out bytes
};

// Runs `command_line` with no window at IDLE priority inside a Job Object
// (512 MB memory cap; closing the job kills the whole process tree).
// Captures stdout up to max_out bytes; once the cap is reached the child is
// terminated, since we already have all the text we want.
RunResult run_capture(const std::wstring& command_line, size_t max_out, unsigned timeout_ms);

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/process.cpp`**

```cpp
#include "process.hpp"
#include <windows.h>
#include <algorithm>

namespace fsolve {
namespace {

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

}  // namespace

RunResult run_capture(const std::wstring& command_line, size_t max_out, unsigned timeout_ms) {
    RunResult r;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    Handle rd, wr, nul, job, proc, thread;
    if (!CreatePipe(&rd.h, &wr.h, &sa, 64 * 1024)) return r;
    SetHandleInformation(rd.h, HANDLE_FLAG_INHERIT, 0);
    nul.h = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                        OPEN_EXISTING, 0, nullptr);

    job.h = CreateJobObjectW(nullptr, nullptr);
    if (job.h) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                              JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                                              JOB_OBJECT_LIMIT_PRIORITY_CLASS;
        li.BasicLimitInformation.PriorityClass = IDLE_PRIORITY_CLASS;
        li.ProcessMemoryLimit = static_cast<SIZE_T>(512) << 20;
        SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &li, sizeof li);
    }

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = wr.h;
    si.hStdError = nul.h;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = command_line;  // CreateProcessW may write to this buffer
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | IDLE_PRIORITY_CLASS, nullptr, nullptr,
                        &si, &pi))
        return r;
    proc.h = pi.hProcess;
    thread.h = pi.hThread;
    if (job.h) AssignProcessToJobObject(job.h, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(wr.h);  // only the child holds the write end now: EOF when it exits
    wr.h = nullptr;
    r.started = true;

    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    char buf[16 * 1024];
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd.h, nullptr, 0, nullptr, &avail, nullptr)) break;  // child closed stdout
        if (avail > 0) {
            DWORD got = 0;
            const DWORD want = std::min<DWORD>(avail, static_cast<DWORD>(sizeof buf));
            if (!ReadFile(rd.h, buf, want, &got, nullptr) || got == 0) break;
            r.out.append(buf, got);
            if (r.out.size() >= max_out) {
                r.out.resize(max_out);
                TerminateProcess(pi.hProcess, 0);
                break;
            }
            continue;
        }
        if (GetTickCount64() >= deadline) {
            r.timed_out = true;
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        WaitForSingleObject(pi.hProcess, 25);
    }
    WaitForSingleObject(pi.hProcess, 2000);
    GetExitCodeProcess(pi.hProcess, &r.exit_code);
    return r;  // job handle closes here and kills any leftover grandchildren
}

}  // namespace fsolve
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe run_capture`
Expected: 4 `ok` lines, `4 tests, 0 failed checks`.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/process.hpp src/process.cpp tests/test_process.cpp
git commit -m "feat: idle-priority, job-limited child process runner"
```

---

### Task 7: Text extraction (pdf, office, zip, plain, legacy binary)

**Files:**
- Create: `src/extract.hpp`, `src/extract.cpp`, `tests/test_extract.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing tests `tests/test_extract.cpp`**

```cpp
#include "check.hpp"
#include "extract.hpp"
#include "miniz.h"
#include <cstring>

using namespace fsolve;
namespace fs = std::filesystem;

TEST(extract_lower_ext) {
    CHECK_EQ(lower_ext(L"A/B/Curs.PDF"), std::string(".pdf"));
    CHECK_EQ(lower_ext(L"README"), std::string(""));
    CHECK_EQ(lower_ext(L"x.tar.GZ"), std::string(".gz"));
}

TEST(extract_strip_xml_keeps_text_and_splits_paragraphs) {
    std::string out;
    strip_xml_append("<w:p><w:r><w:t>Dij</w:t></w:r><w:r><w:t>kstra</w:t></w:r></w:p>"
                     "<w:p><w:t>Graf</w:t></w:p>",
                     out, 1000);
    CHECK_EQ(out, std::string("dijkstra graf "));
}

TEST(extract_zip_reads_docx_body_plain_entries_and_names) {
    mz_zip_archive z{};
    CHECK(mz_zip_writer_init_heap(&z, 0, 0));
    const char* doc = "<w:document><w:body><w:p><w:t>Programare functionala in Haskell</w:t></w:p>"
                      "</w:body></w:document>";
    const char* hs = "main = putStrLn \"hi\"";
    const char* bin = "\x01\x02 fork";
    CHECK(mz_zip_writer_add_mem(&z, "word/document.xml", doc, std::strlen(doc), MZ_DEFAULT_COMPRESSION));
    CHECK(mz_zip_writer_add_mem(&z, "src/Main.hs", hs, std::strlen(hs), MZ_DEFAULT_COMPRESSION));
    CHECK(mz_zip_writer_add_mem(&z, "blob.bin", bin, std::strlen(bin), MZ_DEFAULT_COMPRESSION));
    void* buf = nullptr;
    size_t len = 0;
    CHECK(mz_zip_writer_finalize_heap_archive(&z, &buf, &len));
    mz_zip_writer_end(&z);

    std::string out;
    zip_text_append(buf, len, out, 100000);
    mz_free(buf);
    CHECK(out.find("programare functionala in haskell") != std::string::npos);
    CHECK(out.find("putstrln") != std::string::npos);
    CHECK(out.find("src/main.hs") != std::string::npos);
    CHECK(out.find("blob.bin") != std::string::npos);
    CHECK(out.find("fork") == std::string::npos);
}

TEST(extract_binary_strings_finds_ascii_and_utf16_runs) {
    std::string b("\x00\x01Sisteme de operare\x00\x02", 22);
    for (char c : std::string("fork() apel")) {
        b.push_back(c);
        b.push_back('\0');
    }
    b += std::string("\x03\x04" "ab\x05", 5);
    std::string out;
    binary_strings_append(b, out, 10000);
    CHECK(out.find("sisteme de operare") != std::string::npos);
    CHECK(out.find("fork() apel") != std::string::npos);
    CHECK(out.find("ab") == std::string::npos);
}

TEST(extract_plain_text_file) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "tema.hs", "Ăsta e un Functor\n");
    ExtractOptions o;
    auto r = extract_text(t.path / "tema.hs", ".hs", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK_EQ(r.text, std::string("asta e un functor "));
}

TEST(extract_unsupported_type_is_empty) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "poza.jpg", "\xFF\xD8\xFF");
    ExtractOptions o;
    auto r = extract_text(t.path / "poza.jpg", ".jpg", o);
    CHECK(r.status == ExtractStatus::Unsupported);
    CHECK(r.text.empty());
}

TEST(extract_pdf_via_pdftotext) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "so.pdf",
                    "%PDF-1.4\n"
                    "1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n"
                    "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
                    "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 100]/Contents 4 0 R"
                    "/Resources<</Font<</F1 5 0 R>>>>>>endobj\n"
                    "4 0 obj<</Length 48>>stream\n"
                    "BT /F1 12 Tf 10 50 Td (Sisteme de operare) Tj ET\n"
                    "endstream endobj\n"
                    "5 0 obj<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>endobj\n"
                    "trailer<</Root 1 0 R>>\n%%EOF\n");
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";  // on PATH on this machine
    auto r = extract_text(t.path / "so.pdf", ".pdf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.find("sisteme de operare") != std::string::npos);
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
  src/extract.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `extract.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/extract.hpp`**

```cpp
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace fsolve {

struct ExtractOptions {
    std::filesystem::path pdftotext = L"pdftotext.exe";
    size_t max_text = 64 * 1024;           // folded bytes kept per file
    int pdf_pages = 3;                     // only the first pages are read
    unsigned pdf_timeout_ms = 20000;
    uint64_t max_zip_bytes = 32ull << 20;  // bigger archives/office files: name only
    uint64_t max_scan_bytes = 4ull << 20;  // bytes scanned in legacy binary files
};

// Unsupported: type we don't read (classify by name only).
// Failed: transient problem (timeout, read error); don't cache the verdict.
enum class ExtractStatus { Ok, Unsupported, Failed };

struct Extracted {
    ExtractStatus status = ExtractStatus::Unsupported;
    std::string text;  // folded
};

Extracted extract_text(const std::filesystem::path& file, std::string_view ext, const ExtractOptions& opt);
std::string lower_ext(const std::filesystem::path& p);

// Building blocks, exposed for tests. All append folded text, bounded by max_out.
void strip_xml_append(std::string_view xml, std::string& out, size_t max_out);
void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out);
void binary_strings_append(std::string_view bytes, std::string& out, size_t max_out);

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/extract.cpp`**

```cpp
#include "extract.hpp"
#include "fold.hpp"
#include "process.hpp"
#include "miniz.h"
#include <windows.h>
#include <algorithm>
#include <initializer_list>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

bool in_list(std::string_view s, std::initializer_list<std::string_view> list) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

bool is_plain_ext(std::string_view e) {
    return in_list(e, {".txt", ".md", ".c", ".h", ".cpp", ".hpp", ".cc", ".hs", ".lhs", ".sql", ".cs",
                       ".cshtml", ".razor", ".csproj", ".sln", ".r", ".rmd", ".sh", ".py", ".ipynb",
                       ".java", ".json", ".xml", ".html", ".htm", ".css", ".js", ".ts", ".tex", ".in",
                       ".out", ".pks", ".pkb", ".pls", ".plsql", ".csv", ".log"});
}
bool is_zip_ext(std::string_view e) {
    return in_list(e, {".zip", ".docx", ".pptx", ".xlsx", ".odt", ".odp", ".ods"});
}
bool is_legacy_office(std::string_view e) { return in_list(e, {".doc", ".ppt", ".xls"}); }

bool ends_with(std::string_view s, std::string_view suf) {
    return s.size() >= suf.size() && s.substr(s.size() - suf.size()) == suf;
}

bool is_office_part(std::string_view n) {
    return n == "word/document.xml" || n == "xl/sharedStrings.xml" || n == "content.xml" ||
           (n.starts_with("ppt/slides/slide") && ends_with(n, ".xml"));
}

std::string ext_of_entry(std::string_view name) {
    const size_t dot = name.rfind('.');
    const size_t slash = name.find_last_of("/\\");
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) return {};
    std::string e(name.substr(dot));
    for (char& c : e) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return e;
}

// Tags whose start/end separates words (paragraphs, breaks, cells).
bool is_break_tag(std::string_view tag) {
    if (!tag.empty() && tag.front() == '/') tag.remove_prefix(1);
    const size_t colon = tag.find(':');
    std::string_view local = colon == std::string_view::npos ? tag : tag.substr(colon + 1);
    local = local.substr(0, local.find_first_of(" /\t\r\n"));
    return local == "p" || local == "br" || local == "tab" || local == "si" || local == "h" || local == "cr";
}

// Reads at most `limit` bytes; shares the file fully so we never block a writer.
bool read_prefix(const fs::path& file, uint64_t limit, std::string& out) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    out.resize(static_cast<size_t>(std::min<uint64_t>(limit, static_cast<uint64_t>(size.QuadPart))));
    size_t done = 0;
    bool ok = true;
    while (done < out.size()) {
        DWORD got = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - done, 1u << 20));
        if (!ReadFile(h, out.data() + done, want, &got, nullptr)) { ok = false; break; }
        if (got == 0) break;
        done += got;
    }
    out.resize(done);
    CloseHandle(h);
    return ok;
}

Extracted extract_pdf(const fs::path& file, const ExtractOptions& opt) {
    const std::wstring cmd = L"\"" + opt.pdftotext.wstring() + L"\" -q -l " + std::to_wstring(opt.pdf_pages) +
                             L" -enc UTF-8 \"" + file.wstring() + L"\" -";
    const RunResult rr = run_capture(cmd, opt.max_text * 2, opt.pdf_timeout_ms);
    Extracted r;
    if (!rr.started || rr.timed_out) {
        r.status = ExtractStatus::Failed;
        return r;
    }
    // A non-zero exit (encrypted/corrupt PDF) still yields a usable verdict: by name.
    r.text.reserve(opt.max_text);
    fold_append(rr.out, r.text, opt.max_text);
    r.status = ExtractStatus::Ok;
    return r;
}

void append_utf8(std::string& s, char32_t cp) {
    if (cp < 0x80) {
        s.push_back(static_cast<char>(cp));
    } else {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

}  // namespace

std::string lower_ext(const fs::path& p) {
    std::string e = path_utf8(p.extension());
    for (char& c : e) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return e;
}

void strip_xml_append(std::string_view xml, std::string& out, size_t max_out) {
    size_t i = 0;
    while (i < xml.size() && out.size() < max_out) {
        const size_t lt = xml.find('<', i);
        fold_append(xml.substr(i, lt == std::string_view::npos ? std::string_view::npos : lt - i), out, max_out);
        if (lt == std::string_view::npos) break;
        const size_t gt = xml.find('>', lt);
        if (gt == std::string_view::npos) break;
        if (is_break_tag(xml.substr(lt + 1, gt - lt - 1))) fold_append(" ", out, max_out);
        i = gt + 1;
    }
}

void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out) {
    constexpr mz_uint64 kMaxEntry = 1u << 20;
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data, size, 0)) return;
    const mz_uint n = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < n && out.size() < max_out; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        const std::string_view name = st.m_filename;
        fold_append(name, out, max_out);
        fold_append(" ", out, max_out);
        const bool xml = is_office_part(name);
        const bool plain = is_plain_ext(ext_of_entry(name));
        if ((!xml && !plain) || st.m_uncomp_size > kMaxEntry) continue;
        size_t len = 0;
        void* p = mz_zip_reader_extract_to_heap(&zip, i, &len, 0);
        if (!p) continue;
        const std::string_view body(static_cast<const char*>(p), len);
        if (xml) strip_xml_append(body, out, max_out);
        else fold_append(body, out, max_out);
        fold_append(" ", out, max_out);
        mz_free(p);
    }
    mz_zip_reader_end(&zip);
}

void binary_strings_append(std::string_view b, std::string& out, size_t max_out) {
    constexpr size_t kMinRun = 5;  // shorter runs in binary data are mostly noise
    auto printable = [](unsigned char c) { return c >= 0x20 && c < 0x7F; };
    // 8-bit text runs.
    for (size_t i = 0; i < b.size() && out.size() < max_out;) {
        size_t j = i;
        while (j < b.size() && printable(static_cast<unsigned char>(b[j]))) ++j;
        if (j - i >= kMinRun) {
            fold_append(b.substr(i, j - i), out, max_out);
            fold_append(" ", out, max_out);
        }
        i = j + 1;
    }
    // UTF-16LE runs (legacy Office stores text this way), both alignments.
    for (size_t start = 0; start < 2; ++start) {
        std::string run;
        size_t chars = 0;
        auto flush = [&] {
            if (chars >= kMinRun) {
                fold_append(run, out, max_out);
                fold_append(" ", out, max_out);
            }
            run.clear();
            chars = 0;
        };
        for (size_t k = start; k + 1 < b.size() && out.size() < max_out; k += 2) {
            const char32_t cp = static_cast<unsigned char>(b[k]) | (static_cast<char32_t>(static_cast<unsigned char>(b[k + 1])) << 8);
            if ((cp >= 0x20 && cp < 0x7F) || (cp >= 0xC0 && cp <= 0x24F)) {
                append_utf8(run, cp);
                ++chars;
            } else {
                flush();
            }
        }
        flush();
    }
}

Extracted extract_text(const fs::path& file, std::string_view ext, const ExtractOptions& opt) {
    Extracted r;
    if (ext == ".pdf") return extract_pdf(file, opt);
    const bool plain = is_plain_ext(ext), zip = is_zip_ext(ext), legacy = is_legacy_office(ext);
    if (!plain && !zip && !legacy) return r;  // Unsupported

    std::error_code ec;
    const uint64_t size = fs::file_size(file, ec);
    if (ec) { r.status = ExtractStatus::Failed; return r; }
    if (zip && size > opt.max_zip_bytes) return r;  // too big to open cheaply: name only

    const uint64_t limit = plain ? opt.max_text * 2 : zip ? size : opt.max_scan_bytes;
    std::string bytes;
    if (!read_prefix(file, limit, bytes)) { r.status = ExtractStatus::Failed; return r; }
    r.text.reserve(opt.max_text);
    if (plain) fold_append(bytes, r.text, opt.max_text);
    else if (zip) zip_text_append(bytes.data(), bytes.size(), r.text, opt.max_text);
    else binary_strings_append(bytes, r.text, opt.max_text);
    r.status = ExtractStatus::Ok;
    return r;
}

}  // namespace fsolve
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe extract`
Expected: 7 `ok` lines, `7 tests, 0 failed checks`. If `extract_pdf_via_pdftotext` fails, check that `pdftotext -v` works in the same shell. It must be on PATH (it is, through MiKTeX).

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/extract.hpp src/extract.cpp tests/test_extract.cpp
git commit -m "feat: bounded text extraction for pdf, office, zip, plain and legacy files"
```

---

### Task 8: Safe file mover

**Files:**
- Create: `src/mover.hpp`, `src/mover.cpp`, `tests/test_mover.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing tests `tests/test_mover.cpp`**

```cpp
#include "check.hpp"
#include "mover.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

TEST(mover_candidate_names) {
    CHECK(candidate_name(L"Curs 5.pdf", 0) == fs::path(L"Curs 5.pdf"));
    CHECK(candidate_name(L"Curs 5.pdf", 2) == fs::path(L"Curs 5 (2).pdf"));
    CHECK(candidate_name(L"README", 1) == fs::path(L"README (1)"));
}

TEST(mover_creates_destination_and_moves) {
    tst::TempDir t("mover");
    tst::write_file(t.path / "a.txt", "hello");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "a.txt", t.path / "x" / "y", ec);
    CHECK(!ec);
    CHECK(dst == t.path / "x" / "y" / "a.txt");
    CHECK(!fs::exists(t.path / "a.txt"));
    CHECK_EQ(tst::read_file(dst), std::string("hello"));
}

TEST(mover_never_overwrites) {
    tst::TempDir t("mover");
    fs::create_directories(t.path / "dst");
    tst::write_file(t.path / "dst" / "a.txt", "old");
    tst::write_file(t.path / "a.txt", "new");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "a.txt", t.path / "dst", ec);
    CHECK(!ec);
    CHECK(dst == t.path / "dst" / "a (1).txt");
    CHECK_EQ(tst::read_file(t.path / "dst" / "a.txt"), std::string("old"));
    CHECK_EQ(tst::read_file(dst), std::string("new"));
}

TEST(mover_reports_missing_source) {
    tst::TempDir t("mover");
    std::error_code ec;
    const fs::path dst = move_into(t.path / "missing.txt", t.path / "dst", ec);
    CHECK(static_cast<bool>(ec));
    CHECK(dst.empty());
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
  src/extract.cpp
  src/mover.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
  tests/test_mover.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `mover.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/mover.hpp`**

```cpp
#pragma once
#include <filesystem>
#include <system_error>

namespace fsolve {

// attempt 0 -> "Curs 5.pdf", attempt n -> "Curs 5 (n).pdf"
std::filesystem::path candidate_name(const std::filesystem::path& filename, int attempt);

// Moves src into dir (created if needed), never overwriting: picks the first
// free candidate_name. Returns the final path, or an empty path with ec set
// (ec holds the Win32 error, e.g. ERROR_SHARING_VIOLATION while a viewer has it open).
std::filesystem::path move_into(const std::filesystem::path& src, const std::filesystem::path& dir,
                                std::error_code& ec);

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/mover.cpp`**

```cpp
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
    ec.clear();
    fs::create_directories(dir, ec);
    if (ec) return {};
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const fs::path dst = dir / candidate_name(src.filename(), attempt);
        // Same volume (Downloads and OneDrive are both on C:) -> instant rename.
        if (MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_COPY_ALLOWED)) return dst;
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
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe mover`
Expected: 4 `ok` lines, `4 tests, 0 failed checks`.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/mover.hpp src/mover.cpp tests/test_mover.cpp
git commit -m "feat: non-overwriting file mover"
```

---

### Task 9: Seen cache and log

**Files:**
- Create: `src/seen_cache.hpp`, `src/seen_cache.cpp`, `src/log.hpp`, `src/log.cpp`, `tests/test_seen_cache.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing tests `tests/test_seen_cache.cpp`**

```cpp
#include "check.hpp"
#include "log.hpp"
#include "seen_cache.hpp"

using namespace fsolve;

TEST(seen_cache_persists_across_reopen) {
    tst::TempDir t("seen");
    const uint64_t k = SeenCache::key_for(L"lista.txt", 17, 123456);
    {
        SeenCache c(t.path / "seen.txt", 42);
        CHECK(!c.contains(k));
        c.add(k);
        CHECK(c.contains(k));
    }
    SeenCache again(t.path / "seen.txt", 42);
    CHECK(again.contains(k));
}

TEST(seen_cache_resets_when_fingerprint_changes) {
    tst::TempDir t("seen");
    const uint64_t k = SeenCache::key_for(L"lista.txt", 17, 123456);
    { SeenCache c(t.path / "seen.txt", 1); c.add(k); }
    SeenCache other(t.path / "seen.txt", 2);
    CHECK(!other.contains(k));
}

TEST(seen_cache_key_depends_on_name_size_and_mtime) {
    const uint64_t a = SeenCache::key_for(L"a.pdf", 1, 1);
    CHECK(a != SeenCache::key_for(L"b.pdf", 1, 1));
    CHECK(a != SeenCache::key_for(L"a.pdf", 2, 1));
    CHECK(a != SeenCache::key_for(L"a.pdf", 1, 2));
}

TEST(log_appends_timestamped_lines) {
    tst::TempDir t("log");
    log_init(t.path / "x.log", false);
    log_line("moved Curs_5.pdf -> DAW");
    log_close();
    const std::string s = tst::read_file(t.path / "x.log");
    CHECK(s.find("] moved Curs_5.pdf -> DAW\n") != std::string::npos);
    CHECK(s.front() == '[');
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
  src/extract.cpp
  src/mover.cpp
  src/seen_cache.cpp
  src/log.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
  tests/test_mover.cpp
  tests/test_seen_cache.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `log.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/seen_cache.hpp`**

```cpp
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
```

- [ ] **Step 5: Write `src/seen_cache.cpp`**

```cpp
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
```

- [ ] **Step 6: Write `src/log.hpp`**

```cpp
#pragma once
#include <filesystem>
#include <string_view>

namespace fsolve {

// Opens (appends to) the log file; if it is over 1 MB it is first renamed to
// "<file>.old". With echo=true every line is also printed to stdout.
// Before log_init, log_line does nothing.
void log_init(const std::filesystem::path& file, bool echo);
void log_line(std::string_view utf8_message);
void log_close();

}  // namespace fsolve
```

- [ ] **Step 7: Write `src/log.cpp`**

```cpp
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
```

- [ ] **Step 8: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe seen_cache; .\build\filesolver_tests.exe log_`
Expected: `3 tests, 0 failed checks`, then `1 tests, 0 failed checks`.

- [ ] **Step 9: Commit**

```powershell
git add CMakeLists.txt src/seen_cache.hpp src/seen_cache.cpp src/log.hpp src/log.cpp tests/test_seen_cache.cpp
git commit -m "feat: persistent seen-cache and rotating log"
```

---

### Task 10: Sorter (one file, end to end)

**Files:**
- Create: `src/sorter.hpp`, `src/sorter.cpp`, `tests/test_sorter.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing tests `tests/test_sorter.cpp`**

```cpp
#include "check.hpp"
#include "sorter.hpp"
#include "fold.hpp"
#include <memory>
#include <windows.h>

using namespace fsolve;
namespace fs = std::filesystem;

namespace {
struct Fixture {
    tst::TempDir t{"sorter"};
    fs::path dl = t.path / "dl";
    fs::path root = t.path / "uni";
    Config cfg;
    std::unique_ptr<SeenCache> cache;
    Fixture() {
        fs::create_directories(dl);
        cfg = parse_config("root = " + path_utf8(root) + "\n[PF]\ndest = AN 2\\PF\next = .hs\n6 haskell\n");
        cache = std::make_unique<SeenCache>(t.path / "seen.txt", 1);
    }
};
}  // namespace

TEST(sorter_moves_matching_file_into_subject_folder) {
    Fixture f;
    tst::write_file(f.dl / "tema.hs", "main = print 1\n");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "tema.hs") == Outcome::Moved);
    CHECK(fs::exists(f.root / "AN 2" / "PF" / "tema.hs"));
    CHECK(!fs::exists(f.dl / "tema.hs"));
}

TEST(sorter_keeps_unrelated_file_and_remembers_it) {
    Fixture f;
    tst::write_file(f.dl / "lista.txt", "lapte, oua, paine");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "lista.txt") == Outcome::Kept);
    CHECK(fs::exists(f.dl / "lista.txt"));
    CHECK(s.handle(f.dl / "lista.txt") == Outcome::Skipped);
}

TEST(sorter_dry_run_moves_nothing) {
    Fixture f;
    tst::write_file(f.dl / "tema.hs", "main = print 1\n");
    Sorter s(f.cfg, *f.cache, true);
    CHECK(s.handle(f.dl / "tema.hs") == Outcome::Moved);
    CHECK(fs::exists(f.dl / "tema.hs"));
    CHECK(!fs::exists(f.root));
}

TEST(sorter_ignores_partial_downloads) {
    Fixture f;
    tst::write_file(f.dl / "curs.hs.crdownload", "x");
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(f.dl / "curs.hs.crdownload") == Outcome::Skipped);
}

TEST(sorter_retries_file_still_open_for_writing) {
    Fixture f;
    const fs::path p = f.dl / "tema.hs";
    tst::write_file(p, "x");
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                           nullptr);
    Sorter s(f.cfg, *f.cache, false);
    CHECK(s.handle(p) == Outcome::Retry);
    CloseHandle(h);
    CHECK(s.handle(p) == Outcome::Moved);
}
```

- [ ] **Step 2: Add the files to `CMakeLists.txt`**

```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
  src/extract.cpp
  src/mover.cpp
  src/seen_cache.cpp
  src/log.cpp
  src/sorter.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
  tests/test_mover.cpp
  tests/test_seen_cache.cpp
  tests/test_sorter.cpp
)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake --build build`
Expected: FAIL: `sorter.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/sorter.hpp`**

```cpp
#pragma once
#include "classifier.hpp"
#include "config.hpp"
#include "extract.hpp"
#include "seen_cache.hpp"
#include <filesystem>
#include <string_view>
#include <unordered_map>

namespace fsolve {

enum class Outcome {
    Moved,    // moved (or, in dry-run, would be moved)
    Kept,     // not uni material: stays in Downloads
    Skipped,  // ignored: gone, folder, hidden, partial download, already judged
    Retry,    // busy (being written or open elsewhere): try again later
    Error,    // move failed for another reason (logged)
};

bool is_partial_download(std::string_view ext);

// Holds references to cfg and cache; both must outlive the Sorter.
class Sorter {
public:
    Sorter(const Config& cfg, SeenCache& cache, bool dry_run);
    Outcome handle(const std::filesystem::path& file);

private:
    const Config& cfg_;
    Classifier clf_;
    SeenCache& cache_;
    ExtractOptions xopt_;
    bool dry_run_;
    // Decided but not yet movable (e.g. open in a PDF viewer): key -> subject.
    // Retries skip extraction entirely.
    std::unordered_map<uint64_t, int> pending_moves_;
};

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/sorter.cpp`**

```cpp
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
        if (d.subject < 0) {
            log_line("keep   " + name + "  " + why);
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
    log_line("error  " + name + ": " + ec.message());
    return Outcome::Error;
}

}  // namespace fsolve
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build build; .\build\filesolver_tests.exe sorter`
Expected: 5 `ok` lines, `5 tests, 0 failed checks`.

- [ ] **Step 7: Run the full suite**

Run: `.\build\filesolver_tests.exe`
Expected: every line `ok`; final line `<N> tests, 0 failed checks`.

- [ ] **Step 8: Commit**

```powershell
git add CMakeLists.txt src/sorter.hpp src/sorter.cpp tests/test_sorter.cpp
git commit -m "feat: sorter handles one download end to end"
```

---

### Task 11: Watcher, CLI entry point, executables, install rules

**Files:**
- Create: `src/watcher.hpp`, `src/watcher.cpp`, `src/main.cpp`, `tests/test_watcher.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write the failing test `tests/test_watcher.cpp`**

`watch_downloads` blocks forever, so it is checked by hand in Task 13. `sort_existing` is unit-tested here.

```cpp
#include "check.hpp"
#include "fold.hpp"
#include "watcher.hpp"

using namespace fsolve;
namespace fs = std::filesystem;

TEST(watcher_sort_existing_counts_outcomes) {
    tst::TempDir t("watch");
    const fs::path dl = t.path / "dl", root = t.path / "uni";
    fs::create_directories(dl / "subfolder");
    tst::write_file(dl / "tema.hs", "main = print 1");
    tst::write_file(dl / "lista.txt", "lapte oua");
    tst::write_file(dl / "x.pdf.crdownload", "x");
    const Config cfg = parse_config("root = " + path_utf8(root) + "\n[PF]\ndest = PF\next = .hs\n");
    SeenCache cache(t.path / "seen.txt", 1);
    Sorter sorter(cfg, cache, false);
    std::vector<fs::path> retry;
    const SortStats st = sort_existing(dl, sorter, &retry);
    CHECK_EQ(st.moved, 1);
    CHECK_EQ(st.kept, 1);
    CHECK_EQ(st.skipped, 2);  // subfolder + partial download
    CHECK(retry.empty());
    CHECK(fs::exists(root / "PF" / "tema.hs"));
}
```

- [ ] **Step 2: Update `CMakeLists.txt`**

Replace the source lists, and append the executables and install rules at the end of the file:
```cmake
set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/process.cpp
  src/extract.cpp
  src/mover.cpp
  src/seen_cache.cpp
  src/log.cpp
  src/sorter.cpp
  src/watcher.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
  tests/test_mover.cpp
  tests/test_seen_cache.cpp
  tests/test_sorter.cpp
  tests/test_watcher.cpp
)
```
```cmake
# Console tool: --once, --dry-run, --install, --uninstall
add_executable(filesolver src/main.cpp)
target_compile_definitions(filesolver PRIVATE FSOLVE_CONSOLE=1)
target_link_libraries(filesolver PRIVATE fsolve_core)

# Windowless background watcher (started at login)
add_executable(filesolverw WIN32 src/main.cpp)
target_link_libraries(filesolverw PRIVATE fsolve_core)

# Keep a copy of the config next to the build outputs for local runs.
configure_file(config/subjects.cfg ${CMAKE_BINARY_DIR}/subjects.cfg COPYONLY)

install(TARGETS filesolver filesolverw RUNTIME DESTINATION .)
install(FILES config/subjects.cfg DESTINATION .)
```

- [ ] **Step 3: Run to verify it fails**

Run: `cmake -S . -B build -G Ninja; cmake --build build`
Expected: FAIL: `watcher.hpp: No such file or directory`.

- [ ] **Step 4: Write `src/watcher.hpp`**

```cpp
#pragma once
#include "sorter.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace fsolve {

struct SortStats { int moved = 0, kept = 0, skipped = 0, retry = 0, errors = 0; };
std::string describe(const SortStats& s);

// Handles every entry currently in `dir`. Busy files are appended to *retry (if given).
SortStats sort_existing(const std::filesystem::path& dir, Sorter& sorter, std::vector<std::filesystem::path>* retry);

// Sorts what is already there, then blocks (0% CPU) on ReadDirectoryChangesW and
// handles each new or changed file once it has been quiet for quiet_ms. Busy files
// are retried with exponential backoff (up to 5 min apart). Returns only on failure.
bool watch_downloads(const std::filesystem::path& dir, Sorter& sorter, unsigned quiet_ms = 3000);

// Gives idle memory back to Windows.
void trim_memory();

}  // namespace fsolve
```

- [ ] **Step 5: Write `src/watcher.cpp`**

```cpp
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
    return "moved " + std::to_string(s.moved) + ", kept " + std::to_string(s.kept) + ", skipped " +
           std::to_string(s.skipped) + ", busy " + std::to_string(s.retry) + ", errors " + std::to_string(s.errors);
}

SortStats sort_existing(const fs::path& dir, Sorter& sorter, std::vector<fs::path>* retry) {
    std::vector<fs::path> files;  // snapshot first: we move files out while iterating
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
        files.push_back(it->path());
    SortStats st;
    for (const auto& f : files) {
        switch (sorter.handle(f)) {
            case Outcome::Moved: ++st.moved; break;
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
        if (WaitForSingleObject(ov.hEvent, wait) == WAIT_OBJECT_0) {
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
```

- [ ] **Step 6: Write `src/main.cpp`**

```cpp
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
```

- [ ] **Step 7: Build everything and run all tests**

Run: `cmake -S . -B build -G Ninja; cmake --build build; .\build\filesolver_tests.exe`
Expected: the build produces `build\filesolver.exe`, `build\filesolverw.exe`, `build\filesolver_tests.exe` and `build\subjects.cfg`. All tests print `ok`, and the last line reads `0 failed checks`.

- [ ] **Step 8: Smoke-test the CLI usage text**

Run: `.\build\filesolver.exe --bogus; $LASTEXITCODE`
Expected: the usage text, then `64`.

- [ ] **Step 9: Commit**

```powershell
git add CMakeLists.txt src/watcher.hpp src/watcher.cpp src/main.cpp tests/test_watcher.cpp
git commit -m "feat: background watcher, CLI, autostart and install rules"
```

---

### Task 12: Dry run on the real Downloads folder (needs the user's review)

Nothing is moved in this task.

- [ ] **Step 1: Dry run**

Run: `.\build\filesolver.exe --dry-run | Tee-Object "$env:TEMP\fsolve-dryrun.txt"`
Expected: one line per file: `WOULD  <file> -> <SUBJ>  [scores]` or `keep   <file>  [scores]`. The last line reads `done: moved N, kept M, ...`. This takes longer than a normal run, because every PDF goes through `pdftotext` at idle priority.

- [ ] **Step 2: Show the user the proposed moves**

Run: `Select-String -Path "$env:TEMP\fsolve-dryrun.txt" -Pattern '^WOULD' | ForEach-Object Line`
Also list the "keep" lines whose scores are not empty (near misses):
`Select-String -Path "$env:TEMP\fsolve-dryrun.txt" -Pattern '^keep .*\[[A-Z]' | ForEach-Object Line`
Ask the user to confirm the moves look right. For any wrong decision, adjust weights or keywords in `config/subjects.cfg` and add a matching case to `tests/test_golden.cpp`. Then re-run `cmake --build build` (this re-copies the config), `.\build\filesolver_tests.exe golden`, and Step 1.

- [ ] **Step 3: Commit config tuning (if any)**

```powershell
git add config/subjects.cfg tests/test_golden.cpp
git commit -m "tune: keyword weights after dry run on real downloads"
```

---

### Task 13: Real run, install, autostart, live check (needs the user's go-ahead)

- [ ] **Step 1: Install binaries and config to a stable location**

Run: `cmake --install build --prefix "$env:LOCALAPPDATA\FileSolver"; Get-ChildItem "$env:LOCALAPPDATA\FileSolver"`
Expected: `filesolver.exe`, `filesolverw.exe`, `subjects.cfg`.

- [ ] **Step 2: Sort the current backlog (only after the user approved the dry run)**

Run: `& "$env:LOCALAPPDATA\FileSolver\filesolver.exe" --once`
Expected: `moved ...` lines, then `done: moved N, ...`, with N matching the dry run.

- [ ] **Step 3: Register autostart and start the watcher now**

```powershell
& "$env:LOCALAPPDATA\FileSolver\filesolver.exe" --install
Start-Process "$env:LOCALAPPDATA\FileSolver\filesolverw.exe"
Get-ItemProperty HKCU:\Software\Microsoft\Windows\CurrentVersion\Run -Name FileSolver
```
Expected: `autostart install ok`. The registry value points at `filesolverw.exe --autostart`.

- [ ] **Step 4: Live test with a new file**

```powershell
Set-Content -Encoding utf8 "$env:USERPROFILE\Downloads\fsolve-smoke.hs" "main = putStrLn `"functor`""
Start-Sleep -Seconds 6
Test-Path "$env:USERPROFILE\Downloads\fsolve-smoke.hs"
Get-Content "$env:LOCALAPPDATA\FileSolver\filesolver.log" -Tail 3
```
Expected: `False`. The log shows `moved  fsolve-smoke.hs -> ...\AN 2\Semestrul 1\PF\fsolve-smoke.hs`. Then delete the test file:
`Remove-Item "$env:USERPROFILE\OneDrive\Desktop\uni\facultate\AN 2\Semestrul 1\PF\fsolve-smoke.hs"`

- [ ] **Step 5: Check the resource footprint**

Run: `Get-Process filesolverw | Select-Object CPU, @{n='WorkingSetMB';e={[math]::Round($_.WorkingSet64/1MB,1)}}, PriorityClass`
Expected: CPU time stays flat over a minute while idle. The working set is a few MB. PriorityClass is `Idle` or `BelowNormal`, which is how background mode shows up.

- [ ] **Step 6: Commit**

```powershell
git add -A
git commit -m "chore: verified install and live sorting"
```

---

## Operating notes (for the user)
- **Logs:** `%LOCALAPPDATA%\FileSolver\filesolver.log` (rotates at 1 MB).
- **Tuning:** edit `%LOCALAPPDATA%\FileSolver\subjects.cfg` and restart `filesolverw.exe`. The seen-cache resets automatically when the config changes.
- **Pause:** `Stop-Process -Name filesolverw`. Remove autostart with `filesolver.exe --uninstall`.
- **New semester:** change the `dest =` lines (for example `AN 2\Semestrul 2\...`) and add the new subjects as `[CODE]` sections.

---

## Addendum (2026-12-15): all-years sorting

The sorter now covers every compulsory course of the FMI Informatică curriculum, not only year 2 semester 1. Each course is a `[CODE]` section in `config/subjects.cfg` whose `dest` is `AN <year>\Semestrul <n>\<CODE>` under `root` (folders that don't exist yet are created on the first move):

| Year / semester | Codes |
|---|---|
| AN 1 \ Semestrul 1 | SAI, CDI, TW, PA, ASC, ITBI |
| AN 1 \ Semestrul 2 | GAL, BD, SD, LFA, POO, LMC |
| AN 2 \ Semestrul 1 | AF, PS, PF, DAW, SABD, SO |
| AN 2 \ Semestrul 2 | IA, AA, FLP, MDS, AFIA, PAOJ |
| AN 3 \ Semestrul 1 | CC, IS |
| AN 3 \ Semestrul 2 | SSI |

Not sorted (they stay in Downloads): electives and facultative courses, foreign language, sports, ethics, the "aducere la nivel" courses, licență and practică. The `dest = keep` decoys at the end of the config (PYDOCS, PC, EMB, OPT, MISC) keep the closest of these, and the Python documentation, out of the course folders.

Keyword conventions: course title at 10 (both "Programare"/"Programarea" forms), distinctive Romanian course terms and specific technical terms at 3-6, teacher names only when the teacher teaches a single sorted course, words shared with a neighbouring course or with everyday documents at 1-2, and `name 6 <code>` for the folder code in a file name. Titles that are common phrases (e.g. "inteligență artificială") are kept low so that news or reports mentioning them stay put.

**`--evaluate DIR`** measures the classifier against folders the user already sorted by hand: for every real subject it walks `DIR\<dest>` (skipping binaries and build outputs, VCS/IDE/build/vendored folders, files over 50 MB; documents first, then sources, at most 200 files per subject), classifies each file without moving or caching anything and prints files / correct / wrong / undecided per subject, every wrong prediction with its scores, and overall precision (correct / moved) and recall (correct / files). Use it after every config change:

```powershell
.\build\filesolver.exe --config config\subjects.cfg --evaluate "C:\Users\papac\OneDrive\Desktop\uni\facultate"
```
