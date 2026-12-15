#pragma once
#include "config.hpp"
#include "matcher.hpp"
#include <string_view>
#include <vector>

namespace fsolve {

struct Decision {
    int subject = -1;         // index into Config::subjects; -1 = not uni material
    int best = 0;
    int second = 0;
    std::vector<int> scores;  // per subject
};

// Holds a reference to `cfg`: the Config must outlive the Classifier.
class Classifier {
public:
    explicit Classifier(const Config& cfg);
    // name: folded file stem; ext: lowercase extension with dot; text: folded content.
    Decision classify(std::string_view name, std::string_view ext, std::string_view text) const;

private:
    struct Hit { int subject; int weight; };
    const Config& cfg_;
    Matcher text_, name_;
    std::vector<Hit> text_hits_, name_hits_;  // indexed by Matcher pattern id
};

}  // namespace fsolve
