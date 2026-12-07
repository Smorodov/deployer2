#include "fuzzy_stream_matcher.hpp"
#include "fuzzy_reference_matcher.hpp"
#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <streambuf>
#include <stdexcept>
#include <vector>

static bool same(const BuiltinFuzzyMatch& a, const BuiltinFuzzyMatch& b) {
    return a.byteStart == b.byteStart && a.byteLength == b.byteLength && a.score == b.score;
}

class FailingInputBuffer final : public std::streambuf {
public:
    FailingInputBuffer() { setg(&first_, &first_, &first_ + 1); }
protected:
    int_type underflow() override { throw std::runtime_error("injected input failure"); }
private:
    char first_ = 'c';
};

static bool runCompatibilityCase(const std::string& bytes, const std::string& needle,
                                 float threshold, size_t memoryLimit = sizeof(BuiltinFuzzyMatch) * 2) {
    const auto expected = findFuzzyMatches(bytes, needle, threshold);
    std::istringstream input(bytes);
    FuzzyCandidateSorter sorter(memoryLimit);
    std::string error;
    if (!streamFuzzyCandidates(input, needle, threshold, sorter, error)) {
        std::cerr << "stream generation failed: " << error << '\n'; return false;
    }

    std::map<size_t, size_t> accepted;
    std::vector<BuiltinFuzzyMatch> actual;
    if (!sorter.finish([&](const BuiltinFuzzyMatch& candidate) {
            const size_t begin = candidate.byteStart;
            const size_t end = begin + candidate.byteLength;
            auto next = accepted.lower_bound(begin);
            const bool overlapsNext = next != accepted.end() && next->first < end;
            const bool overlapsPrevious = next != accepted.begin() && std::prev(next)->second > begin;
            if (!overlapsNext && !overlapsPrevious) {
                accepted.emplace(begin, end);
                actual.push_back(candidate);
            }
            return true;
        })) {
        std::cerr << "external sort failed: " << sorter.error() << '\n'; return false;
    }
    std::sort(actual.begin(), actual.end(), [](const auto& a, const auto& b) {
        return a.byteStart < b.byteStart;
    });
    if (actual.size() != expected.size()) {
        std::cerr << "selected match count mismatch: " << actual.size() << " != " << expected.size() << '\n'; return false;
    }
    for (size_t i = 0; i < actual.size(); ++i) {
        if (!same(actual[i], expected[i])) {
            std::cerr << "selected match mismatch at " << i << '\n'; return false;
        }
    }
    return true;
}

int main() {
    if (!runCompatibilityCase("cat", "cat", 0.0f)) return 1;
    if (!runCompatibilityCase("x\xE7\x8C\xAB" "x", "\xE7\x8C\xAB", 0.0f)) return 2;
    if (!runCompatibilityCase("", "cat", 0.5f)) return 3;
    const std::string malformed("\xFF" "cat", 4);
    if (!runCompatibilityCase(malformed, "cat", 0.0f)) return 4;
    if (!runCompatibilityCase("cat cut cot cats scat cat", "cat", 0.34f)) return 5;
    if (!runCompatibilityCase("aaaaabaaaaabaaaaab", "aaaab", 0.25f,
                              sizeof(BuiltinFuzzyMatch))) return 6;

    // Deterministic differential coverage for score ties, overlaps, variable
    // lengths and repeated external-sort flushes.
    unsigned state = 0x13579BDFu;
    auto next = [&]() { state = state * 1664525u + 1013904223u; return state; };
    const std::string alphabet = "abcde ";
    const float thresholds[] = {0.0f, 0.2f, 0.34f, 0.5f, 0.75f};
    for (size_t trial = 0; trial < 240; ++trial) {
        std::string content, search;
        const size_t contentLength = 1 + next() % 90;
        const size_t searchLength = 1 + next() % 9;
        for (size_t i = 0; i < contentLength; ++i) content.push_back(alphabet[next() % alphabet.size()]);
        for (size_t i = 0; i < searchLength; ++i) search.push_back(alphabet[next() % alphabet.size()]);
        if (!runCompatibilityCase(content, search, thresholds[trial % 5],
                                  sizeof(BuiltinFuzzyMatch) * (1 + trial % 7))) {
            std::cerr << "differential trial " << trial << '\n'; return 7;
        }
    }

    // UTF-8 sequence at the end of one read-sized region and malformed bytes
    // must preserve byte offsets and the legacy decoder's single-byte fallback.
    std::string boundary(65534, 'q');
    boundary += "\xF0\x9F\x90\x88";
    boundary += std::string("\xFF" "abc", 4);
    if (!runCompatibilityCase(boundary, "\xF0\x9F\x90\x88", 0.0f,
                              sizeof(BuiltinFuzzyMatch) * 3)) return 8;
    if (!runCompatibilityCase(boundary, "abc", 0.0f,
                              sizeof(BuiltinFuzzyMatch) * 3)) return 9;

    // A stream read failure must not be mistaken for an empty/finished file.
    {
        FailingInputBuffer buffer;
        std::istream input(&buffer);
        FuzzyCandidateSorter sorter(sizeof(BuiltinFuzzyMatch));
        std::string error;
        if (streamFuzzyCandidates(input, "cat", 0.5f, sorter, error)) {
            std::cerr << "injected stream I/O failure was accepted as EOF\n";
            return 10;
        }
        if (error.empty()) {
            std::cerr << "stream I/O failure did not produce a diagnostic\n";
            return 11;
        }
    }

    std::cout << "FUZZY_STREAM_MATCHER_STAGE38=SUCCESS\n";
    return 0;
}
