#include <iostream>
#include <cassert>
#include "filescanner.hpp"

void test_exclude_filter_basic() {
    std::cout << "Testing ExcludeFilter basic..." << std::endl;
    ExcludeFilter filter;
    filter.add_file_pattern("*.tmp");
    filter.add_file_pattern("*.log");
    filter.add_directory_pattern("node_modules");
    filter.add_directory_pattern(".git");
    assert(filter.is_file_excluded_by_name("temp.tmp") == true);
    assert(filter.is_file_excluded_by_name("file.log") == true);
    assert(filter.is_file_excluded_by_name("file.txt") == false);
    assert(filter.is_directory_excluded_by_name("node_modules") == true);
    assert(filter.is_directory_excluded_by_name(".git") == true);
    assert(filter.is_directory_excluded_by_name("src") == false);
    std::cout << "  PASSED" << std::endl;
}

void test_exclude_filter_complex() {
    std::cout << "Testing ExcludeFilter complex..." << std::endl;
    ExcludeFilter filter;
    filter.add_file_pattern("temp*");
    filter.add_file_pattern("*.backup");
    filter.add_directory_pattern("*cache");
    filter.add_directory_pattern("build*");
    assert(filter.is_file_excluded_by_name("temp1.tmp") == true);
    assert(filter.is_file_excluded_by_name("file.backup") == true);
    assert(filter.is_file_excluded_by_name("file.txt") == false);
    assert(filter.is_directory_excluded_by_name("cache") == true);
    assert(filter.is_directory_excluded_by_name("webcache") == true);
    assert(filter.is_directory_excluded_by_name("build") == true);
    assert(filter.is_directory_excluded_by_name("build_debug") == true);
    assert(filter.is_directory_excluded_by_name("src") == false);
    std::cout << "  PASSED" << std::endl;
}

int main() {
    std::cout << "=== ExcludeFilter Tests ===" << std::endl;
    test_exclude_filter_basic();
    test_exclude_filter_complex();
    std::cout << "All ExcludeFilter tests passed!" << std::endl;
    return 0;
}