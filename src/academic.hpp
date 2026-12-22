#pragma once
#include "config.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// The faculty folder as it really is on disk: the source of truth for which
// subject folders exist. No subject list is compiled in: creating a folder is
// enough for it to be discovered.
//
// Recognized layout (names compared folded, so case and diacritics don't matter):
//   <root>/AN 1 | Anul 2 | Year 3 | An III           -> year
//          /Semestrul 1 | Sem 2 | Semester 1         -> semester
//             /<Subject>                             -> subject (year, semester)
//          /<Subject>                                -> subject (year only)
//   <root>/<Subject>                                 -> subject (no year: non-standard)
//   any level /Optionale | Optional* | Facultativ* | Electiv*  -> a group: its
//          subfolders are subjects that keep whatever year/semester is known
struct AcademicSubject {
    std::string name;             // folder name, UTF-8
    std::filesystem::path rel;    // relative to the root
    int year = 0, semester = 0;   // 0 = unknown
    bool optional = false;        // found under an optional/elective group
    int config_subject = -1;      // index of the Config subject whose dest is this folder, -1 if none
    int files = 0;                // regular files below it (skipped folders excluded)
    std::vector<std::string> resource_types;  // "curs", "laborator", ... from its subfolder names
};

struct AcademicTree {
    std::filesystem::path root;
    bool root_exists = false;
    std::vector<AcademicSubject> subjects;
    std::vector<int> missing_config;  // Config subjects (not decoys) whose dest folder does not exist yet
    uint64_t fingerprint = 0;         // changes when a subject folder appears, disappears or is renamed

    // Index of the subject at `rel` (case-insensitive), or -1.
    int find(const std::filesystem::path& rel) const;
};

// 1..6 for year folder names ("an 2", "anul ii", "year 3"); 0 otherwise. Input folded.
int parse_year(std::string_view folded);
// 1..2(..3) for semester folder names ("semestrul 1", "sem ii", "semester 2"); 0 otherwise. Input folded.
int parse_semester(std::string_view folded);
bool is_optional_group(std::string_view folded);
// "curs", "laborator", "seminar", "proiect", "tema", "examen", "colocviu", "test" or "" for a folded name.
std::string resource_type(std::string_view folded);

// Read-only walk of cfg.root (hidden, link and skipped folders are not entered).
AcademicTree scan_academic(const Config& cfg);

// A destination proposed by anything other than the deterministic classifier
// (semantic ranker, AI) is valid only if it is a discovered subject folder or
// the dest of a configured subject. Returns the absolute folder, or empty.
std::filesystem::path valid_destination(const Config& cfg, const AcademicTree& tree, const std::filesystem::path& rel);

// What the user typed after --to: a configured code ("AF", any case), a
// discovered folder name ("Robotica", folded compare, must be unique) or a
// relative subject path. Fills label/rel and returns true if it names exactly
// one valid destination; otherwise `error` explains.
bool resolve_subject(const Config& cfg, const AcademicTree& tree, std::string_view text, std::string& label,
                     std::filesystem::path& rel, std::string& error);

}  // namespace fsolve
