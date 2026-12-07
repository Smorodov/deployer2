#include "../fuzzy_disk_interval_index.hpp"
#include <iostream>
#include <limits>
int main() {
    FuzzyDiskIntervalIndex index(2u * 1024u * 1024u, 4096);
    if (!index.error().empty()) { std::cerr << index.error() << '\n'; return 1; }
    if (!index.accept(10, 5)) return 2;
    if (index.accept(12, 2)) return 3;
    if (index.accept(9, 2)) return 4;
    if (!index.accept(15, 3)) return 5;
    if (!index.accept(65530, 20)) return 6;
    if (index.accept(65540, 1)) return 7;
    if (index.accept(2u * 1024u * 1024u - 1, 2)) return 8;
    if (!index.accept(1000000, 1)) return 9;
    // Cache-size page rounding must reject overflow without throwing or allocating.
    FuzzyDiskIntervalIndex invalidCache(1, std::numeric_limits<size_t>::max());
    if (invalidCache.error().empty()) return 10;
    std::cout << "FUZZY_DISK_INTERVAL_INDEX_STAGE38=SUCCESS\n";
    return 0;
}
