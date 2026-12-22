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
    uint64_t max_zip_bytes = 512ull << 20;  // bigger archives/office files: name only (read via random access)
    uint64_t max_scan_bytes = 4ull << 20;  // bytes scanned in legacy binary files (and RTF)
    // Metadata (title, subject, keywords) into Extracted::meta. PDFs need pdfinfo
    // (empty path = no PDF metadata); Office/ODF metadata comes from the container.
    bool meta = false;
    std::filesystem::path pdfinfo;
    size_t max_meta = 2048;
};

// Unsupported: type we don't read (classify by name only).
// Failed: transient problem (timeout, read error); don't cache the verdict.
enum class ExtractStatus { Ok, Unsupported, Failed };

struct Extracted {
    ExtractStatus status = ExtractStatus::Unsupported;
    std::string text;  // folded
    std::string meta;  // folded title/subject/keywords (only with ExtractOptions::meta); never scored by Classifier
};

// Bumped whenever extraction output changes (invalidates cached term vectors).
inline constexpr int kExtractorVersion = 2;

// What a file really is, judged by its first bytes (magic numbers), never by
// running or fully parsing it.
enum class FileKind {
    Unknown, Pdf, Zip, Ole2, Rtf, Exe, Png, Jpeg, Gif, Webp, Bmp, Rar, SevenZip, Gzip, Tar,
    IsoMedia,  // ftyp box: mp4, mov, m4a, heic
    Matroska, Riff, Mp3, Flac, Ogg, Lnk,
};
FileKind sniff_kind(std::string_view head);  // head: the first bytes of the file (512 are enough)
FileKind file_kind(const std::filesystem::path& file);  // Unknown if unreadable
const char* kind_name(FileKind k);
// False only when the extension promises a binary format whose signature the
// content contradicts (".jpg" that is really an exe). Extensions without a
// known signature (text, code, csv, ...) always agree.
bool kind_agrees(std::string_view ext, FileKind k);

Extracted extract_text(const std::filesystem::path& file, std::string_view ext, const ExtractOptions& opt);
std::string lower_ext(const std::filesystem::path& p);

// Building blocks, exposed for tests. All append folded text, bounded by max_out.
void strip_xml_append(std::string_view xml, std::string& out, size_t max_out);
// office=true: office containers (docx/pptx/xlsx/odt...): only content parts are read, names are not added.
// office=false: plain zip: entry names plus plain-text entries (xml/html stripped of markup).
// meta (optional): receives folded docProps/core.xml (OOXML) or meta.xml (ODF) text.
void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out, bool office,
                     std::string* meta = nullptr);
// RTF: control words and groups like \fonttbl dropped, \'xx (cp1252/1250 Romanian) and \uN decoded.
void rtf_text_append(std::string_view rtf, std::string& out, size_t max_out);
// "Title: ...\nSubject: ...\nKeywords: ..." lines of pdfinfo output -> folded text.
void pdfinfo_meta_append(std::string_view pdfinfo_out, std::string& out, size_t max_out);
void binary_strings_append(std::string_view bytes, std::string& out, size_t max_out);

}  // namespace fsolve
