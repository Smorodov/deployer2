#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include <utility>
#include <functional>

// Incremental byte-exact matcher (KMP). Feed arbitrary chunks; matches crossing
// chunk boundaries are reported. Matches are non-overlapping, matching the
// historical PATCH EXACT semantics.
class ExactStreamMatcher {
public:
    explicit ExactStreamMatcher(std::string pattern)
        : pattern_(std::move(pattern)), prefix_(pattern_.size(), 0) {
        if (pattern_.empty()) return;
        for (size_t i = 1, j = 0; i < pattern_.size(); ++i) {
            while (j > 0 && pattern_[i] != pattern_[j]) j = prefix_[j - 1];
            if (pattern_[i] == pattern_[j]) ++j;
            prefix_[i] = j;
        }
    }

    bool valid() const noexcept { return !pattern_.empty(); }
    size_t bytesProcessed() const noexcept { return offset_; }

    // Callback overload lets callers consume match offsets immediately without
    // forcing the matcher to own an ever-growing result vector.
    template <typename MatchCallback>
    void feed(const char* data, size_t size, MatchCallback&& onMatch) {
        if (!valid() || (!data && size != 0)) return;
        for (size_t i = 0; i < size; ++i, ++offset_) {
            while (matched_ > 0 && data[i] != pattern_[matched_])
                matched_ = prefix_[matched_ - 1];
            if (data[i] == pattern_[matched_]) ++matched_;
            if (matched_ == pattern_.size()) {
                std::invoke(onMatch, offset_ + 1 - pattern_.size());
                matched_ = 0; // preserve non-overlapping occurrence semantics
            }
        }
    }

    void feed(const char* data, size_t size, std::vector<size_t>& matches) {
        feed(data, size, [&matches](size_t position) { matches.push_back(position); });
    }

private:
    std::string pattern_;
    std::vector<size_t> prefix_;
    size_t offset_ = 0;
    size_t matched_ = 0;
};
