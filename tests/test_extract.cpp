#include "check.hpp"
#include "extract.hpp"
#include "miniz.h"
#include <cstring>
#include <initializer_list>
#include <utility>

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
    zip_text_append(buf, len, out, 100000, false);
    mz_free(buf);
    CHECK(out.find("programare functionala in haskell") != std::string::npos);
    CHECK(out.find("putstrln") != std::string::npos);
    CHECK(out.find("src/main.hs") != std::string::npos);
    CHECK(out.find("blob.bin") != std::string::npos);
    CHECK(out.find("fork") == std::string::npos);
}

namespace {
// Builds a zip in memory from (name, content) pairs.
std::string make_zip(std::initializer_list<std::pair<const char*, const char*>> entries) {
    mz_zip_archive z{};
    mz_zip_writer_init_heap(&z, 0, 0);
    for (const auto& [n, c] : entries) mz_zip_writer_add_mem(&z, n, c, std::strlen(c), MZ_DEFAULT_COMPRESSION);
    void* buf = nullptr;
    size_t len = 0;
    mz_zip_writer_finalize_heap_archive(&z, &buf, &len);
    mz_zip_writer_end(&z);
    std::string r(static_cast<const char*>(buf), len);
    mz_free(buf);
    return r;
}
const std::initializer_list<std::pair<const char*, const char*>> kDocxParts = {
    {"[Content_Types].xml", "<Types xmlnsjunk=\"x\">Override</Types>"},
    {"word/styles.xml", "<w:styles xmlnsjunk=\"y\">Calibri</w:styles>"},
    {"word/document.xml", "<w:document><w:p><w:t>Sisteme de operare</w:t></w:p></w:document>"},
};
}  // namespace

TEST(extract_office_zip_reads_only_content_parts) {
    const std::string z = make_zip(kDocxParts);
    std::string out;
    zip_text_append(z.data(), z.size(), out, 100000, true);
    CHECK(out.find("sisteme de operare") != std::string::npos);
    CHECK(out.find("xmlnsjunk") == std::string::npos);
    CHECK(out.find("styles") == std::string::npos);
    CHECK(out.find("content_types") == std::string::npos);
}

TEST(extract_plain_zip_strips_markup_of_xml_entries) {
    const std::string z = make_zip({{"a.xml", "<p>Haskell</p>"}});
    std::string out;
    zip_text_append(z.data(), z.size(), out, 100000, false);
    CHECK(out.find("haskell") != std::string::npos);
    CHECK(out.find("<p>") == std::string::npos);
    CHECK(out.find("a.xml") != std::string::npos);
}

TEST(extract_odf_breaks_words_at_spaces_tabs_cells) {
    std::string out;
    strip_xml_append("<text:p>a<text:s/>b<text:line-break/>c<text:tab/>d</text:p>"
                     "<table:table-cell>e</table:table-cell><table:table-cell>f</table:table-cell>",
                     out, 1000);
    CHECK(out.find("a b c d") != std::string::npos);
    CHECK(out.find("e f") != std::string::npos);
}

TEST(extract_docx_file_via_extract_text) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "curs.docx", make_zip(kDocxParts));
    ExtractOptions o;
    auto r = extract_text(t.path / "curs.docx", ".docx", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.find("sisteme de operare") != std::string::npos);
    CHECK(r.text.find("xmlnsjunk") == std::string::npos);
}

