#include "deployer_core.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

namespace {
bool writeBytes(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}
bool readBytes(const fs::path& path, std::string& bytes) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return in.good() || in.eof();
}
}

int main() {
    const fs::path originalCwd = fs::current_path();
    const fs::path root = fs::temp_directory_path() / "deployer_stage23_patch_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    if (ec) return 2;
    fs::current_path(root, ec);
    if (ec) return 2;

    int failed = 0;
    auto check = [&](bool condition, const char* label) {
        std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';
        if (!condition) ++failed;
    };

    std::string original;
    original.reserve(4 * 1024 * 1024 + 32);
    for (int i = 0; i < 300000; ++i) original += "record=alpha;payload=0123456789\n";
    original += "tail=alpha";
    check(writeBytes("input.txt", original), "large_source_created");

    std::set<std::string> backedUp;
    PatchCommand first;
    first.searchText = "record=alpha";
    first.occurrenceSpec = "[2,LAST]";
    first.replaceText = "record=bravo";
    first.mode = SearchMode::EXACT;
    check(applyPatch("input.txt", first, "stage23-test", backedUp, false),
          "first_exact_patch_succeeds");

    std::string current, backup;
    check(readBytes("input.txt", current), "patched_file_readable");
    check(readBytes("backup/stage23-test/input.txt", backup), "backup_readable");
    check(backup == original, "backup_is_original_snapshot");
    check(current.find("record=bravo") != std::string::npos, "selected_occurrence_replaced");
    check(current.find("tail=alpha") != std::string::npos, "unselected_tail_preserved");

    PatchCommand second;
    second.searchText = "tail=alpha";
    second.occurrenceSpec = "LAST";
    second.replaceText = "tail=omega";
    second.mode = SearchMode::EXACT;
    check(applyPatch("input.txt", second, "stage23-test", backedUp, false),
          "second_patch_uses_current_file");
    current.clear(); backup.clear();
    check(readBytes("input.txt", current) && current.find("tail=omega") != std::string::npos,
          "second_patch_result_visible");
    check(readBytes("backup/stage23-test/input.txt", backup) && backup == original,
          "backup_remains_first_original_snapshot");

    // Stage 26: a match crossing the 64 KiB read boundary, binary NUL bytes,
    // OCCURRENCE=ALL, and a shrinking replacement are processed in bounded memory.
    std::string boundary(64 * 1024 - 2, 'q');
    boundary += "XYZ123";
    boundary.push_back('\0');
    boundary += "tailXYZ123";
    check(writeBytes("boundary.bin", boundary), "stream_boundary_binary_source_created");
    PatchCommand boundaryPatch;
    boundaryPatch.searchText = "XYZ123";
    boundaryPatch.occurrenceSpec = "ALL";
    boundaryPatch.replaceText = "R";
    boundaryPatch.mode = SearchMode::EXACT;
    check(applyPatch("boundary.bin", boundaryPatch, "stage26-boundary", backedUp, false),
          "stream_boundary_all_patch_succeeds");
    std::string boundaryResult;
    std::string boundaryExpected(64 * 1024 - 2, 'q');
    boundaryExpected += "R";
    boundaryExpected.push_back('\0');
    boundaryExpected += "tailR";
    check(readBytes("boundary.bin", boundaryResult) && boundaryResult == boundaryExpected,
          "stream_boundary_binary_all_result_exact");

    // Expanding replacement and deleting replacement are both handled without
    // shifting offsets or retaining the full file in memory.
    check(writeBytes("occurrence.txt", "one|one|one"), "occurrence_source_created");
    PatchCommand expandPatch;
    expandPatch.searchText = "one";
    expandPatch.occurrenceSpec = "LAST";
    expandPatch.replaceText = "a-much-longer-value";
    expandPatch.mode = SearchMode::EXACT;
    check(applyPatch("occurrence.txt", expandPatch, "stage26-occurrence", backedUp, false),
          "stream_last_expanding_patch_succeeds");
    PatchCommand deletePatch;
    deletePatch.searchText = "one";
    deletePatch.occurrenceSpec = "2";
    deletePatch.replaceText.clear();
    deletePatch.mode = SearchMode::EXACT;
    check(applyPatch("occurrence.txt", deletePatch, "stage26-occurrence", backedUp, false),
          "stream_empty_replacement_patch_succeeds");
    std::string occurrenceResult;
    check(readBytes("occurrence.txt", occurrenceResult) &&
          occurrenceResult == "one||a-much-longer-value",
          "stream_expanding_and_empty_replacements_exact");

    check(writeBytes("no-match.txt", "keep-this-content"), "stream_no_match_source_created");
    PatchCommand noMatchPatch;
    noMatchPatch.searchText = "not-present";
    noMatchPatch.occurrenceSpec = "ALL";
    noMatchPatch.replaceText = "changed";
    noMatchPatch.mode = SearchMode::EXACT;
    check(!applyPatch("no-match.txt", noMatchPatch, "stage26-no-match", backedUp, false),
          "stream_no_match_is_rejected");
    std::string noMatchResult;
    check(readBytes("no-match.txt", noMatchResult) && noMatchResult == "keep-this-content",
          "stream_no_match_keeps_original_target");

    fs::current_path(originalCwd, ec);
    fs::remove_all(root, ec);
    std::cout << "STAGE26_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED")
              << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
