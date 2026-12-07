#include "../deployer_core.hpp"
#include "../tests/fuzzy_reference_matcher.hpp"
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include <chrono>
#include <iomanip>

using Clock = std::chrono::steady_clock;

template<class F> double measureMedian(F&& fn, int rounds = 7) {
    std::vector<double> samples;
    for (int i = 0; i < rounds; ++i) {
        const auto start = Clock::now();
        fn();
        const auto stop = Clock::now();
        samples.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

int main() {
    std::string content;
    content.reserve(250000);
    for (int i = 0; i < 5000; ++i)
        content += "Record " + std::to_string(i) + ": alpha\t beta gamma delta; Пример текста для проверки.\n";
    const std::string wsNeedle = "alpha beta gamma";
    const std::string fuzzyNeedle = "alpha beta gamma delta";

    volatile size_t sink = 0;
    const double exactMs = measureMedian([&] {
        size_t count = 0, pos = 0;
        while ((pos = content.find("Record ", pos)) != std::string::npos) { ++count; pos += 7; }
        sink = count;
    });
    const double wsMs = measureMedian([&] {
        const auto matches = findAllIgnoreWhitespace(content, wsNeedle);
        sink = matches.size();
    });
    const double fuzzyMs = measureMedian([&] {
        const auto matches = findFuzzyMatches(content, fuzzyNeedle, 0.15f);
        sink = matches.size();
    }, 5);

    std::cout << "scenario,median_ms,content_bytes,matches\n";
    std::cout << "EXACT," << std::fixed << std::setprecision(3) << exactMs << ',' << content.size() << ",5000\n";
    std::cout << "IGNORE_WS," << wsMs << ',' << content.size() << ",5000\n";
    std::cout << "FUZZY," << fuzzyMs << ',' << content.size() << ',' << sink << "\n";
}
