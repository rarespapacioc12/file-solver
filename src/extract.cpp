#include "extract.hpp"
#include "fold.hpp"
#include "process.hpp"
#include "miniz.h"
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <cctype>
#include <initializer_list>
#include <iterator>
#include <vector>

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
    if (opt.meta && !opt.pdfinfo.empty()) {
        const std::wstring icmd = L"\"" + opt.pdfinfo.wstring() + L"\" -enc UTF-8 \"" + safe.path() + L"\"";
        const RunResult ri = run_capture(icmd, 16 * 1024, 5000);
        if (ri.started && !ri.timed_out && ri.exit_code == 0) pdfinfo_meta_append(ri.out, r.meta, opt.max_meta);
    }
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

void zip_entries_append(mz_zip_archive& zip, std::string& out, size_t max_out, bool office, std::string* meta) {
    constexpr mz_uint64 kMaxEntry = 1u << 20;
    const mz_uint n = mz_zip_reader_get_num_files(&zip);
    if (office && meta) {
        for (const char* part : {"docProps/core.xml", "meta.xml"}) {
            const int idx = mz_zip_reader_locate_file(&zip, part, nullptr, 0);
            mz_zip_archive_file_stat st;
            if (idx < 0 || !mz_zip_reader_file_stat(&zip, static_cast<mz_uint>(idx), &st) || st.m_uncomp_size > 256 * 1024)
                continue;
            size_t len = 0;
            void* p = mz_zip_reader_extract_to_heap(&zip, static_cast<mz_uint>(idx), &len, 0);
            if (!p) continue;
            strip_xml_append(std::string_view(static_cast<const char*>(p), len), *meta, 2048);
            mz_free(p);
        }
    }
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

void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out, bool office, std::string* meta) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data, size, 0)) return;
    zip_entries_append(zip, out, max_out, office, meta);
    mz_zip_reader_end(&zip);
}

