#include "check.hpp"
#include <cstring>
#include <exception>

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : "";
    int run = 0;
    for (const auto& c : tst::registry()) {
        if (*filter && !std::strstr(c.name, filter)) continue;
        const int before = tst::failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            std::printf("  FAIL %s: exception: %s\n", c.name, e.what());
            ++tst::failures();
        }
        std::printf("%s %s\n", tst::failures() == before ? "ok  " : "FAIL", c.name);
        ++run;
    }
    std::printf("\n%d tests, %d failed checks\n", run, tst::failures());
    return (tst::failures() == 0 && run > 0) ? 0 : 1;
}
