#include <iostream>
#include <cassert>
#include "filescanner.hpp"

void test_path_matcher_basic() {
    std::cout << "Testing PathMatcher basic..." << std::endl;
    PathMatcher matcher("/var/log/*.log");
    assert(matcher.segments_count() == 3);
    assert(matcher.get_segment_pattern(0) == "var");
    assert(matcher.get_segment_pattern(1) == "log");
    assert(matcher.get_segment_pattern(2) == "*.log");
    assert(matcher.is_wildcard_segment(0) == false);
    assert(matcher.is_wildcard_segment(1) == false);
    assert(matcher.is_wildcard_segment(2) == true);
    assert(matcher.matches_segment("app.log", 2) == true);
    assert(matcher.matches_segment("app.txt", 2) == false);
    std::cout << "  PASSED" << std::endl;
}

void test_path_matcher_complex() {
    std::cout << "Testing PathMatcher complex..." << std::endl;
    PathMatcher matcher("*/src/*.[hc](pp|)");
    assert(matcher.segments_count() == 3);
    assert(matcher.is_wildcard_segment(0) == true);
    assert(matcher.is_wildcard_segment(1) == false);
    assert(matcher.is_wildcard_segment(2) == true);
    assert(matcher.matches_segment("project", 0) == true);
    assert(matcher.matches_segment("main.cpp", 2) == true);
    assert(matcher.matches_segment("main.h", 2) == true);
    assert(matcher.matches_segment("main.c", 2) == true);
    assert(matcher.matches_segment("main.txt", 2) == false);
    std::cout << "  PASSED" << std::endl;
}

int main() {
    std::cout << "=== PathMatcher Tests ===" << std::endl;
    test_path_matcher_basic();
    test_path_matcher_complex();
    std::cout << "All PathMatcher tests passed!" << std::endl;
    return 0;
}