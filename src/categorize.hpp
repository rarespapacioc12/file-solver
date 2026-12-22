#pragma once
#include "config.hpp"
#include "matcher.hpp"
#include <string_view>
#include <vector>

namespace fsolve {

// Picks the Desktop category of a file that is not uni material, from its
// folded name and extension only (rules in Config::categories, first match
// wins). Deterministic: no content is read. Holds a reference to `cfg`.
class Categorizer {
public:
    explicit Categorizer(const Config& cfg);
    // name: folded file stem; ext: lowercase extension with dot (may be empty).
    // Returns an index into Config::categories, or -1 if no category matches.
    int categorize(std::string_view name, std::string_view ext) const;

private:
    const Config& cfg_;
    Matcher names_;
    std::vector<int> owner_;  // matcher pattern id -> category index
};

}  // namespace fsolve
