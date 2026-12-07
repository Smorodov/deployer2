#ifndef FILESCANNER_HPP
#define FILESCANNER_HPP

#include <filesystem>
#include <string>
#include <vector>
#include <functional>
#include <unordered_set>
#include <regex>
#include <system_error>

namespace fs = std::filesystem;

// ============================================================
// EXCLUDE FILTER
// ============================================================

class ExcludeFilter {
public:
    void add_file_pattern(const std::string& pattern);
    void add_directory_pattern(const std::string& pattern);
    bool is_file_excluded(const fs::path& path) const;
    bool is_directory_excluded(const fs::path& path) const;
    bool is_file_excluded_by_name(const std::string& filename) const;
    bool is_directory_excluded_by_name(const std::string& dirname) const;
    void clear();
    bool has_exclusions() const;

private:
    struct CompiledPattern {
        std::string raw_pattern;
        std::regex expression;
        bool valid = false;
        explicit CompiledPattern(const std::string& pattern);
        bool matches(const std::string& name) const;
    };
    std::vector<CompiledPattern> file_patterns_;
    std::vector<CompiledPattern> directory_patterns_;
    bool matches_any(const std::string& name, const std::vector<CompiledPattern>& patterns) const;
};

// ============================================================
// PATH MATCHER (internal)
// ============================================================

class PathMatcher {
public:
    struct Segment {
        std::string raw_pattern;
        bool is_exact = false;
        std::regex expression;
        bool expression_valid = false;
        Segment() = default;
        Segment(const std::string& pattern, bool exact);
        bool matches(const std::string& name) const;
    };
    
    explicit PathMatcher(const std::string& pattern);
    
    bool matches_path(const std::string& path) const;
    bool matches_segment(const std::string& name, size_t index) const;
    size_t segments_count() const { return segments_.size(); }
    bool is_wildcard_segment(size_t index) const;
    const std::string& get_segment_pattern(size_t index) const;

private:
    static std::vector<std::string> split_path(const std::string& path);
    static bool has_wildcards(const std::string& str);
    static std::string normalize_pattern(const std::string& pattern);
    
    std::vector<Segment> segments_;
};

// ============================================================
// PUBLIC API
// ============================================================

struct ScanOptions {
    std::string pattern;
    fs::path root_path = fs::current_path();
    ExcludeFilter exclude_filter;
    bool debug = false;
};

struct ScanResult {
    std::vector<fs::path> files;
    // false означает, что хотя бы одна часть дерева не была прочитана.
    bool complete = true;
    std::vector<std::string> errors;
    size_t count() const { return files.size(); }
};

class FileScanner {
public:
    // Единственный публичный метод
    static ScanResult scan(const ScanOptions& options);
    
    // Упрощённый вариант
    static ScanResult scan(const std::string& pattern, 
                           const fs::path& root_path = fs::current_path());

private:
    // Внутренние методы обхода. Каталоги обрабатываются сразу,
    // без промежуточного дерева TreeNode.
    using Callback = std::function<void(const fs::path&)>;
    
    // Приватный конструктор
    FileScanner(const std::string& pattern, const ExcludeFilter& exclude_filter);
    
    // Приватные методы
    void scan_impl(const fs::path& root_path, Callback callback, bool debug);
    void scan_directory(const fs::path& current_path, size_t segment_index, bool debug);
    void collect_files(const fs::path& directory, size_t pattern_segment, bool match_name, bool debug);
    void record_error(const fs::path& path, const std::error_code& error);
    
    // Приватные поля
    PathMatcher path_matcher_;
    ExcludeFilter exclude_filter_;
    std::vector<fs::path> results_;
    Callback callback_;
    std::unordered_set<std::string> visited_;
    bool complete_ = true;
    std::vector<std::string> errors_;
};

#endif // FILESCANNER_HPP