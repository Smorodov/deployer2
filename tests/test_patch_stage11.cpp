#include "../deployer_core.hpp"
#include "fuzzy_reference_matcher.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include <iostream>

static size_t referenceEditDistance(const std::vector<unsigned>& a, size_t aStart, size_t aLength,
                                    const std::vector<unsigned>& b) {
    std::vector<size_t> previous(b.size() + 1), current(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) previous[j] = j;
    for (size_t i = 1; i <= aLength; ++i) {
        current[0] = i;
        for (size_t j = 1; j <= b.size(); ++j)
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1,
                previous[j - 1] + (a[aStart + i - 1] == b[j - 1] ? 0u : 1u)});
        previous.swap(current);
    }
    return previous.back();
}

static std::vector<BuiltinFuzzyMatch> referenceFuzzy(const std::string& content,
                                                      const std::string& search, float threshold) {
    std::vector<BuiltinFuzzyMatch> candidates;
    const auto cu = decodeUtf8Units(content), su = decodeUtf8Units(search);
    if (su.empty()) return candidates;
    std::vector<unsigned> h, n; std::vector<size_t> offsets, lengths;
    for (const auto& u : cu) { h.push_back(u.value); offsets.push_back(u.byteOffset); lengths.push_back(u.byteLength); }
    for (const auto& u : su) n.push_back(u.value);
    const double normalizedThreshold = static_cast<double>(std::max(0.0f, std::min(1.0f, threshold)));
    const size_t maxErrors = static_cast<size_t>(std::floor(normalizedThreshold * static_cast<double>(n.size())));
    for (size_t start=0; start<h.size(); ++start) {
        BuiltinFuzzyMatch best;
        const size_t minLength = n.size() > maxErrors ? n.size()-maxErrors : 1;
        const size_t maxLength = std::min(h.size()-start,n.size()+maxErrors);
        for(size_t len=minLength;len<=maxLength;++len) {
            const size_t errors=referenceEditDistance(h,start,len,n);
            const double score=static_cast<double>(errors)/static_cast<double>(std::max(n.size(),len));
            if(score<=threshold && (!best.found || score<best.score)) {
                best.found=true;best.score=score;best.byteStart=offsets[start];
                const size_t last=start+len-1;best.byteLength=offsets[last]+lengths[last]-offsets[start];
            }
        }
        if(best.found)candidates.push_back(best);
    }
    std::sort(candidates.begin(),candidates.end(),[](const auto&a,const auto&b){if(a.score!=b.score)return a.score<b.score;return a.byteStart<b.byteStart;});
    std::vector<BuiltinFuzzyMatch> selected;
    for(const auto& c:candidates){bool overlap=false;const size_t e=c.byteStart+c.byteLength;for(const auto&a:selected){const size_t ae=a.byteStart+a.byteLength;if(c.byteStart<ae&&a.byteStart<e){overlap=true;break;}}if(!overlap)selected.push_back(c);}
    std::sort(selected.begin(),selected.end(),[](const auto&a,const auto&b){return a.byteStart<b.byteStart;});
    return selected;
}

int main() {
    int failed = 0;
    auto check = [&](bool condition, const char* name) {
        std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
        if (!condition) ++failed;
    };

    const std::string text = "  alpha\t beta\nalpha beta\nalpha  gamma\n";
    const auto ws = findAllIgnoreWhitespace(text, "alpha beta");
    check(ws.size() == 2, "ignore_ws_multiple_matches");
    check(ws.size() == 2 && text.substr(ws[0].start, ws[0].end - ws[0].start) == "alpha\t beta",
          "ignore_ws_preserves_original_byte_range");
    check(ws.size() == 2 && text.substr(ws[1].start, ws[1].end - ws[1].start) == "alpha beta",
          "ignore_ws_second_match");
    check(findAllIgnoreWhitespace(text, "   \t\n").empty(), "ignore_ws_whitespace_only_pattern_rejected");

    const auto exact = findFuzzyMatches("abc xyz abc", "abc", 0.0f);
    check(exact.size() == 2 && exact[0].byteStart == 0 && exact[1].byteStart == 8,
          "fuzzy_exact_non_overlapping_matches");
    const auto approximate = findFuzzyMatches("hello world / hallo world", "hello world", 0.2f);
    check(!approximate.empty() && approximate.front().score <= 0.2,
          "fuzzy_threshold_accepts_near_match");
    check(findFuzzyMatches("hello world", "hello world", 0.0f).size() == 1,
          "fuzzy_zero_threshold_exact_match");
    // Differentially compare optimized FUZZY against the original full-DP
    // implementation over deterministic inputs and all supported thresholds.
    unsigned seed = 0xD311u;
    auto nextRandom = [&]() { seed = seed * 1664525u + 1013904223u; return seed; };
    bool differentialOk = true;
    const std::string alphabet = "abc xyz";
    for (int sample = 0; sample < 120; ++sample) {
        std::string hay, needle;
        const size_t hayLen = 8 + nextRandom() % 28;
        const size_t needleLen = 1 + nextRandom() % 8;
        for (size_t i=0;i<hayLen;++i) hay.push_back(alphabet[nextRandom()%alphabet.size()]);
        for (size_t i=0;i<needleLen;++i) needle.push_back(alphabet[nextRandom()%alphabet.size()]);
        for (float threshold : {0.0f, 0.2f, 0.5f, 1.0f}) {
            const auto expected = referenceFuzzy(hay, needle, threshold);
            const auto actual = findFuzzyMatches(hay, needle, threshold);
            if (expected.size()!=actual.size()) { differentialOk=false; break; }
            for(size_t i=0;i<expected.size();++i)
                if(expected[i].byteStart!=actual[i].byteStart || expected[i].byteLength!=actual[i].byteLength || expected[i].score!=actual[i].score) differentialOk=false;
        }
        if(!differentialOk) break;
    }
    check(differentialOk, "fuzzy_differential_compatibility_480_cases");

    const std::string russian = "начало Привет мир конец";
    const auto utf8 = findFuzzyMatches(russian, "Привет мир", 0.0f);
    check(utf8.size() == 1 && russian.substr(utf8[0].byteStart, utf8[0].byteLength) == "Привет мир",
          "fuzzy_utf8_byte_offsets");

    std::cout << "STAGE11_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED")
              << " PASSED=" << (9 - failed) << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