TEST(extract_reads_beginning_of_huge_docx_body) {
    std::string body = "<w:document><w:p><w:t>Programare functionala Haskell</w:t></w:p>";
    const std::string filler = "<w:p><w:t>filler</w:t></w:p>";
    while (body.size() < 1500000) body += filler;
    body += "</w:document>";
    mz_zip_archive z{};
    mz_zip_writer_init_heap(&z, 0, 0);
    mz_zip_writer_add_mem(&z, "word/document.xml", body.data(), body.size(), MZ_DEFAULT_COMPRESSION);
    void* buf = nullptr;
    size_t len = 0;
    mz_zip_writer_finalize_heap_archive(&z, &buf, &len);
    mz_zip_writer_end(&z);
    std::string out;
    zip_text_append(buf, len, out, 65536, true);
    mz_free(buf);
    CHECK(out.find("programare functionala haskell") != std::string::npos);
    CHECK(out.size() <= 65536);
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

TEST(extract_binary_strings_utf16_text_not_crowded_out_by_junk) {
    std::string b;
    unsigned x = 12345;
    for (int i = 0; i < 70 * 1024; ++i) {
        x = x * 1103515245u + 12345u;
        b.push_back(static_cast<char>(0x20 + ((x >> 16) % 95)));
    }
    b.push_back('\0');
    for (char c : std::string("Sisteme de operare")) {
        b.push_back(c);
        b.push_back('\0');
    }
    std::string out;
    binary_strings_append(b, out, 64 * 1024);
    CHECK(out.find("sisteme de operare") != std::string::npos);
}

TEST(extract_binary_strings_rejects_symbol_and_vowelless_runs) {
    std::string out;
    binary_strings_append(std::string("\x01" "#$%&*()_+=-\x02" "bcdfgh\x03" "ab12345678\x04" "Haskell\x05", 38), out, 1000);
    CHECK(out.find("haskell") != std::string::npos);
    CHECK(out.find("bcdfgh") == std::string::npos);
    CHECK(out.find("#$%") == std::string::npos);
    CHECK(out.find("12345678") == std::string::npos);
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

static const char* const kMiniPdf =
    "%PDF-1.4\n"
    "1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n"
    "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
    "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 100]/Contents 4 0 R"
    "/Resources<</Font<</F1 5 0 R>>>>>>endobj\n"
    "4 0 obj<</Length 48>>stream\n"
    "BT /F1 12 Tf 10 50 Td (Sisteme de operare) Tj ET\n"
    "endstream endobj\n"
    "5 0 obj<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>endobj\n"
    "trailer<</Root 1 0 R>>\n%%EOF\n";

TEST(extract_pdf_via_pdftotext) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "so.pdf", kMiniPdf);
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";  // on PATH on this machine
    auto r = extract_text(t.path / "so.pdf", ".pdf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.find("sisteme de operare") != std::string::npos);
}

TEST(extract_pdf_with_non_ansi_file_name) {
    tst::TempDir t("extract");
    const fs::path p = t.path / L"so_\u0103\u021b\u0219.pdf";
    tst::write_file(p, kMiniPdf);
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";
    auto r = extract_text(p, ".pdf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.find("sisteme de operare") != std::string::npos);
}

TEST(extract_pdf_unopenable_is_failed_not_cached) {
    tst::TempDir t("extract");
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";
    auto r = extract_text(t.path / "missing.pdf", ".pdf", o);
    CHECK(r.status == ExtractStatus::Failed);
}

TEST(extract_pdf_not_a_pdf_is_ok_and_cacheable) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "fake.pdf", "this is not a pdf at all");
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";
    auto r = extract_text(t.path / "fake.pdf", ".pdf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.empty());
}

TEST(extract_rtf_drops_control_words_and_decodes_escapes) {
    std::string out;
    rtf_text_append("{\\rtf1\\ansi\\ansicpg1250{\\fonttbl{\\f0 Calibri;}}{\\*\\generator Riched20;}"
                    "\\f0\\fs22 Laborator\\par Sisteme de operare: proces\\'ba copil\\par "
                    "Probabilit\\u259?\\'fei}",
                    out, 1000);
    CHECK(out.find("laborator") != std::string::npos);
    CHECK(out.find("sisteme de operare") != std::string::npos);
    CHECK(out.find("procesa copil") == std::string::npos);
    CHECK(out.find("process copil") != std::string::npos);  // \'ba = s-cedilla
    CHECK(out.find("probabilitati") != std::string::npos);  // \u259 = a-breve, ? skipped, \'fe = t-cedilla
    CHECK(out.find("calibri") == std::string::npos);
    CHECK(out.find("riched") == std::string::npos);
    CHECK(out.find("fs22") == std::string::npos);
}

TEST(extract_rtf_file_via_extract_text) {
    tst::TempDir t("extract");
    tst::write_file(t.path / "a.rtf", "{\\rtf1 Programare functionala in Haskell}");
    ExtractOptions o;
    auto r = extract_text(t.path / "a.rtf", ".rtf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.find("programare functionala in haskell") != std::string::npos);
}

TEST(extract_office_metadata_only_on_request) {
    tst::TempDir t("extract");
    const std::string z = make_zip({{"word/document.xml", "<w:p><w:t>Corp</w:t></w:p>"},
                                    {"docProps/core.xml", "<cp:coreProperties><dc:title>Algoritmi Fundamentali</dc:title>"
                                                          "<cp:keywords>grafuri</cp:keywords></cp:coreProperties>"}});
    tst::write_file(t.path / "a.docx", z);
    ExtractOptions o;
    auto r = extract_text(t.path / "a.docx", ".docx", o);
    CHECK(r.meta.empty());
    CHECK(r.text.find("algoritmi") == std::string::npos);  // metadata never enters the scored text
    o.meta = true;
    r = extract_text(t.path / "a.docx", ".docx", o);
    CHECK(r.meta.find("algoritmi fundamentali") != std::string::npos);
    CHECK(r.meta.find("grafuri") != std::string::npos);
    CHECK(r.text.find("corp") != std::string::npos);
}

TEST(extract_pdfinfo_output_parsing) {
    std::string out;
    pdfinfo_meta_append("Title:           Tema Laborator 5 \xE2\x80\x93 explica\xC8\x9Bii\r\nSubject:         (unspecified)\n"
                        "Keywords:        grafuri, BFS\nProducer:        ReportLab\n",
                        out, 1000);
    CHECK(out.find("tema laborator 5") != std::string::npos);
    CHECK(out.find("explicatii") != std::string::npos);
    CHECK(out.find("grafuri") != std::string::npos);
    CHECK(out.find("unspecified") == std::string::npos);
    CHECK(out.find("reportlab") == std::string::npos);
}

TEST(extract_pdf_metadata_via_pdfinfo) {
    tst::TempDir t("extract");
    std::string pdf = kMiniPdf;
    pdf.replace(pdf.find("trailer<</Root 1 0 R>>"), 22,
                "6 0 obj<</Title(Curs Algoritmi Fundamentali)>>endobj\ntrailer<</Root 1 0 R/Info 6 0 R>>");
    tst::write_file(t.path / "c.pdf", pdf);
    ExtractOptions o;
    o.pdftotext = L"pdftotext.exe";
    o.pdfinfo = L"pdfinfo.exe";
    o.meta = true;
    auto r = extract_text(t.path / "c.pdf", ".pdf", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.meta.find("curs algoritmi fundamentali") != std::string::npos);
}

TEST(extract_corrupt_and_empty_files_never_fail_permanently) {
    tst::TempDir t("extract");
    ExtractOptions o;
    tst::write_file(t.path / "bad.docx", "PK\x03\x04 truncated garbage");
    auto r = extract_text(t.path / "bad.docx", ".docx", o);
    CHECK(r.status == ExtractStatus::Ok);  // judged by name, verdict cacheable
    CHECK(r.text.empty());
    tst::write_file(t.path / "empty.txt", "");
    r = extract_text(t.path / "empty.txt", ".txt", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.empty());
    tst::write_file(t.path / "bad.rtf", "{\\rtf1 {{{{ \\'zz \\u");
    r = extract_text(t.path / "bad.rtf", ".rtf", o);
    CHECK(r.status == ExtractStatus::Ok);
    tst::write_file(t.path / "bad.doc", std::string(100, '\0'));
    r = extract_text(t.path / "bad.doc", ".doc", o);
    CHECK(r.status == ExtractStatus::Ok);
    CHECK(r.text.empty());
}
