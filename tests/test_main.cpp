#include <chrono>
#include <cstdio>
#include <cstring>

#include "test.h"

namespace {
// Runs the tests whose names contain `filter` (all of them for null); of `parts` shares, only the `part`th (from 1).
int run(const char* filter, size_t part = 1, size_t parts = 1) {
    using namespace illyria::test;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);  // (a line at a time, so that a log shows how far a run has come)
    size_t ran = 0, nth = 0;
    for (const Case& c : registry()) {
        if (filter != nullptr && std::strstr(c.name, filter) == nullptr) continue;
        if (nth++ % parts != part - 1) continue;
        const int before = failures();
        const auto start = std::chrono::steady_clock::now();
        c.fn();
        ++ran;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        std::printf("%s %s %lld ms\n", failures() == before ? "PASS" : "FAIL", c.name, static_cast<long long>(ms));
    }
    std::printf("%zu tests, %d failed checks\n", ran, failures());
    return failures() == 0 ? 0 : 1;
}
}  // namespace

#ifdef __EMSCRIPTEN__
// This Emscripten's runtime never calls a main that takes arguments.
#ifdef ILLYRIA_TEST_FILTER
int main() { return run(ILLYRIA_TEST_FILTER); }  // (a build for one test, or a few: -DILLYRIA_TEST_FILTER=\"name\")
#else
int main() { return run(nullptr); }
#endif
#else
// An argument runs only the tests whose names contain it; "3/8" the third of eight shares, to run them side by side.
int main(int argc, char** argv) {
    unsigned part = 0, parts = 0;
    if (argc > 1 && std::sscanf(argv[1], "%u/%u", &part, &parts) == 2 && part >= 1 && part <= parts) return run(nullptr, part, parts);
    return run(argc > 1 ? argv[1] : nullptr);
}
#endif
