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
};

struct Subject {
    std::string code;                 // "AF", "PS", ...
    std::filesystem::path dest;       // relative to Config::root; empty for a decoy
    bool keep = false;                // decoy (`dest = keep`): competes in scoring, but its files stay put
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
