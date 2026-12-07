#include "../deployer_core.hpp"
#include <iostream>
#include <string>
#include <vector>

#include <iostream>

int main() {
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failed;
    };

    auto dir = parseCommandLine("<@DIR@ 20261205123456 folder/subfolder>");
    check(dir.valid && dir.type == "DIR" && dir.timestamp == "20261205123456" && dir.path == "folder/subfolder", "parse_dir_marker");
    auto file = parseCommandLine("  <@FILE@ 20261205123456 release..txt>  ");
    check(file.valid && file.path == "release..txt", "parse_file_and_double_dot_filename");
    auto patch = parseCommandLine("<@PATCH@ 20261205123456 ./src/./module.cpp>");
    check(patch.valid && patch.path == "src/module.cpp", "parse_patch_normalizes_current_directory");
    auto close = parseCommandLine("<@ENDFILE@ 20261205123456>");
    check(close.valid && close.isClosing && close.type == "ENDFILE", "parse_closing_marker");
    check(!parseCommandLine("<@FILE@ 2026120512345 short.txt>").valid, "reject_short_timestamp");
    check(!parseCommandLine("<@FILE@ 2026120512345x file.txt>").valid, "reject_nondigit_timestamp");
    check(!parseCommandLine("<@UNKNOWN@ 20261205123456 file.txt>").valid, "reject_unknown_marker");
    check(parseCommandLine(std::string("\xEF\xBB\xBF") + "<@FILE@ 20261205123456 bom.txt>").valid, "parse_utf8_bom_prefix");
    check(!parseCommandLine("<@FILE@ 20261205123456 ../escape.txt>").valid, "reject_parent_traversal");
    check(!parseCommandLine("<@FILE@ 20261205123456 safe/../../escape.txt>").valid, "reject_nested_parent_traversal");
    check(normalizePath("folder/release..txt") == "folder/release..txt", "allow_double_dot_inside_filename");
    check(normalizePath("./folder//sub/./file.txt") == "folder/sub/file.txt", "normalize_repeated_separators");
    check(normalizePath("/outside/file.txt").empty(), "reject_posix_absolute_path");
    check(normalizePath("\\\\server\\share\\file.txt").empty(), "reject_unc_path");
    check(normalizePath("C:\\outside\\file.txt").empty(), "reject_windows_drive_path");

    const auto normal = parseOccurrence("[1,3-5,8]", 10);
    check(normal == std::vector<int>({1,3,4,5,8}), "occurrence_list_and_ranges");
    check(parseOccurrence("2147483648", 10).empty(), "reject_occurrence_integer_overflow");
    check(parseOccurrence("1-2147483648", 10).empty(), "reject_range_integer_overflow");
    check(parseOccurrence("[1,2x]", 10).empty(), "reject_malformed_mixed_occurrence_list");
    check(parseOccurrence("1-3", 2) == std::vector<int>({1,2}), "cap_range_to_available_occurrences");
    check(parseOccurrence("[1,5-3]", 10).empty(), "reject_reversed_range_without_partial_result");
    check(parseOccurrence("[1,0]", 10).empty(), "reject_zero_without_partial_result");
    check(isValidOccurrence("[1,3-5,7,LAST]"), "accept_documented_occurrence_list_with_last");
    check(parseOccurrence("[1,3-5,7,LAST]", 10) == std::vector<int>({1,3,4,5,7,10}), "parse_documented_occurrence_list_with_last");
    check(!isValidOccurrence("0") && !isValidOccurrence("[1,0]"), "reject_zero_occurrence_specs");
    check(!isValidOccurrence("2147483648") && !isValidOccurrence("1-2147483648"), "reject_occurrence_overflow_during_prevalidation");
    check(!isValidOccurrence("[1,,2]") && !isValidOccurrence("1-"), "reject_malformed_occurrence_specs");

    std::cout << "STAGE12_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED")
              << " PASSED=" << (26 - failed) << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
