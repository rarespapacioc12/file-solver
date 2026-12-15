#include "extract.hpp"
#include "fold.hpp"
#include "process.hpp"
#include "miniz.h"
#include <windows.h>
#include <algorithm>
#include <cstring>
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
    return local == "p" || local == "br" || local == "tab" || local == "si" || local == "h" || local == "cr" ||
           local == "s" || local == "line-break" || local == "table-cell";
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

// True if the path survives a round trip through the ANSI code page
// (pdftotext parses its argv in that code page).
bool is_ansi_clean(const std::wstring& w) {
    if (w.empty()) return true;
    BOOL used = FALSE;
    const int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                      nullptr, &used);
    return n > 0 && !used;
}

// A path pdftotext can open: the file itself, its 8.3 name, or a temporary
// ASCII-named hard link/copy (removed on destruction).
class AnsiSafePath {
public:
    explicit AnsiSafePath(const fs::path& file) {
        path_ = file.wstring();
        if (is_ansi_clean(path_)) return;
        std::wstring shortp(32768, L'\0');
        const DWORD n = GetShortPathNameW(path_.c_str(), shortp.data(), static_cast<DWORD>(shortp.size()));
        if (n > 0 && n < shortp.size()) {
            shortp.resize(n);
            if (is_ansi_clean(shortp)) {
                path_ = shortp;
                return;
            }
        }
        static unsigned counter = 0;
        std::wstring tmp(MAX_PATH + 1, L'\0');
        const DWORD t = GetTempPathW(static_cast<DWORD>(tmp.size()), tmp.data());
        if (t == 0 || t >= tmp.size()) return;
        tmp.resize(t);
        tmp += L"fsolve_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++counter) + L".pdf";
        if (CreateHardLinkW(tmp.c_str(), file.c_str(), nullptr)) {
            temp_ = tmp;
            path_ = tmp;
            return;
        }
        WIN32_FILE_ATTRIBUTE_DATA fa;
        constexpr uint64_t kMaxCopy = 256ull << 20;
        if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &fa) ||
            ((static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow) > kMaxCopy) {
            too_big_ = true;
            return;
        }
        if (CopyFileW(file.c_str(), tmp.c_str(), FALSE)) {
            temp_ = tmp;
            path_ = tmp;
        }
    }
    ~AnsiSafePath() {
        if (!temp_.empty()) DeleteFileW(temp_.c_str());
    }
    AnsiSafePath(const AnsiSafePath&) = delete;
    AnsiSafePath& operator=(const AnsiSafePath&) = delete;
    const std::wstring& path() const { return path_; }
    bool unusable() const { return too_big_; }  // no ANSI-safe path and too big to copy

private:
    std::wstring path_, temp_;
    bool too_big_ = false;
};

Extracted extract_pdf(const fs::path& file, const ExtractOptions& opt) {
    const AnsiSafePath safe(file);
    if (safe.unusable()) {
        Extracted f;
        f.status = ExtractStatus::Failed;
        return f;
    }
    const std::wstring cmd = L"\"" + opt.pdftotext.wstring() + L"\" -q -l " + std::to_wstring(opt.pdf_pages) +
                             L" -enc UTF-8 \"" + safe.path() + L"\" -";
    const RunResult rr = run_capture(cmd, opt.max_text * 2, opt.pdf_timeout_ms);
    Extracted r;
    if (!rr.started || rr.timed_out) {
        r.status = ExtractStatus::Failed;
        return r;
    }
    // Exit 1 = pdftotext could not open/parse it. If we cannot read the file either
    // (vanished, locked) that is transient: don't cache. Otherwise (encrypted,
    // corrupt, not really a PDF) it will not change: judge by name, cacheable.
    if (rr.exit_code == 1) {
        HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE || !is_ansi_clean(safe.path())) {
            // Unreadable by us, or pdftotext was handed a path it cannot open (no
            // short name / temp link): our failure, not the file's. Transient.
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            r.status = ExtractStatus::Failed;
            return r;
        }
        CloseHandle(h);
    }
    // Other non-zero exits (encrypted/corrupt PDF) still yield a usable verdict: by name.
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

