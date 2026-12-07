#pragma once

#include "deployer_core.hpp"
#include <cstddef>
#include <functional>
#include <cstdio>
#include <vector>

// Bounded-memory external ordering for FUZZY candidates.
// Records are ordered exactly like the legacy in-memory matcher: score, then byte offset.
class FuzzyCandidateSorter {
public:
    using Consumer = std::function<bool(const BuiltinFuzzyMatch&)>;
    explicit FuzzyCandidateSorter(size_t memoryLimitBytes = 4u * 1024u * 1024u);
    ~FuzzyCandidateSorter();
    FuzzyCandidateSorter(const FuzzyCandidateSorter&) = delete;
    FuzzyCandidateSorter& operator=(const FuzzyCandidateSorter&) = delete;
    bool add(const BuiltinFuzzyMatch& candidate);
    bool finish(const Consumer& consume);
    const std::string& error() const noexcept { return error_; }
    size_t runCount() const noexcept { return runs_.size(); }
private:
    bool flushRun();
    bool compactRuns();
    size_t capacity_;
    std::vector<BuiltinFuzzyMatch> buffer_;
    std::vector<std::FILE*> runs_;
    std::string error_;
    bool finished_ = false;
};
