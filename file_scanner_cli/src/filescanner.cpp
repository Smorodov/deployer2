#include "filescanner.hpp"
#include <iostream>
#include <algorithm>
#include <regex>
#include <system_error>
#include <utility>

namespace {
std::regex make_glob_expression(const std::string& pattern) {
    std::string expression = "^";
    for (char c : pattern) {
        if (c == '*') expression += ".*";
        else if (c == '?') expression += ".";
        else if (c == '[' || c == ']' || c == '(' || c == ')' || c == '|') expression += c;
        else if (c == '.' || c == '+' || c == '^' || c == '$' || c == '{' || c == '}' || c == '\\') { expression += '\\'; expression += c; }
        else expression += c;
    }
    expression += "$";
    return std::regex(expression, std::regex::ECMAScript);
}
}

// ============================================================
// EXCLUDE FILTER IMPLEMENTATION
// ============================================================

void ExcludeFilter::add_file_pattern(const std::string& pattern) {
    file_patterns_.emplace_back(pattern);
}

void ExcludeFilter::add_directory_pattern(const std::string& pattern) {
    directory_patterns_.emplace_back(pattern);
}

bool ExcludeFilter::is_file_excluded(const fs::path& path) const {
    std::string filename = path.filename().string();
    return matches_any(filename, file_patterns_);
}

bool ExcludeFilter::is_directory_excluded(const fs::path& path) const {
    std::string dirname = path.filename().string();
    return matches_any(dirname, directory_patterns_);
}

bool ExcludeFilter::is_file_excluded_by_name(const std::string& filename) const {
    return matches_any(filename, file_patterns_);
}

bool ExcludeFilter::is_directory_excluded_by_name(const std::string& dirname) const {
    return matches_any(dirname, directory_patterns_);
}

void ExcludeFilter::clear() {
    file_patterns_.clear();
    directory_patterns_.clear();
}

bool ExcludeFilter::has_exclusions() const {
    return !file_patterns_.empty() || !directory_patterns_.empty();
}

ExcludeFilter::CompiledPattern::CompiledPattern(const std::string& pattern)
    : raw_pattern(pattern) {
    try {
        expression = make_glob_expression(raw_pattern);
        valid = true;
    } catch (const std::regex_error&) {
        valid = false;
    }
}

bool ExcludeFilter::CompiledPattern::matches(const std::string& name) const {
    return valid && std::regex_match(name, expression);
}

bool ExcludeFilter::matches_any(const std::string& name, const std::vector<CompiledPattern>& patterns) const {
    for (const auto& pattern : patterns) {
        if (pattern.matches(name)) return true;
    }
    return false;
}

// ============================================================
// PATH MATCHER IMPLEMENTATION
// ============================================================

PathMatcher::Segment::Segment(const std::string& pattern, bool exact)
    : raw_pattern(pattern), is_exact(exact) {
    if (!is_exact) {
        try {
            expression = make_glob_expression(raw_pattern);
            expression_valid = true;
        } catch (const std::regex_error&) {
            expression_valid = false;
        }
    }
}

bool PathMatcher::Segment::matches(const std::string& name) const {
    if (is_exact) return name == raw_pattern;
    return expression_valid && std::regex_match(name, expression);
}

std::string PathMatcher::normalize_pattern(const std::string& pattern) {
    std::string result = pattern;
    std::replace(result.begin(), result.end(), '\\', '/');
    while (result.find("//") != std::string::npos) result.replace(result.find("//"), 2, "/");
    if (result.rfind("*", 0) == 0 && result.rfind("**", 0) != 0) result.insert(0, "*");
    return result;
}

PathMatcher::PathMatcher(const std::string& pattern) {
    std::string normalized_str = normalize_pattern(pattern);
    auto parts = split_path(normalized_str);
    for (const auto& part : parts) {
        segments_.emplace_back(part, !has_wildcards(part));
    }
}

bool PathMatcher::matches_path(const std::string& path) const {
    auto parts = split_path(path);
    if (parts.size() != segments_.size()) {
        return false;
    }
    for (size_t i = 0; i < segments_.size(); ++i) {
        if (!segments_[i].matches(parts[i])) {
            return false;
        }
    }
    return true;
}

bool PathMatcher::matches_segment(const std::string& name, size_t index) const {
    if (index >= segments_.size()) {
        return false;
    }
    return segments_[index].matches(name);
}

