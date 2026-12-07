#include "../deployer_core.hpp"
#include "fuzzy_reference_matcher.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <iterator>

// Levenshtein distance with a diagonal band. Values above maxDistance are
// capped at maxDistance + 1; rows whose minimum already exceeds the limit stop early.
static size_t editDistanceBoundedReference(const std::vector<unsigned>& a, size_t aStart, size_t aLength,
                           const std::vector<unsigned>& b, size_t maxDistance,
                           std::vector<size_t>& previous, std::vector<size_t>& current) {
    const size_t limit = maxDistance + 1;
    if (aLength > b.size() + maxDistance || b.size() > aLength + maxDistance) return limit;

    // Scratch rows are owned by findFuzzyMatches and reused for every candidate.
    // This removes two heap allocations per candidate substring comparison.
    std::fill(previous.begin(), previous.end(), limit);
    std::fill(current.begin(), current.end(), limit);
    const size_t initialEnd = std::min(b.size(), maxDistance);
    for (size_t j = 0; j <= initialEnd; ++j) previous[j] = j;

    for (size_t i = 1; i <= aLength; ++i) {
        std::fill(current.begin(), current.end(), limit);
        if (i <= maxDistance) current[0] = i;
        const size_t first = (i > maxDistance) ? i - maxDistance : 1;
        const size_t last = std::min(b.size(), i + maxDistance);
        size_t rowMinimum = current[0];
        for (size_t j = first; j <= last; ++j) {
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1,
                previous[j - 1] + (a[aStart + i - 1] == b[j - 1] ? 0u : 1u)});
            rowMinimum = std::min(rowMinimum, current[j]);
        }
        if (rowMinimum > maxDistance) return limit;
        previous.swap(current);
    }
    return previous[b.size()];
}

std::vector<BuiltinFuzzyMatch> findFuzzyMatches(const std::string& content, const std::string& search, float threshold) {
    std::vector<BuiltinFuzzyMatch> candidates;
    const auto contentUnits = decodeUtf8Units(content);
    const auto searchUnits = decodeUtf8Units(search);
    if (searchUnits.empty()) return candidates;
    std::vector<unsigned> haystack, needle;
    std::vector<size_t> offsets, byteLengths;
    for (const auto& unit : contentUnits) { haystack.push_back(unit.value); offsets.push_back(unit.byteOffset); byteLengths.push_back(unit.byteLength); }
    for (const auto& unit : searchUnits) needle.push_back(unit.value);
    const double normalizedThreshold = static_cast<double>(std::max(0.0f, std::min(1.0f, threshold)));
    const size_t maxErrors = static_cast<size_t>(std::floor(normalizedThreshold * static_cast<double>(needle.size())));
    std::vector<size_t> distancePrevious(needle.size() + 1);
    std::vector<size_t> distanceCurrent(needle.size() + 1);
    for (size_t start = 0; start < haystack.size(); ++start) {
        BuiltinFuzzyMatch localBest;
        const size_t minLength = needle.size() > maxErrors ? needle.size() - maxErrors : 1;
        const size_t maxLength = std::min(haystack.size() - start, needle.size() + maxErrors);
        for (size_t length = minLength; length <= maxLength; ++length) {
            const size_t allowedErrors = static_cast<size_t>(std::floor(
                normalizedThreshold * static_cast<double>(std::max(needle.size(), length))));
            const size_t errors = editDistanceBoundedReference(haystack, start, length, needle, allowedErrors,
                                                      distancePrevious, distanceCurrent);
            if (errors > allowedErrors) continue;
            const double score = static_cast<double>(errors) / static_cast<double>(std::max(needle.size(), length));
            if (score <= threshold && (!localBest.found || score < localBest.score)) {
                localBest.found = true; localBest.score = score; localBest.byteStart = offsets[start];
                const size_t last = start + length - 1;
                localBest.byteLength = offsets[last] + byteLengths[last] - offsets[start];
            }
        }
        if (localBest.found) candidates.push_back(localBest);
    }
    // Prefer the strongest local alignments and discard overlapping fuzzy hits.
    std::sort(candidates.begin(), candidates.end(), [](const BuiltinFuzzyMatch& a, const BuiltinFuzzyMatch& b) {
        if (a.score != b.score) return a.score < b.score;
        return a.byteStart < b.byteStart;
    });
    std::vector<BuiltinFuzzyMatch> selected;
    // Accepted intervals never overlap. An ordered map lets us test only the
    // nearest predecessor and successor instead of scanning every prior match.
    std::map<size_t, size_t> acceptedIntervals;
    for (const auto& candidate : candidates) {
        const size_t begin = candidate.byteStart;
        const size_t end = begin + candidate.byteLength;
        auto next = acceptedIntervals.lower_bound(begin);
        const bool overlapsNext = next != acceptedIntervals.end() && next->first < end;
        const bool overlapsPrevious = next != acceptedIntervals.begin() &&
            std::prev(next)->second > begin;
        if (!overlapsNext && !overlapsPrevious) {
            acceptedIntervals.emplace(begin, end);
            selected.push_back(candidate);
        }
    }
    std::sort(selected.begin(), selected.end(), [](const BuiltinFuzzyMatch& a, const BuiltinFuzzyMatch& b) {
        return a.byteStart < b.byteStart;
    });
    return selected;
}