namespace {

void zip_entries_append(mz_zip_archive& zip, std::string& out, size_t max_out, bool office) {
    constexpr mz_uint64 kMaxEntry = 1u << 20;
    const mz_uint n = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < n && out.size() < max_out; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        const std::string_view name = st.m_filename;
        const bool part = is_office_part(name);
        const std::string ext = ext_of_entry(name);
        const bool markup = part || ext == ".xml" || ext == ".html" || ext == ".htm";
        if (office) {
            if (!part) continue;
        } else {
            fold_append(name, out, max_out);
            fold_append(" ", out, max_out);
            if (!markup && !is_plain_ext(ext)) continue;
        }
        if (st.m_uncomp_size > kMaxEntry) {
            // Big entry (e.g. a long docx body): stream only its beginning, bounded memory.
            // Markup needs more raw bytes per character of text than plain entries.
            const size_t limit = max_out * (markup ? 8 : 2);
            std::string head;
            mz_zip_reader_extract_iter_state* it = mz_zip_reader_extract_iter_new(&zip, i, 0);
            if (!it) continue;
            char chunk[16 * 1024];
            while (head.size() < limit) {
                const size_t got = mz_zip_reader_extract_iter_read(it, chunk, std::min(sizeof chunk, limit - head.size()));
                if (got == 0) break;
                head.append(chunk, got);
            }
            mz_zip_reader_extract_iter_free(it);
            if (markup) strip_xml_append(head, out, max_out);
            else fold_append(head, out, max_out);
            fold_append(" ", out, max_out);
            continue;
        }
        size_t len = 0;
        void* p = mz_zip_reader_extract_to_heap(&zip, i, &len, 0);
        if (!p) continue;
        const std::string_view body(static_cast<const char*>(p), len);
        if (markup) strip_xml_append(body, out, max_out);
        else fold_append(body, out, max_out);
        fold_append(" ", out, max_out);
        mz_free(p);
    }
}

// miniz read callback over a Win32 file handle: only the central directory and
// the entries we extract are read from disk.
size_t file_read_cb(void* opaque, mz_uint64 ofs, void* buf, size_t n) {
    HANDLE h = static_cast<HANDLE>(opaque);
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(ofs);
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) return 0;
    size_t done = 0;
    while (done < n) {
        DWORD got = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(n - done, 1u << 20));
        if (!ReadFile(h, static_cast<char*>(buf) + done, want, &got, nullptr) || got == 0) break;
        done += got;
    }
    return done;
}

}  // namespace

void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out, bool office) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data, size, 0)) return;
    zip_entries_append(zip, out, max_out, office);
    mz_zip_reader_end(&zip);
}

namespace {
bool zip_file_text_append(const fs::path& file, uint64_t size, std::string& out, size_t max_out, bool office) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    mz_zip_archive zip{};
    zip.m_pRead = file_read_cb;
    zip.m_pIO_opaque = h;
    if (mz_zip_reader_init(&zip, size, 0)) {
        zip_entries_append(zip, out, max_out, office);
        mz_zip_reader_end(&zip);
    }
    CloseHandle(h);
    return true;
}
}  // namespace

void binary_strings_append(std::string_view b, std::string& out, size_t max_out) {
    constexpr size_t kMinRun = 5;  // shorter runs in binary data are mostly noise
    // A run is text, not noise, if at least half of it is letters and it has a vowel.
    struct Run {
        std::string text;
        size_t chars = 0, letters = 0;
        bool vowel = false;
        void add(char32_t cp) {
            append_utf8(text, cp);
            ++chars;
            if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= 0xC0 && cp <= 0x24F)) {
                ++letters;
                if (cp >= 0xC0 || std::strchr("aeiouyAEIOUY", static_cast<int>(cp))) vowel = true;
            }
        }
        void flush(std::string& out, size_t max_out) {
            if (chars >= kMinRun && letters * 2 >= chars && vowel) {
                fold_append(text, out, max_out);
                fold_append(" ", out, max_out);
            }
            text.clear();
            chars = letters = 0;
            vowel = false;
        }
    };
    // UTF-16LE runs first (legacy Office stores text this way), both alignments.
    for (size_t start = 0; start < 2; ++start) {
        Run run;
        for (size_t k = start; k + 1 < b.size() && out.size() < max_out; k += 2) {
            const char32_t cp = static_cast<unsigned char>(b[k]) | (static_cast<char32_t>(static_cast<unsigned char>(b[k + 1])) << 8);
            if ((cp >= 0x20 && cp < 0x7F) || (cp >= 0xC0 && cp <= 0x24F)) run.add(cp);
            else run.flush(out, max_out);
        }
        run.flush(out, max_out);
    }
    // 8-bit text runs.
    Run run;
    for (size_t i = 0; i < b.size() && out.size() < max_out; ++i) {
        const unsigned char c = static_cast<unsigned char>(b[i]);
        if (c >= 0x20 && c < 0x7F) run.add(c);
        else run.flush(out, max_out);
    }
    run.flush(out, max_out);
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

    r.text.reserve(opt.max_text);
    if (zip) {
        if (!zip_file_text_append(file, size, r.text, opt.max_text, ext != ".zip")) {
            r.status = ExtractStatus::Failed;
            return r;
        }
    } else {
        std::string bytes;
        if (!read_prefix(file, plain ? opt.max_text * 2 : opt.max_scan_bytes, bytes)) {
            r.status = ExtractStatus::Failed;
            return r;
        }
        if (plain) fold_append(bytes, r.text, opt.max_text);
        else binary_strings_append(bytes, r.text, opt.max_text);
    }
    r.status = ExtractStatus::Ok;
    return r;
}

}  // namespace fsolve
