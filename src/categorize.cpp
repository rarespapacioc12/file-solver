#include "categorize.hpp"
#include <algorithm>

namespace fsolve {

Categorizer::Categorizer(const Config& cfg) : cfg_(cfg) {
    for (int c = 0; c < static_cast<int>(cfg.categories.size()); ++c)
        for (const Keyword& k : cfg.categories[c].names) {
            names_.add(k.pattern, k.prefix, k.suffix);
            owner_.push_back(c);
        }
    names_.build();
}

int Categorizer::categorize(std::string_view name, std::string_view ext) const {
    std::vector<char> named(cfg_.categories.size(), 0);
    names_.scan(name, [&](int id) { named[owner_[id]] = 1; });
    for (int c = 0; c < static_cast<int>(cfg_.categories.size()); ++c) {
        const Category& cat = cfg_.categories[c];
        const bool ext_ok = std::any_of(cat.exts.begin(), cat.exts.end(),
                                        [&](const std::string& e) { return e == "*" || (!ext.empty() && e == ext); });
        if (!cat.names.empty()) {
            if (named[c] && (cat.exts.empty() || ext_ok)) return c;
        } else if (ext_ok) {
            return c;
        }
    }
    return -1;
}

}  // namespace fsolve
