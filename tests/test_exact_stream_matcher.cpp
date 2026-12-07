#include "exact_stream_matcher.hpp"
#include <iostream>
#include <string>
#include <vector>

int main() {
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failed;
    };
    {
        ExactStreamMatcher matcher("needle");
        std::vector<size_t> found;
        matcher.feed("xxnee", 5, found);
        matcher.feed("dle--nee", 8, found);
        matcher.feed("dle", 3, found);
        check(found == std::vector<size_t>({2, 10}), "matches_cross_chunk_boundaries");
        check(matcher.bytesProcessed() == 16, "byte_offset_tracks_chunks");
    }
    {
        ExactStreamMatcher matcher("aba");
        size_t count = 0;
        size_t last = 0;
        matcher.feed("ab", 2, [&](size_t position) { ++count; last = position; });
        matcher.feed("abaaaba", 7, [&](size_t position) { ++count; last = position; });
        check(count == 2 && last == 6, "callback_receives_matches_across_chunks");
    }
    {
        ExactStreamMatcher matcher("aaa");
        std::vector<size_t> found;
        matcher.feed("aaaaa", 5, found);
        check(found == std::vector<size_t>({0}), "overlapping_matches_remain_non_overlapping");
    }
    {
        std::string pattern(70000, 'p');
        ExactStreamMatcher matcher(pattern);
        std::vector<size_t> found;
        std::string data = "prefix" + pattern + "suffix" + pattern;
        for (size_t at = 0; at < data.size();) {
            const size_t count = std::min<size_t>(4093, data.size() - at);
            matcher.feed(data.data() + at, count, found);
            at += count;
        }
        check(found == std::vector<size_t>({6, 70012}), "pattern_larger_than_scan_chunk");
    }
    {
        const char bytes[] = {'a', '\0', 'b', 'a', '\0', 'b'};
        const char pattern[] = {'a', '\0', 'b'};
        ExactStreamMatcher matcher(std::string(pattern, sizeof(pattern)));
        std::vector<size_t> found;
        matcher.feed(bytes, sizeof(bytes), found);
        check(found == std::vector<size_t>({0, 3}), "binary_zero_bytes_supported");
    }
    {
        ExactStreamMatcher matcher("");
        std::vector<size_t> found;
        matcher.feed("abc", 3, found);
        check(!matcher.valid() && found.empty(), "empty_pattern_rejected");
    }
    std::cout << "STAGE24_MATCHER_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED")
              << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
