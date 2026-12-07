#include "filescanner.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct Config {
    std::size_t directories = 8;
    std::size_t files_per_directory = 64;
    std::size_t depth = 3;
    std::size_t repeats = 5;
};

std::size_t parseSize(const char* value, const char* name) {
    try {
        std::size_t used = 0;
        const auto parsed = std::stoull(value, &used);
        if (value[used] != '\0' || parsed == 0) throw std::invalid_argument("invalid");
        return static_cast<std::size_t>(parsed);
    } catch (...) {
        throw std::runtime_error(std::string("Invalid value for ") + name + ": " + value);
    }
}

void createTree(const fs::path& root, const Config& cfg) {
    for (std::size_t depth = 0; depth < cfg.depth; ++depth) {
        for (std::size_t dir = 0; dir < cfg.directories; ++dir) {
            fs::path folder = root;
            for (std::size_t level = 0; level <= depth; ++level) {
                folder /= "group_" + std::to_string(level) + "_" + std::to_string(dir);
            }
            fs::create_directories(folder);
            for (std::size_t file = 0; file < cfg.files_per_directory; ++file) {
                const std::string name = (file % 4 == 0 ? "match_" : "item_") + std::to_string(file) + ".txt";
                std::ofstream out(folder / name, std::ios::binary);
                out << "benchmark payload " << depth << ' ' << dir << ' ' << file << '\n';
                if (!out) throw std::runtime_error("Failed to create benchmark fixture file");
            }
        }
    }
}

void runCase(const fs::path& root, const std::string& label, const std::string& pattern,
             const ExcludeFilter& exclusions, std::size_t repeats) {
    std::vector<double> samples;
    std::size_t count = 0;
    for (std::size_t i = 0; i < repeats; ++i) {
        ScanOptions options;
        options.root_path = root;
        options.pattern = pattern;
        options.exclude_filter = exclusions;
        const auto start = Clock::now();
        const ScanResult result = FileScanner::scan(options);
        const auto stop = Clock::now();
        count = result.count();
        samples.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::sort(samples.begin(), samples.end());
    const double median = samples[samples.size() / 2];
    std::cout << label << ',' << pattern << ',' << count << ',' << std::fixed
              << std::setprecision(3) << median << ',' << samples.front() << ',' << samples.back() << '\n';
}
}

int main(int argc, char** argv) {
    try {
        Config cfg;
        if (argc > 1) cfg.directories = parseSize(argv[1], "directories");
        if (argc > 2) cfg.files_per_directory = parseSize(argv[2], "files_per_directory");
        if (argc > 3) cfg.depth = parseSize(argv[3], "depth");
        if (argc > 4) cfg.repeats = parseSize(argv[4], "repeats");
        if (argc > 5) throw std::runtime_error("Usage: filescanner_benchmark [directories] [files_per_directory] [depth] [repeats]");

        const fs::path root = fs::temp_directory_path() / "deployer3_filescanner_benchmark_fixture";
        fs::remove_all(root);
        fs::create_directories(root);
        createTree(root, cfg);

        std::cout << "case,pattern,matches,median_ms,min_ms,max_ms\n";
        ExcludeFilter none;
        runCase(root, "recursive_all", "**/*.txt", none, cfg.repeats);
        runCase(root, "recursive_prefix", "**/match_*.txt", none, cfg.repeats);
        ExcludeFilter excluded;
        excluded.add_directory_pattern("group_1_*");
        excluded.add_file_pattern("item_*");
        runCase(root, "recursive_with_excludes", "**/*.txt", excluded, cfg.repeats);
        fs::remove_all(root);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "filescanner_benchmark: " << e.what() << '\n';
        return 1;
    }
}
