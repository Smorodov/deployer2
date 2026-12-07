#pragma once
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

// Disk-backed occupancy bitmap. One bit represents one source byte.
// A small page cache keeps memory independent of the number of accepted ranges.
class FuzzyDiskIntervalIndex {
public:
    explicit FuzzyDiskIntervalIndex(size_t sourceSize, size_t cacheBytes = 64u * 1024u);
    ~FuzzyDiskIntervalIndex();
    FuzzyDiskIntervalIndex(const FuzzyDiskIntervalIndex&) = delete;
    FuzzyDiskIntervalIndex& operator=(const FuzzyDiskIntervalIndex&) = delete;
    bool accept(size_t byteStart, size_t byteLength);
    const std::string& error() const noexcept { return error_; }
private:
    bool loadPage(size_t page);
    bool flushPage();
    bool bitAt(size_t offset, bool& value);
    bool setBit(size_t offset);
    std::FILE* file_ = nullptr;
    size_t sourceSize_ = 0, cacheBytes_ = 0, page_ = static_cast<size_t>(-1);
    std::vector<unsigned char> cache_;
    bool dirty_ = false;
    std::string error_;
};
