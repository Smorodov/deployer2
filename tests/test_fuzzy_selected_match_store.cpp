#include "../fuzzy_selected_match_store.hpp"
#include <iostream>
#include <vector>
#include <limits>
int main() {
    FuzzySelectedMatchStore store(64);
    for (size_t i = 0; i < 1000; ++i) {
        const size_t start = (999 - i) * 7;
        if (!store.add(start, 3)) { std::cerr << store.error() << '\n'; return 1; }
    }
    if (!store.finish()) { std::cerr << store.error() << '\n'; return 2; }
    if (store.count() != 1000) return 3;
    size_t expected = 999;
    if (!store.forEachReverse([&](size_t start, size_t length) {
        if (length != 3 || start != expected * 7) return false;
        if (expected) --expected;
        return true;
    })) { std::cerr << store.error() << '\n'; return 4; }
    if (expected != 0) return 5;
    FuzzySelectedMatchStore many(8);
    for (size_t i = 0; i < 5000; ++i) if (!many.add(5000 - i, 1)) { std::cerr << many.error() << '\n'; return 6; }
    if (!many.finish()) { std::cerr << many.error() << '\n'; return 7; }
    size_t seen = 0, previous = 0;
    if (!many.forEachForward([&](size_t start, size_t length) { if (length != 1 || (seen && start < previous)) return false; previous = start; ++seen; return true; })) { std::cerr << many.error() << '\n'; return 8; }
    if (seen != 5000) return 9;
    FuzzySelectedMatchStore invalid(64);
    if (invalid.add(std::numeric_limits<size_t>::max(), 1)) return 10;
    if (invalid.error().empty()) return 11;
    FuzzySelectedMatchStore zeroLength(64);
    if (zeroLength.add(10, 0)) return 12;
    std::cout << "FUZZY_SELECTED_MATCH_STORE_TESTS=PASSED\n";
    return 0;
}
