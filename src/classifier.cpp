#include "classifier.hpp"
#include <algorithm>
#include <cstdint>

namespace fsolve {
namespace {
constexpr uint8_t kMaxHitsPerKeyword = 3;
constexpr int kNameMultiplier = 2;

std::string display(const Keyword& k) { return k.prefix ? k.pattern + "*" : k.pattern; }
}  // namespace

Classifier::Classifier(const Config& cfg) : cfg_(cfg) {
    for (int s = 0; s < static_cast<int>(cfg.subjects.size()); ++s) {
        for (const Keyword& k : cfg.subjects[s].keywords) {
            if (k.name_only) {
                name_.add(k.pattern, k.prefix);
                name_hits_.push_back({s, k.weight, &k});
            } else {
                text_.add(k.pattern, k.prefix);
                text_hits_.push_back({s, k.weight, &k});
            }
        }
    }
    text_.build();
    name_.build();
}

Decision Classifier::classify(std::string_view name, std::string_view ext, std::string_view text,
                              std::vector<HitInfo>* explain) const {
    Decision d;
    d.scores.assign(cfg_.subjects.size(), 0);
    d.anchored.assign(cfg_.subjects.size(), false);

    std::vector<uint8_t> hits(text_hits_.size(), 0);
    text_.scan(text, [&](int id) {
        if (hits[id] < kMaxHitsPerKeyword) {
            ++hits[id];
            d.scores[text_hits_[id].subject] += text_hits_[id].weight;
            if (text_hits_[id].kw->anchor) d.anchored[text_hits_[id].subject] = true;
        }
    });
    if (explain)
        for (size_t id = 0; id < hits.size(); ++id)
            if (hits[id])
                explain->push_back({text_hits_[id].subject, HitSource::Text, display(*text_hits_[id].kw), hits[id],
                                    hits[id] * text_hits_[id].weight, text_hits_[id].kw->anchor});

    std::fill(hits.begin(), hits.end(), 0);
    text_.scan(name, [&](int id) {
        if (!hits[id]) {
            hits[id] = 1;
            d.scores[text_hits_[id].subject] += kNameMultiplier * text_hits_[id].weight;
            if (text_hits_[id].kw->anchor) d.anchored[text_hits_[id].subject] = true;
        }
    });
    if (explain)
        for (size_t id = 0; id < hits.size(); ++id)
            if (hits[id])
                explain->push_back({text_hits_[id].subject, HitSource::Filename, display(*text_hits_[id].kw), 1,
                                    kNameMultiplier * text_hits_[id].weight, text_hits_[id].kw->anchor});

    std::vector<uint8_t> name_seen(name_hits_.size(), 0);
    name_.scan(name, [&](int id) {
        if (!name_seen[id]) {
            name_seen[id] = 1;
            d.scores[name_hits_[id].subject] += name_hits_[id].weight;
            if (name_hits_[id].kw->anchor) d.anchored[name_hits_[id].subject] = true;
        }
    });
    if (explain)
        for (size_t id = 0; id < name_seen.size(); ++id)
            if (name_seen[id])
                explain->push_back({name_hits_[id].subject, HitSource::Name, display(*name_hits_[id].kw), 1,
                                    name_hits_[id].weight, name_hits_[id].kw->anchor});

    if (!ext.empty())
        for (size_t s = 0; s < cfg_.subjects.size(); ++s)
            for (const auto& e : cfg_.subjects[s].exts)
                if (e == ext) {
                    d.scores[s] += cfg_.ext_weight;
                    if (explain)
                        explain->push_back({static_cast<int>(s), HitSource::Ext, e, 1, cfg_.ext_weight});
                }

    int best_i = -1;
    for (int s = 0; s < static_cast<int>(d.scores.size()); ++s) {
        const int v = d.scores[s];
        if (v > d.best) {
            d.second = d.best;
            d.best = v;
            best_i = s;
        } else if (v > d.second) {
            d.second = v;
        }
    }
    if (best_i >= 0 && d.best >= cfg_.min_score && d.best > d.second &&
        d.best >= cfg_.min_margin * d.second) {
        if (cfg_.subjects[best_i].keep || d.anchored[best_i]) d.subject = best_i;
        else d.no_anchor = best_i;
    }
    return d;
}

}  // namespace fsolve
