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
// office=true: office containers (docx/pptx/xlsx/odt...): only content parts are read, names are not added.
// office=false: plain zip: entry names plus plain-text entries (xml/html stripped of markup).
void zip_text_append(const void* data, size_t size, std::string& out, size_t max_out, bool office);
void binary_strings_append(std::string_view bytes, std::string& out, size_t max_out);

}  // namespace fsolve
