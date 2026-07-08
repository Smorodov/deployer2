#include "filescanner.hpp"
#include <iostream>
#include <algorithm>
#include <regex>

// ============================================================
// EXCLUDE FILTER IMPLEMENTATION
// ============================================================

void ExcludeFilter::add_file_pattern(const std::string& pattern) {
    file_patterns_.push_back(pattern);
}

void ExcludeFilter::add_directory_pattern(const std::string& pattern) {
    directory_patterns_.push_back(pattern);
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

bool ExcludeFilter::matches_any(const std::string& name, const std::vector<std::string>& patterns) const {
    auto name_view = cx::make_string_view(name.data(), name.size());
    for (const auto& pattern : patterns) {
        auto pattern_view = cx::make_string_view(pattern.data(), pattern.size());
        auto matcher = wildcards::make_matcher(pattern_view);
        if (matcher.matches(name_view)) {
            return true;
        }
    }
    return false;
}

// ============================================================
// PATH MATCHER IMPLEMENTATION
// ============================================================

bool PathMatcher::Segment::matches(const std::string& name) const {
    if (is_exact) {
        return name == raw_pattern;
    }
    auto pattern_view = cx::make_string_view(raw_pattern.data(), raw_pattern.size());
    auto name_view = cx::make_string_view(name.data(), name.size());
    auto matcher = wildcards::make_matcher(pattern_view);
    return matcher.matches(name_view);
}

std::wstring PathMatcher::normalize_pattern(const std::wstring& pattern) {
    std::wstring result = pattern;
    
    result = std::regex_replace(result, std::wregex(L"/\\*+/"), L"/**/");
    result = std::regex_replace(result, std::wregex(L"/\\*\\*\\*+/"), L"/**/");
    result = std::regex_replace(result, std::wregex(L"^\\*+"), L"**");
    result = std::regex_replace(result, std::wregex(L"\\*+$"), L"**");
    
    fs::path p = result;
    return p.lexically_normal().wstring();
}

PathMatcher::PathMatcher(const std::string& pattern) {
    std::wstring wpattern = to_wide(pattern);
    std::wstring normalized = normalize_pattern(wpattern);
    std::string normalized_str = to_utf8(normalized);
    
    auto parts = split_path(normalized_str);
    for (const auto& part : parts) {
        Segment seg;
        seg.raw_pattern = part;
        seg.is_exact = !has_wildcards(part);
        segments_.push_back(std::move(seg));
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

void FileScanner::scan_impl(const fs::path& root_path, Callback callback, bool debug) {
    callback_ = callback;
    results_.clear();
    visited_.clear();
    
    if (!fs::exists(root_path) || !fs::is_directory(root_path)) {
        throw std::runtime_error("Invalid root path: " + root_path.string());
    }
    
    if (debug) {
        std::cerr << "\n" << std::string(70, '=') << std::endl;
        std::cerr << "DEBUG: Starting scan" << std::endl;
        std::cerr << "  Root path: " << root_path.string() << std::endl;
        std::cerr << "  Pattern: " << path_matcher_.get_segment_pattern(0) << std::endl;
        std::cerr << "  Segments count: " << path_matcher_.segments_count() << std::endl;
        for (size_t i = 0; i < path_matcher_.segments_count(); ++i) {
            std::cerr << "    Segment " << i << ": \"" << path_matcher_.get_segment_pattern(i) << "\""
                      << " (wildcard: " << (path_matcher_.is_wildcard_segment(i) ? "YES" : "NO") << ")" << std::endl;
        }
        std::cerr << std::string(70, '=') << std::endl;
        std::cerr << "\n[Phase 1] Building directory tree with branch pruning..." << std::endl;
    }
    
    TreeNode root = build_tree(root_path, 0, debug);
    
    if (debug) {
        std::cerr << "\n[Phase 2] Collecting files from leaf folders..." << std::endl;
    }
    
    collect_files(root, debug);
    
    if (debug) {
        std::cerr << "\n" << std::string(70, '=') << std::endl;
        std::cerr << "DEBUG: Scan complete" << std::endl;
        std::cerr << "  Total files found: " << results_.size() << std::endl;
        std::cerr << std::string(70, '=') << std::endl;
    }
}

FileScanner::TreeNode FileScanner::build_tree(const fs::path& current_path, size_t segment_index, bool debug) {
    TreeNode node;
    node.path = current_path;
    node.segment_index = segment_index;
    node.is_leaf = false;
    node.is_recursive = false;
    node.should_collect_files = false;
    node.is_excluded = false;
    
    std::string canonical_path;
    try {
        canonical_path = fs::canonical(current_path).string();
    } catch (const fs::filesystem_error&) {
        canonical_path = current_path.string();
    }
    
    if (visited_.find(canonical_path) != visited_.end()) {
        if (debug) {
            std::cerr << "  SKIP (already visited): " << current_path.string() << std::endl;
        }
        node.is_excluded = true;
        return node;
    }
    visited_.insert(canonical_path);
    
    if (debug) {
        std::cerr << "  Building node: " << current_path.string() 
                  << " (segment " << segment_index << ")" << std::endl;
    }
    
    if (exclude_filter_.is_directory_excluded(current_path)) {
        node.is_excluded = true;
        if (debug) {
            std::cerr << "    -> EXCLUDED (pruned)" << std::endl;
        }
        return node;
    }
    
    if (!fs::exists(current_path) || !fs::is_directory(current_path)) {
        if (debug) {
            std::cerr << "    -> NOT A DIRECTORY (pruned)" << std::endl;
        }
        return node;
    }
    
    if (segment_index >= path_matcher_.segments_count()) {
        node.is_leaf = true;
        node.should_collect_files = true;
        if (debug) {
            std::cerr << "    -> LEAF FOLDER (end of pattern) - will collect files here" << std::endl;
        }
        return node;
    }
    
    const std::string& segment = path_matcher_.get_segment_pattern(segment_index);
    bool is_last = (segment_index == path_matcher_.segments_count() - 1);
    
    if (debug) {
        std::cerr << "    Pattern: \"" << segment << "\" (last: " << (is_last ? "YES" : "NO") << ")" << std::endl;
    }
    
    if (is_last) {
        node.is_leaf = true;
        node.should_collect_files = true;
        if (debug) {
            std::cerr << "    -> LEAF FOLDER (last segment) - will collect files here" << std::endl;
        }
        return node;
    }
    
    if (segment == "**") {
        node.is_recursive = true;
        
        if (!is_last) {
            node.should_collect_files = true;
            if (debug) {
                std::cerr << "    -> RECURSIVE NODE (**) - will collect files on this level" << std::endl;
            }
        } else {
            if (debug) {
                std::cerr << "    -> RECURSIVE NODE (**) - traversing folders only" << std::endl;
            }
        }
        
        try {
            for (const auto& entry : fs::directory_iterator(current_path)) {
                if (!entry.is_directory()) continue;
                
                if (exclude_filter_.is_directory_excluded(entry.path())) {
                    if (debug) std::cerr << "    Skipping excluded: " << entry.path().filename().string() << std::endl;
                    continue;
                }
                
                if (debug) {
                    std::cerr << "    Adding child: " << entry.path().filename().string() << std::endl;
                }
                
                TreeNode child = build_tree(entry.path(), segment_index, debug);
                if (!child.is_excluded) {
                    node.children.push_back(std::move(child));
                }
            }
        } catch (const fs::filesystem_error& e) {
            std::cerr << "Warning: Cannot read directory: " << current_path.string() << std::endl;
        }
        
        return node;
    }
    
    if (path_matcher_.is_wildcard_segment(segment_index)) {
        if (debug) {
            std::cerr << "    WILDCARD - checking directories" << std::endl;
        }
        
        try {
            for (const auto& entry : fs::directory_iterator(current_path)) {
                if (!entry.is_directory()) continue;
                
                std::string dir_name = entry.path().filename().string();
                
                if (debug) {
                    std::cerr << "      Checking: " << dir_name << std::endl;
                }
                
                if (exclude_filter_.is_directory_excluded(entry.path())) {
                    if (debug) std::cerr << "      -> EXCLUDED" << std::endl;
                    continue;
                }
                
                if (path_matcher_.matches_segment(dir_name, segment_index)) {
                    if (debug) std::cerr << "      -> MATCHED" << std::endl;
                    TreeNode child = build_tree(entry.path(), segment_index + 1, debug);
                    if (!child.is_excluded) {
                        node.children.push_back(std::move(child));
                    }
                } else if (debug) {
                    std::cerr << "      -> PRUNED (branch cut)" << std::endl;
                }
            }
        } catch (const fs::filesystem_error& e) {
            std::cerr << "Warning: Cannot read directory: " << current_path.string() << std::endl;
        }
    } else {
        if (debug) {
            std::cerr << "    EXACT match: \"" << segment << "\"" << std::endl;
        }
        
        fs::path next_path = current_path / segment;
        
        if (debug) {
            std::cerr << "      Checking: " << next_path.string() << std::endl;
        }
        
        if (fs::exists(next_path) && fs::is_directory(next_path)) {
            if (exclude_filter_.is_directory_excluded(next_path)) {
                if (debug) std::cerr << "      -> EXCLUDED" << std::endl;
                return node;
            }
            
            if (debug) std::cerr << "      -> FOUND" << std::endl;
            TreeNode child = build_tree(next_path, segment_index + 1, debug);
            if (!child.is_excluded) {
                node.children.push_back(std::move(child));
            }
        } else if (debug) {
            std::cerr << "      -> NOT FOUND (pruned)" << std::endl;
        }
    }
    
    return node;
}

void FileScanner::collect_files(TreeNode& node, bool debug) {
    if (node.is_excluded) return;
    
    if (node.should_collect_files) {
        if (debug) {
            std::cerr << "  Collecting files from: " << node.path.string() 
                      << " (leaf: " << (node.is_leaf ? "YES" : "NO") 
                      << ", recursive: " << (node.is_recursive ? "YES" : "NO") << ")" << std::endl;
        }
        
        try {
            if (fs::exists(node.path) && fs::is_directory(node.path)) {
                for (const auto& entry : fs::directory_iterator(node.path)) {
                    if (entry.is_directory()) continue;
                    
                    std::string fname = entry.path().filename().string();
                    
                    if (exclude_filter_.is_file_excluded(entry.path())) {
                        if (debug) std::cerr << "    [FILE] " << fname << " -> EXCLUDED" << std::endl;
                        continue;
                    }
                    
                    if (node.is_leaf) {
                        if (node.segment_index < path_matcher_.segments_count()) {
                            if (!path_matcher_.matches_segment(fname, node.segment_index)) {
                                if (debug) std::cerr << "    [FILE] " << fname << " -> SKIPPED (pattern mismatch)" << std::endl;
                                continue;
                            }
                        }
                    }
                    
                    if (node.is_recursive) {
                        size_t next_index = node.segment_index + 1;
                        if (next_index < path_matcher_.segments_count()) {
                            if (!path_matcher_.matches_segment(fname, next_index)) {
                                if (debug) std::cerr << "    [FILE] " << fname << " -> SKIPPED (pattern mismatch)" << std::endl;
                                continue;
                            }
                        }
                    }
                    
                    if (debug) std::cerr << "    [FILE] " << fname << " -> ADDED" << std::endl;
                    results_.push_back(entry.path());
                    if (callback_) callback_(entry.path());
                }
            }
        } catch (const fs::filesystem_error& e) {
            std::cerr << "Warning: Cannot read directory: " << node.path.string() << std::endl;
        }
        
        if (node.is_leaf) {
            return;
        }
    }
    
    for (auto& child : node.children) {
        collect_files(child, debug);
    }
}

bool FileScanner::is_directory(const fs::directory_entry& entry) const {
    try {
        return entry.is_directory();
    } catch (const fs::filesystem_error&) {
        return false;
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
    return result;
}

ScanResult FileScanner::scan(const std::string& pattern, const fs::path& root_path) {
    ScanOptions options;
    options.pattern = pattern;
    options.root_path = root_path;
    return scan(options);
}