namespace {
bool zip_file_text_append(const fs::path& file, uint64_t size, std::string& out, size_t max_out, bool office,
                          std::string* meta) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    mz_zip_archive zip{};
    zip.m_pRead = file_read_cb;
    zip.m_pIO_opaque = h;
    if (mz_zip_reader_init(&zip, size, 0)) {
        zip_entries_append(zip, out, max_out, office, meta);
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

namespace {
// Windows-1250 (Central European, Romanian) for \'xx escapes; only the letters we fold matter.
char32_t cp1250(unsigned char c) {
    switch (c) {
        case 0xAA: return 0x015E; case 0xBA: return 0x015F;  // Ş ş
        case 0xDE: return 0x0162; case 0xFE: return 0x0163;  // Ţ ţ
        case 0xC3: return 0x0102; case 0xE3: return 0x0103;  // Ă ă
        case 0xC2: return 0x00C2; case 0xE2: return 0x00E2;  // Â â
        case 0xCE: return 0x00CE; case 0xEE: return 0x00EE;  // Î î
        default: return c < 0x80 ? c : 0x20;
    }
}
void append_cp(std::string& s, char32_t cp) {
    if (cp < 0x80) s.push_back(static_cast<char>(cp));
    else if (cp < 0x800) {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}
bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int hexval(char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }
}  // namespace

void rtf_text_append(std::string_view r, std::string& out, size_t max_out) {
    // Destinations whose content is not document text.
    static const std::string_view kSkip[] = {"fonttbl", "colortbl", "stylesheet", "info", "pict", "object",
                                             "header", "footer", "themedata", "colorschememapping",
                                             "datastore", "latentstyles", "generator", "listtable",
                                             "listoverridetable", "rsidtbl", "xmlnstbl", "fldinst"};
    std::string plain;
    std::vector<int> skip_stack{0};  // per group: 1 = skipping
    int uc_skip = 0;                  // chars to skip after \uN (fallback representation)
    for (size_t i = 0; i < r.size() && plain.size() < max_out * 2; ++i) {
        const char c = r[i];
        const bool skipping = skip_stack.back() != 0;
        if (c == '{') { skip_stack.push_back(skip_stack.back()); continue; }
        if (c == '}') { if (skip_stack.size() > 1) skip_stack.pop_back(); continue; }
        if (c == '\\' && i + 1 < r.size()) {
            const char n = r[i + 1];
            if (n == '\'' && i + 3 < r.size() && is_hex(r[i + 2]) && is_hex(r[i + 3])) {
                if (!skipping && uc_skip == 0) append_cp(plain, cp1250(static_cast<unsigned char>(hexval(r[i + 2]) * 16 + hexval(r[i + 3]))));
                else if (uc_skip > 0) --uc_skip;
                i += 3;
                continue;
            }
            if (n == '*') { skip_stack.back() = 1; ++i; continue; }  // \* = ignorable destination
            if (n == '\\' || n == '{' || n == '}') { if (!skipping) plain.push_back(n); ++i; continue; }
            if (!std::isalpha(static_cast<unsigned char>(n))) { if (!skipping && n == '~') plain.push_back(' '); ++i; continue; }
            size_t j = i + 1;
            while (j < r.size() && std::isalpha(static_cast<unsigned char>(r[j]))) ++j;
            const std::string_view word = r.substr(i + 1, j - i - 1);
            bool neg = false;
            if (j < r.size() && r[j] == '-') { neg = true; ++j; }
            long num = 0;
            bool has_num = false;
            while (j < r.size() && std::isdigit(static_cast<unsigned char>(r[j]))) { num = num * 10 + (r[j] - '0'); ++j; has_num = true; }
            if (neg) num = -num;
            if (j < r.size() && r[j] == ' ') ++j;  // delimiter space belongs to the control word
            i = j - 1;
            if (std::find(std::begin(kSkip), std::end(kSkip), word) != std::end(kSkip)) { skip_stack.back() = 1; continue; }
            if (skipping) continue;
            if (word == "u" && has_num) {
                append_cp(plain, static_cast<char32_t>(num < 0 ? num + 65536 : num));
                uc_skip = 1;
            } else if (word == "par" || word == "line" || word == "tab" || word == "cell" || word == "row" || word == "sect") {
                plain.push_back(' ');
            }
            continue;
        }
        if (skipping) continue;
        if (c == '\r' || c == '\n') continue;
        if (uc_skip > 0) { --uc_skip; continue; }
        plain.push_back(c);
    }
    fold_append(plain, out, max_out);
}

void pdfinfo_meta_append(std::string_view s, std::string& out, size_t max_out) {
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string_view::npos) nl = s.size();
        std::string_view line = s.substr(pos, nl - pos);
        pos = nl + 1;
        for (std::string_view key : {"Title:", "Subject:", "Keywords:"}) {
            if (!line.starts_with(key)) continue;
            std::string_view v = line.substr(key.size());
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
            while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.remove_suffix(1);
            if (v.empty() || v == "(unspecified)" || v == "untitled") continue;
            fold_append(v, out, max_out);
            fold_append(" ", out, max_out);
        }
    }
}

FileKind sniff_kind(std::string_view h) {
    auto at = [&](size_t off, std::string_view sig) { return h.size() >= off + sig.size() && h.substr(off, sig.size()) == sig; };
    using namespace std::string_view_literals;
    if (at(0, "%PDF-")) return FileKind::Pdf;
    if (at(0, "PK\x03\x04"sv) || at(0, "PK\x05\x06"sv)) return FileKind::Zip;
    if (at(0, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1"sv)) return FileKind::Ole2;
    if (at(0, "{\\rtf")) return FileKind::Rtf;
    if (at(0, "MZ")) return FileKind::Exe;
    if (at(0, "\x89PNG\r\n\x1A\n"sv)) return FileKind::Png;
    if (at(0, "\xFF\xD8\xFF"sv)) return FileKind::Jpeg;
    if (at(0, "GIF87a") || at(0, "GIF89a")) return FileKind::Gif;
    if (at(0, "RIFF") && at(8, "WEBP")) return FileKind::Webp;
    if (at(0, "RIFF")) return FileKind::Riff;
    if (at(0, "BM")) return FileKind::Bmp;
    if (at(0, "Rar!\x1A\x07"sv)) return FileKind::Rar;
    if (at(0, "7z\xBC\xAF\x27\x1C"sv)) return FileKind::SevenZip;
    if (at(0, "\x1F\x8B"sv)) return FileKind::Gzip;
    if (at(4, "ftyp")) return FileKind::IsoMedia;
    if (at(0, "\x1A\x45\xDF\xA3"sv)) return FileKind::Matroska;
    if (at(0, "ID3")) return FileKind::Mp3;
    if (h.size() >= 2 && static_cast<unsigned char>(h[0]) == 0xFF && (static_cast<unsigned char>(h[1]) & 0xE0) == 0xE0)
        return FileKind::Mp3;
    if (at(0, "fLaC")) return FileKind::Flac;
    if (at(0, "OggS")) return FileKind::Ogg;
    if (at(0, "L\0\0\0\x01\x14\x02\0"sv)) return FileKind::Lnk;
    if (at(257, "ustar")) return FileKind::Tar;
    return FileKind::Unknown;
}

FileKind file_kind(const fs::path& file) {
    std::string head;
    if (!read_prefix(file, 512, head)) return FileKind::Unknown;
    return sniff_kind(head);
}

const char* kind_name(FileKind k) {
    switch (k) {
        case FileKind::Unknown: return "unknown";
        case FileKind::Pdf: return "pdf";
        case FileKind::Zip: return "zip";
        case FileKind::Ole2: return "ole2";
        case FileKind::Rtf: return "rtf";
        case FileKind::Exe: return "exe";
        case FileKind::Png: return "png";
        case FileKind::Jpeg: return "jpeg";
        case FileKind::Gif: return "gif";
        case FileKind::Webp: return "webp";
        case FileKind::Bmp: return "bmp";
        case FileKind::Rar: return "rar";
        case FileKind::SevenZip: return "7z";
        case FileKind::Gzip: return "gzip";
        case FileKind::Tar: return "tar";
        case FileKind::IsoMedia: return "iso-media";
        case FileKind::Matroska: return "matroska";
        case FileKind::Riff: return "riff";
        case FileKind::Mp3: return "mp3";
        case FileKind::Flac: return "flac";
        case FileKind::Ogg: return "ogg";
        case FileKind::Lnk: return "lnk";
    }
    return "?";
}

bool kind_agrees(std::string_view e, FileKind k) {
    using K = FileKind;
    auto any = [&](std::initializer_list<K> ks) { return std::find(ks.begin(), ks.end(), k) != ks.end(); };
    if (e == ".pdf") return k == K::Pdf;
    if (in_list(e, {".zip", ".docx", ".xlsx", ".pptx", ".odt", ".ods", ".odp", ".jar", ".apk"})) return k == K::Zip;
    if (e == ".doc") return any({K::Ole2, K::Rtf});
    if (in_list(e, {".xls", ".ppt", ".msi"})) return k == K::Ole2;
    if (e == ".rtf") return k == K::Rtf;
    if (in_list(e, {".exe", ".dll"})) return k == K::Exe;
    if (e == ".png") return k == K::Png;
    if (e == ".jpg" || e == ".jpeg") return k == K::Jpeg;
    if (e == ".gif") return k == K::Gif;
    if (e == ".webp") return k == K::Webp;
    if (e == ".bmp") return k == K::Bmp;
    if (e == ".rar") return k == K::Rar;
    if (e == ".7z") return k == K::SevenZip;
    if (in_list(e, {".gz", ".tgz"})) return k == K::Gzip;
    if (e == ".tar") return k == K::Tar;
    if (in_list(e, {".mp4", ".m4v", ".mov", ".m4a", ".heic", ".heif", ".3gp"})) return k == K::IsoMedia;
    if (in_list(e, {".mkv", ".webm"})) return k == K::Matroska;
    if (in_list(e, {".avi", ".wav"})) return k == K::Riff;
    if (e == ".mp3") return k == K::Mp3;
    if (e == ".flac") return k == K::Flac;
    if (in_list(e, {".ogg", ".opus"})) return k == K::Ogg;
    if (e == ".lnk") return k == K::Lnk;
    return true;
}

Extracted extract_text(const fs::path& file, std::string_view ext, const ExtractOptions& opt) {
    Extracted r;
    if (ext == ".pdf") return extract_pdf(file, opt);
    const bool plain = is_plain_ext(ext), zip = is_zip_ext(ext), legacy = is_legacy_office(ext);
    const bool rtf = ext == ".rtf";
    if (!plain && !zip && !legacy && !rtf) return r;  // Unsupported

    std::error_code ec;
    const uint64_t size = fs::file_size(file, ec);
    if (ec) { r.status = ExtractStatus::Failed; return r; }
    if (zip && size > opt.max_zip_bytes) return r;  // too big to open cheaply: name only

    r.text.reserve(opt.max_text);
    if (zip) {
        if (!zip_file_text_append(file, size, r.text, opt.max_text, ext != ".zip", opt.meta ? &r.meta : nullptr)) {
            r.status = ExtractStatus::Failed;
            return r;
        }
    } else {
        std::string bytes;
        if (!read_prefix(file, plain ? opt.max_text * 2 : opt.max_scan_bytes, bytes)) {
            r.status = ExtractStatus::Failed;
            return r;
        }
        if (rtf) rtf_text_append(bytes, r.text, opt.max_text);
        else if (plain) fold_append(bytes, r.text, opt.max_text);
        else binary_strings_append(bytes, r.text, opt.max_text);
    }
    r.status = ExtractStatus::Ok;
    return r;
}

}  // namespace fsolve
