#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fsolve {

// Files FileSolver would not move on its own but has a suggestion for (review.tsv,
// append-only, so the watcher and a CLI command can both write it):
//   add       ID TIME PATH SIZE MTIME LABEL REL CONFIDENCE TIER SOURCE REASON ALTERNATIVES VERSION
//   resolved  ID TIME accepted|rejected|gone DETAIL
struct ReviewItem {
    std::string id, time;
    std::filesystem::path path;   // where the file was when queued
    uint64_t size = 0, mtime = 0;
    std::string label;            // proposed subject ("" = no single proposal)
    std::filesystem::path rel;    // its folder, relative to root ("" = none)
    double confidence = 0;
    std::string tier;             // propose | ambiguous | no-text
    std::string source;           // semantic | ai
    std::string reason;
    std::string alternatives;     // "AF 0.41, SD 0.38"
    std::string version;          // algorithm/model versions that produced it
    std::string status = "open";  // open | accepted | rejected | gone
    std::string detail;
};

class ReviewQueue {
public:
    explicit ReviewQueue(std::filesystem::path file);
    // Adds the item unless an open one exists for the same path, size and mtime.
    // Fills item.id/time. Returns false if it was already queued (or unwritable).
    bool add(ReviewItem& item);
    std::vector<ReviewItem> items() const;  // all, oldest first, with their final status
    std::vector<ReviewItem> open_items() const;
    bool find(const std::string& id, ReviewItem& out) const;
    bool resolve(const std::string& id, const std::string& status, const std::string& detail);

private:
    std::filesystem::path file_;
};

// The user's corrections (corrections.tsv): what a file really is. Kept apart
// from the seen cache and the review queue: those are processing state, this is
// knowledge. Only the content hash, the file name and a short list of
// characteristic terms are stored, never the document text.
//   add     ID TIME NAME HASH PREDICTED LABEL REL REASON VERSION TERMS
//   forget  ID TIME
struct Correction {
    std::string id, time, name;
    uint64_t hash = 0;
    std::string predicted;        // what FileSolver said ("-" = nothing)
    std::string label;            // what the user chose
    std::filesystem::path rel;    // its folder, relative to root
    std::string reason, version, terms;  // terms: encode_terms() of the top terms
};

class Corrections {
public:
    explicit Corrections(std::filesystem::path file);
    bool add(Correction& c);  // fills id/time; a newer correction of the same content wins
    std::vector<Correction> list() const;  // active (not forgotten), oldest first
    bool find_hash(uint64_t hash, Correction& out) const;  // newest active correction for that content
    bool forget(const std::string& id);
    bool empty() const { return list().empty(); }

private:
    std::filesystem::path file_;
};

}  // namespace fsolve