bool PathMatcher::is_wildcard_segment(size_t index) const {
    if (index >= segments_.size()) {
        return false;
    }
    return !segments_[index].is_exact;
}

const std::string& PathMatcher::get_segment_pattern(size_t index) const {
    static const std::string empty;
    if (index >= segments_.size()) {
        return empty;
    }
    return segments_[index].raw_pattern;
}

std::vector<std::string> PathMatcher::split_path(const std::string& path) {
    std::vector<std::string> result;
    std::string current;
    for (char ch : path) {
        if (ch == '/' || ch == '\\') {
            if (!current.empty()) {
                result.push_back(current);
                current.clear();
            }
        } else {
            current += ch;
        }
    }
    if (!current.empty()) {
        result.push_back(current);
    }
    return result;
}

bool PathMatcher::has_wildcards(const std::string& str) {
    return str.find('*') != std::string::npos ||
           str.find('?') != std::string::npos ||
           str.find('[') != std::string::npos ||
           str.find('(') != std::string::npos ||
           str.find('\\') != std::string::npos;
}

// ============================================================
// SCANNER IMPLEMENTATION (PRIVATE)
// ============================================================

FileScanner::FileScanner(const std::string& pattern, const ExcludeFilter& exclude_filter)
    : path_matcher_(pattern)
    , exclude_filter_(exclude_filter)
{
}

void FileScanner::record_error(const fs::path& path, const std::error_code& error) {
    complete_ = false;
    errors_.push_back(path.u8string() + ": " + error.message());
    std::cerr << "Warning: " << errors_.back() << '\n';
}

void FileScanner::scan_impl(const fs::path& root_path, Callback callback, bool debug) {
    callback_ = std::move(callback);
    results_.clear();
    visited_.clear();
    errors_.clear();
    complete_ = true;

    std::error_code ec;
    const fs::path canonical_root = fs::canonical(root_path, ec);
    if (ec || !fs::is_directory(canonical_root, ec) || ec) {
        throw std::runtime_error("Invalid root path: " + root_path.u8string());
    }

    if (debug) {
        std::cerr << "\n" << std::string(70, '=') << '\n';
        std::cerr << "DEBUG: Starting scan\n";
        std::cerr << "  Root path: " << canonical_root.u8string() << '\n';
        std::cerr << "  Segments count: " << path_matcher_.segments_count() << '\n';
        for (size_t i = 0; i < path_matcher_.segments_count(); ++i) {
            std::cerr << "    Segment " << i << ": \"" << path_matcher_.get_segment_pattern(i)
                      << "\" (wildcard: " << (path_matcher_.is_wildcard_segment(i) ? "YES" : "NO") << ")\n";
        }
        std::cerr << std::string(70, '=') << "\n";
    }

    scan_directory(canonical_root, 0, debug);

    if (debug) {
        std::cerr << "\n" << std::string(70, '=') << '\n';
        std::cerr << "DEBUG: Scan complete\n";
        std::cerr << "  Total files found: " << results_.size() << '\n';
        std::cerr << "  Complete: " << (complete_ ? "YES" : "NO") << '\n';
        std::cerr << std::string(70, '=') << "\n";
    }
}

void FileScanner::collect_files(const fs::path& directory, size_t pattern_segment,
                                bool match_name, bool debug) {
    if (debug) std::cerr << "  Collecting files from: " << directory.u8string() << '\n';

    std::error_code ec;
    fs::directory_iterator it(directory, fs::directory_options::none, ec);
    const fs::directory_iterator end;
    if (ec) {
        record_error(directory, ec);
        return;
    }

    while (it != end) {
        const fs::directory_entry entry = *it;
        const fs::path entry_path = entry.path();
        const std::string filename = entry_path.filename().u8string();
        std::error_code status_error;
        const fs::file_status status = fs::symlink_status(entry_path, status_error);
        if (status_error) {
            record_error(entry_path, status_error);
        } else if (fs::is_symlink(status)) {
            // Символические ссылки не обходятся и не добавляются в результат.
            if (debug) std::cerr << "    [SKIP] Symbolic link: " << filename << '\n';
        } else if (fs::is_regular_file(status)) {
            if (exclude_filter_.is_file_excluded_by_name(filename)) {
                if (debug) std::cerr << "    [FILE] " << filename << " -> EXCLUDED\n";
            } else if (match_name && !path_matcher_.matches_segment(filename, pattern_segment)) {
                if (debug) std::cerr << "    [FILE] " << filename << " -> PATTERN MISMATCH\n";
            } else {
                results_.push_back(entry_path);
                if (callback_) callback_(entry_path);
                if (debug) std::cerr << "    [FILE] " << filename << " -> ADDED\n";
            }
        }

        it.increment(ec);
        if (ec) {
            record_error(directory, ec);
            break;
        }
    }
}

