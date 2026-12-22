#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// Multi-pattern matcher: Aho-Corasick compiled into a dense DFA over a
// compressed alphabet (only the characters used by patterns get their own
// column), with 16-bit states. Text and patterns must already be folded.
//
// A match only counts at word edges: an alphanumeric first/last pattern char
// must not touch [a-z0-9] in the text. A prefix pattern ("graf" added with
// prefix=true) skips the right-edge check, so it also matches "grafuri"; a
// suffix pattern ("setup" added with suffix=true) skips the left-edge check, so
// it also matches "chromesetup".
// Call build() once after all add() calls and before scan().
class Matcher {
public:
    int add(std::string_view pattern, bool prefix, bool suffix = false);
    void build();
    int size() const { return static_cast<int>(pats_.size()); }

    template <class OnMatch>
    void scan(std::string_view text, OnMatch&& on_match) const {
        uint32_t s = 0;
        const size_t n = text.size();
        const uint32_t nc = nclass_;
        for (size_t i = 0; i < n; ++i) {
            s = delta_[s * nc + cls_[static_cast<unsigned char>(text[i])]];
            for (uint32_t k = out_begin_[s], e = out_begin_[s + 1]; k < e; ++k) {
                const uint32_t id = outs_[k];
                const Pat& p = pats_[id];
                const size_t start = i + 1 - p.len;
                if (p.check_left && start > 0 && is_word(text[start - 1])) continue;
                if (p.check_right && i + 1 < n && is_word(text[i + 1])) continue;
                on_match(static_cast<int>(id));
            }
        }
    }

    static bool is_word(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

private:
    struct Pat { uint32_t len; bool check_left; bool check_right; };
    std::vector<std::string> raw_;
    std::vector<Pat> pats_;
    std::array<uint8_t, 256> cls_{};
    uint32_t nclass_ = 1;
    std::vector<uint16_t> delta_;      // nodes * nclass_ transitions
    std::vector<uint32_t> out_begin_;  // CSR offsets into outs_, size nodes + 1
    std::vector<uint32_t> outs_;       // pattern ids ending at each node
};

}  // namespace fsolve
