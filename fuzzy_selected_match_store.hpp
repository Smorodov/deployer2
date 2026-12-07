#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

// Bounded-memory external sorter for accepted, non-overlapping FUZZY matches.
// The final spool is ordered by source byte offset and can be replayed backwards.
class FuzzySelectedMatchStore {
public:
    using Consumer = std::function<bool(size_t, size_t)>;
    struct Record { uint64_t start; uint64_t length; };
    explicit FuzzySelectedMatchStore(size_t memoryLimitBytes = 1024u * 1024u);
    ~FuzzySelectedMatchStore();
    FuzzySelectedMatchStore(const FuzzySelectedMatchStore&) = delete;
    FuzzySelectedMatchStore& operator=(const FuzzySelectedMatchStore&) = delete;
    bool add(size_t byteStart, size_t byteLength);
    bool finish();
    bool forEachReverse(const Consumer& consume);
    bool forEachForward(const Consumer& consume);
    size_t count() const noexcept { return count_; }
    const std::string& error() const noexcept { return error_; }
private:
    bool flushRun();
    bool compactRuns();
    size_t capacity_ = 1;
    std::vector<Record> buffer_;
    std::vector<std::FILE*> runs_;
    std::FILE* sorted_ = nullptr;
    size_t count_ = 0;
    bool finished_ = false;
    std::string error_;
};
