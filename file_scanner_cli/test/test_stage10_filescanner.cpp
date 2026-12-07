#include "filescanner.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;

class Fixture {
public:
    Fixture() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("deployer3_stage10_" + std::to_string(stamp));
        fs::create_directories(root);
        outside = root.parent_path() / (root.filename().string() + "_outside");
        fs::create_directories(outside);
        std::ofstream(outside / "secret.txt") << "outside";
        write("top.txt");
        write("top.log");
        write("dir1/subdir/file3.txt");
        write("dir1/subdir/ignore.log");
        write("dir3/subdir2/file8.txt");
        write("skip/file9.txt");
        write(fs::u8path("Папка/Документы/отчёт.txt"));
    }

    ~Fixture() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
        fs::remove_all(outside, ignored);
    }

    void write(const fs::path& relative, const std::string& content = "data") {
        const fs::path target = root / relative;
        fs::create_directories(target.parent_path());
        std::ofstream output(target, std::ios::binary);
        output << content;
        if (!output) throw std::runtime_error("Cannot create fixture file: " + target.string());
    }

    fs::path root;
    fs::path outside;
};

std::set<std::string> relative_results(const ScanResult& result, const fs::path& root) {
    std::set<std::string> paths;
    for (const auto& path : result.files) {
        paths.insert(fs::relative(path, root).generic_u8string());
    }
    return paths;
}

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

ScanResult scan(const fs::path& root, const std::string& pattern, const ExcludeFilter& exclusions = {}) {
    ScanOptions options;
    options.root_path = root;
    options.pattern = pattern;
    options.exclude_filter = exclusions;
    return FileScanner::scan(options);
}

void test_recursive_and_unicode(Fixture& fixture) {
    const auto result = scan(fixture.root, "**/*.txt");
    const auto paths = relative_results(result, fixture.root);
    require(result.complete, "normal recursive scan must be complete");
    require(paths.size() == 5, "recursive search must return five TXT files");
    require(paths.count("top.txt") == 1, "recursive search must include root-level files");
    require(paths.count("Папка/Документы/отчёт.txt") == 1, "Unicode path must be preserved");
}

void test_branch_pruning(Fixture& fixture) {
    const auto result = scan(fixture.root, "dir*/subdir*/*.txt");
    const auto paths = relative_results(result, fixture.root);
    require(paths.size() == 2, "wildcard directory segments must select two branches");
    require(paths.count("dir1/subdir/file3.txt") == 1, "first wildcard branch missing");
    require(paths.count("dir3/subdir2/file8.txt") == 1, "second wildcard branch missing");
}

void test_exact_and_exclusions(Fixture& fixture) {
    const auto exact = scan(fixture.root, "dir1/subdir/*.txt");
    require(exact.count() == 1, "exact directory segments must find one file");

    ExcludeFilter exclusions;
    exclusions.add_directory_pattern("skip");
    exclusions.add_file_pattern("file8.txt");
    const auto filtered = scan(fixture.root, "**/*.txt", exclusions);
    const auto paths = relative_results(filtered, fixture.root);
    require(paths.size() == 3, "directory and file exclusions must be applied");
    require(paths.count("skip/file9.txt") == 0, "excluded directory was traversed");
    require(paths.count("dir3/subdir2/file8.txt") == 0, "excluded file was returned");
}

void test_recursive_token_root_behavior(Fixture& fixture) {
    // Preserve the established behavior of a terminal ** segment: match files
    // in the current directory only. Recursive descent is used for ** followed
    // by another pattern segment, e.g. **/*.txt.
    const auto result = scan(fixture.root, "**");
    const auto paths = relative_results(result, fixture.root);
    require(paths.size() == 2, "terminal ** must return root-level files only");
    require(paths.count("top.txt") == 1 && paths.count("top.log") == 1,
            "terminal ** must match arbitrary root-level file names");
}


void test_external_symlinks_are_not_followed(Fixture& fixture) {
    std::error_code dir_error;
    fs::create_directory_symlink(fixture.outside, fixture.root / "external_dir", dir_error);
    if (dir_error) {
        std::cout << "  external directory symlink test skipped (symlink creation unavailable)\n";
        return;
    }

    std::error_code file_error;
    fs::create_symlink(fixture.outside / "secret.txt", fixture.root / "external_file.txt", file_error);
    if (file_error) {
        std::cout << "  external file symlink test skipped (file symlink creation unavailable)\n";
    }

    const auto result = scan(fixture.root, "**/*.txt");
    const auto paths = relative_results(result, fixture.root);
    require(result.complete, "skipped symlinks must not make the scan incomplete");
    require(paths.count("external_dir/secret.txt") == 0,
            "scanner followed a directory symlink outside the root");
    require(paths.count("external_file.txt") == 0,
            "scanner returned a symlink to a file outside the root");
}

void test_symlink_cycle_is_bounded(Fixture& fixture) {
    std::error_code ec;
    fs::create_directory_symlink(fixture.root, fixture.root / "dir1" / "back_to_root", ec);
    if (ec) {
        std::cout << "  symlink cycle test skipped (symlink creation unavailable)\n";
        return;
    }
    const auto result = scan(fixture.root, "**/*.txt");
    require(result.count() == 5, "symlink cycle must not duplicate results or recurse forever");
}
}

int main() {
    try {
        Fixture fixture;
        test_recursive_and_unicode(fixture);
        test_branch_pruning(fixture);
        test_exact_and_exclusions(fixture);
        test_recursive_token_root_behavior(fixture);
        test_symlink_cycle_is_bounded(fixture);
        test_external_symlinks_are_not_followed(fixture);
        std::cout << "STAGE10_RESULT=SUCCESS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "STAGE10_RESULT=FAILED: " << error.what() << '\n';
        return 1;
    }
}
