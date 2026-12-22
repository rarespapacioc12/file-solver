#include "matcher.hpp"
#include <stdexcept>

namespace fsolve {

int Matcher::add(std::string_view pattern, bool prefix, bool suffix) {
    if (pattern.empty()) throw std::invalid_argument("empty pattern");
    raw_.emplace_back(pattern);
    pats_.push_back({static_cast<uint32_t>(pattern.size()), !suffix && is_word(pattern.front()),
                     !prefix && is_word(pattern.back())});
    return static_cast<int>(pats_.size()) - 1;
}

void Matcher::build() {
    // 1. Alphabet compression: class 0 = any char no pattern uses.
    cls_.fill(0);
    nclass_ = 1;
    for (const auto& s : raw_)
        for (unsigned char c : s)
            if (cls_[c] == 0) cls_[c] = static_cast<uint8_t>(nclass_++);
    const size_t nc = nclass_;

    // 2. Trie.
    std::vector<int32_t> go(nc, -1);
    std::vector<std::vector<uint32_t>> ends(1);
    for (uint32_t p = 0; p < raw_.size(); ++p) {
        size_t v = 0;
        for (unsigned char c : raw_[p]) {
            const size_t slot = v * nc + cls_[c];
            if (go[slot] < 0) {
                go[slot] = static_cast<int32_t>(ends.size());
                ends.emplace_back();
                go.resize(ends.size() * nc, -1);
            }
            v = static_cast<size_t>(go[slot]);
        }
        ends[v].push_back(p);
    }
    const size_t nodes = ends.size();
    if (nodes > 0xFFFF) throw std::length_error("too many keywords for a 16-bit DFA");

    // 3. BFS: failure links, full DFA transitions, merged outputs.
    std::vector<uint32_t> fail(nodes, 0), order;
    order.reserve(nodes);
    for (size_t c = 0; c < nc; ++c) {
        if (go[c] < 0) go[c] = 0;
        else order.push_back(static_cast<uint32_t>(go[c]));
    }
    for (size_t qi = 0; qi < order.size(); ++qi) {
        const uint32_t v = order[qi];
        if (fail[v] != 0)
            ends[v].insert(ends[v].end(), ends[fail[v]].begin(), ends[fail[v]].end());
        for (size_t c = 0; c < nc; ++c) {
            const size_t slot = v * nc + c;
            const int32_t via_fail = go[fail[v] * nc + c];
            if (go[slot] < 0) {
                go[slot] = via_fail;
            } else {
                fail[go[slot]] = static_cast<uint32_t>(via_fail);
                order.push_back(static_cast<uint32_t>(go[slot]));
            }
        }
    }

    // 4. Pack: 16-bit transitions, outputs in CSR layout.
    delta_.resize(go.size());
    for (size_t i = 0; i < go.size(); ++i) delta_[i] = static_cast<uint16_t>(go[i]);
    out_begin_.assign(nodes + 1, 0);
    outs_.clear();
    for (size_t v = 0; v < nodes; ++v) {
        out_begin_[v] = static_cast<uint32_t>(outs_.size());
        outs_.insert(outs_.end(), ends[v].begin(), ends[v].end());
    }
    out_begin_[nodes] = static_cast<uint32_t>(outs_.size());
}

}  // namespace fsolve
