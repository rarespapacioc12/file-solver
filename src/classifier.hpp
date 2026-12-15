#pragma once
#include "config.hpp"
#include "matcher.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

struct Decision {
    int subject = -1;         // index into Config::subjects (may be a keep decoy); -1 = no subject won
    int best = 0;
    int second = 0;
    std::vector<int> scores;  // per subject
    std::vector<bool> anchored;  // per subject: at least one anchor keyword hit (text or file name)
    int no_anchor = -1;       // real subject that passed the thresholds but had no anchor hit (so no move)
};

// Where the points of one contributing keyword came from.
enum class HitSource {
    Text,      // keyword found in the file's text (weight per hit, capped)
    Filename,  // text keyword found in the file name (counted once, doubled)
    Name,      // `name` keyword found in the file name (counted once)
    Ext,       // the file extension is listed in the subject's `ext`
};

struct HitInfo {
    int subject = -1;
    HitSource source = HitSource::Text;
    std::string pattern;  // folded keyword ("graf*" for prefix keywords) or the extension
    int hits = 0;
    int points = 0;
    bool anchor = false;
};

// A real (non-keep) subject only wins if it passed min_score/min_margin AND at
// least one of its anchor keywords (`!` in the config) hit the text or the file
// name: generic terms add points but cannot move a file on their own. Decoys
// need no anchor. A blocked winner is not replaced by the runner-up.
// Holds a reference to `cfg`: the Config must outlive the Classifier.
class Classifier {
public:
    explicit Classifier(const Config& cfg);
    // name: folded file stem; ext: lowercase extension with dot; text: folded content.
    // If `explain` is given, every contributing keyword is appended to it.
    Decision classify(std::string_view name, std::string_view ext, std::string_view text,
                      std::vector<HitInfo>* explain = nullptr) const;

private:
    struct Hit { int subject; int weight; const Keyword* kw; };
    const Config& cfg_;
    Matcher text_, name_;
    std::vector<Hit> text_hits_, name_hits_;  // indexed by Matcher pattern id
};

}  // namespace fsolve
