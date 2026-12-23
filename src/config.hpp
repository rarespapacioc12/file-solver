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
    bool anchor = false;   // written as `!<weight>`: course-specific evidence (see Classifier)
    bool suffix = false;   // pattern was written with a leading '*' (category `name` lines only)
};

struct Subject {
    std::string code;                 // "AF", "PS", ...
    std::filesystem::path dest;       // relative to Config::root; empty for a decoy
    bool keep = false;                // decoy (`dest = keep`): competes in scoring, but its files stay put
    std::vector<std::string> exts;    // lowercase, with leading dot
    std::vector<Keyword> keywords;
};

// A Desktop category for files that are not uni material (`[category NAME]`).
// Categories are tried in file order; the first one that matches wins:
//  - with `name` patterns: a pattern must hit the file name, and if `ext` is
//    given the extension must be listed too;
//  - without `name` patterns: the extension must be listed (`ext = *` = any).
struct Category {
    std::string name;                 // the NAME of the section header
    std::filesystem::path dest;       // relative to Config::desktop
    std::vector<std::string> exts;    // lowercase, with leading dot; "*" = any extension
    std::vector<Keyword> names;       // file name patterns (weight unused)
};

// What happens to a file with no academic evidence at all.
enum class NonAcademic {
    Keep,     // stays in Downloads (default; the historical behaviour)
    Desktop,  // moved into the first matching [category] folder under Config::desktop
};

struct Config {
    std::filesystem::path root;
    std::filesystem::path downloads;  // empty = the user's Downloads known folder
    std::filesystem::path desktop;    // empty = the user's Desktop known folder
    std::filesystem::path pdftotext = L"pdftotext.exe";
    std::filesystem::path pdfinfo;    // empty = pdfinfo.exe next to pdftotext, if present (PDF titles)
    int min_score = 8;
    double min_margin = 1.5;
    int ext_weight = 10;
    std::vector<Subject> subjects;
    NonAcademic non_academic = NonAcademic::Keep;
    std::vector<Category> categories;

    // Semantic stage (local TF-IDF against the documents already in each subject
    // folder). It only runs for files the keyword classifier did not move, and
    // its verdicts go to the review queue unless semantic_auto_move = on.
    bool semantic = false;
    double semantic_min_similarity = 0.20;  // best cosine needed for a proposal
    double semantic_min_margin = 0.05;      // best minus runner-up needed, else "ambiguous"
    bool semantic_auto_move = false;        // move EVERY proposal without review (off: review first)
    bool semantic_auto_confident = false;   // move only proposals with confidence >= semantic_auto_confidence
    double semantic_auto_confidence = 0.85;
    int semantic_docs_per_subject = 150;    // documents read per subject folder for its profile

    // Optional LLM disambiguation of ambiguous semantic verdicts. Never moves a
    // file by itself: its answer is a review-queue proposal with a reason.
    std::string ai_provider = "none";       // none | openai (any OpenAI-compatible /chat/completions endpoint)
    std::string ai_endpoint;                // e.g. http://localhost:11434/v1/chat/completions (Ollama)
    std::string ai_model;
    std::string ai_api_key_env;             // NAME of the environment variable holding the key (never the key)
    unsigned ai_timeout_ms = 20000;
    size_t ai_max_input_chars = 6000;       // document excerpt sent to the model
    bool ai_allow_remote = false;           // a non-localhost endpoint needs ai_allow_remote = yes
};

// Throws std::runtime_error ("line N: ...") on malformed input.
Config parse_config(std::string_view text);
std::string read_text_file(const std::filesystem::path& file);  // throws if unreadable
inline Config load_config(const std::filesystem::path& file) { return parse_config(read_text_file(file)); }

// True for a non-empty relative path with no drive, no root and no "." or ".."
// component: joined to a base folder it can never point outside of it.
bool is_safe_relative(const std::filesystem::path& p);

// Case-insensitive, lexical (no junction resolution): is `inner` equal to or inside `outer`?
bool path_within(const std::filesystem::path& inner, const std::filesystem::path& outer);

// Checks the resolved folders (downloads/desktop filled in) so that no
// destination is the watched folder or inside it: the program must never
// process its own output. Returns an error message, or "" if all is well.
std::string check_folders(const Config& cfg);

}  // namespace fsolve
