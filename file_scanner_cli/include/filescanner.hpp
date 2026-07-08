#ifndef FILESCANNER_HPP
#define FILESCANNER_HPP

#include <filesystem>
#include <string>
#include <vector>
#include <functional>
#include <unordered_set>
#include <wildcards/matcher.hpp>
#include <cx/string_view.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

// ============================================================
// UTILITY: filesystem helpers (UTF-8 support)
// ============================================================

#ifdef _WIN32
inline std::wstring to_wide(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &result[0], size);
    result.resize(size - 1);
    return result;
}

inline std::string to_utf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &result[0], size, nullptr, nullptr);
    result.resize(size - 1);
    return result;
}
#endif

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
    std::vector<std::string> file_patterns_;
    std::vector<std::string> directory_patterns_;
    bool matches_any(const std::string& name, const std::vector<std::string>& patterns) const;
};

// ============================================================
// PATH MATCHER (internal)
// ============================================================

class PathMatcher {
public:
    struct Segment {
        std::string raw_pattern;
        bool is_exact;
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
    static std::wstring normalize_pattern(const std::wstring& pattern);
    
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
    // Внутренние типы
    struct TreeNode {
        fs::path path;
        std::vector<TreeNode> children;
        bool is_leaf;
        bool is_recursive;
        bool should_collect_files;
        size_t segment_index;
        bool is_excluded;
        
        TreeNode() : is_leaf(false), is_recursive(false), should_collect_files(false), segment_index(0), is_excluded(false) {}
    };
    
    using Callback = std::function<void(const fs::path&)>;
    
    // Приватный конструктор
    FileScanner(const std::string& pattern, const ExcludeFilter& exclude_filter);
    
    // Приватные методы
    void scan_impl(const fs::path& root_path, Callback callback, bool debug);
    TreeNode build_tree(const fs::path& current_path, size_t segment_index, bool debug);
    void collect_files(TreeNode& node, bool debug);
    bool is_directory(const fs::directory_entry& entry) const;
    
    // Приватные поля
    PathMatcher path_matcher_;
    ExcludeFilter exclude_filter_;
    std::vector<fs::path> results_;
    Callback callback_;
    std::unordered_set<std::string> visited_;
};

#endif // FILESCANNER_HPP