void FileScanner::scan_directory(const fs::path& current_path, size_t segment_index, bool debug) {
    std::error_code status_error;
    const fs::file_status current_status = fs::symlink_status(current_path, status_error);
    if (status_error) {
        record_error(current_path, status_error);
        return;
    }
    if (fs::is_symlink(current_status) || !fs::is_directory(current_status)) return;

    std::error_code canonical_error;
    const std::string canonical_path = fs::canonical(current_path, canonical_error).u8string();
    if (canonical_error) {
        record_error(current_path, canonical_error);
        return;
    }
    if (!visited_.insert(canonical_path).second) {
        if (debug) std::cerr << "  SKIP (already visited): " << current_path.u8string() << '\n';
        return;
    }

    if (exclude_filter_.is_directory_excluded_by_name(current_path.filename().u8string())) {
        if (debug) std::cerr << "  EXCLUDED DIRECTORY: " << current_path.u8string() << '\n';
        return;
    }

    if (debug) std::cerr << "  Scanning directory: " << current_path.u8string()
                         << " (segment " << segment_index << ")\n";

    const size_t segment_count = path_matcher_.segments_count();
    if (segment_index >= segment_count) {
        collect_files(current_path, 0, false, debug);
        return;
    }

    const std::string& segment = path_matcher_.get_segment_pattern(segment_index);
    const bool is_last = segment_index == segment_count - 1;
    if (is_last) {
        collect_files(current_path, segment_index, true, debug);
        return;
    }

    std::error_code iterator_error;
    fs::directory_iterator it(current_path, fs::directory_options::none, iterator_error);
    const fs::directory_iterator end;
    if (iterator_error) {
        record_error(current_path, iterator_error);
        return;
    }

    if (segment == "**") {
        // Один проход: обрабатываем файлы текущего уровня и рекурсивно каталоги.
        while (it != end) {
            const fs::path child = it->path();
            const std::string filename = child.filename().u8string();
            std::error_code child_error;
            const fs::file_status child_status = fs::symlink_status(child, child_error);
            if (child_error) {
                record_error(child, child_error);
            } else if (!fs::is_symlink(child_status) && fs::is_regular_file(child_status)) {
                if (!exclude_filter_.is_file_excluded_by_name(filename) &&
                    path_matcher_.matches_segment(filename, segment_index + 1)) {
                    results_.push_back(child);
                    if (callback_) callback_(child);
                    if (debug) std::cerr << "    [FILE] " << filename << " -> ADDED\n";
                }
            } else if (!fs::is_symlink(child_status) && fs::is_directory(child_status) &&
                       !exclude_filter_.is_directory_excluded_by_name(filename)) {
                scan_directory(child, segment_index, debug);
            }
            it.increment(iterator_error);
            if (iterator_error) {
                record_error(current_path, iterator_error);
                break;
            }
        }
        return;
    }

    while (it != end) {
        const fs::path child = it->path();
        std::error_code child_error;
        const fs::file_status child_status = fs::symlink_status(child, child_error);
        if (child_error) record_error(child, child_error);
        else if (!fs::is_symlink(child_status) && fs::is_directory(child_status)) {
            const std::string dirname = child.filename().u8string();
            if (!exclude_filter_.is_directory_excluded_by_name(dirname) &&
                path_matcher_.matches_segment(dirname, segment_index)) {
                scan_directory(child, segment_index + 1, debug);
            }
        }
        it.increment(iterator_error);
        if (iterator_error) {
            record_error(current_path, iterator_error);
            break;
        }
    }
}

// ============================================================
// PUBLIC API
// ============================================================

ScanResult FileScanner::scan(const ScanOptions& options) {
    FileScanner scanner(options.pattern, options.exclude_filter);
    
    ScanResult result;
    scanner.scan_impl(options.root_path, 
        [&](const fs::path& path) { result.files.push_back(path); },
        options.debug
    );
    result.complete = scanner.complete_;
    result.errors = scanner.errors_;
    return result;
}

ScanResult FileScanner::scan(const std::string& pattern, const fs::path& root_path) {
    ScanOptions options;
    options.pattern = pattern;
    options.root_path = root_path;
    return scan(options);
}