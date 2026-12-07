#include "../deployer_core.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <iostream>

int main() {
    int passed = 0, failed = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        (ok ? passed : failed)++;
    };
    const fs::path dir = fs::temp_directory_path() / "deployer3_stage13_tests";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    auto write = [&](const std::string& name, const std::vector<unsigned char>& bytes) {
        std::ofstream out(dir / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        return !out.fail();
    };
    auto read = [&](const std::string& name) {
        return readScriptLines((dir / name).string());
    };

    check(write("utf8.txt", {'h','i','\r','\n','o','k'}), "fixture_utf8_created");
    auto r = read("utf8.txt");
    check(r.success && r.encoding == FileEncoding::UTF8, "read_utf8_without_bom");
    check(r.lines == std::vector<std::string>({"hi", "ok"}), "utf8_lines_and_crlf");

    check(write("utf8_bom.txt", {0xEF,0xBB,0xBF,'A'}), "fixture_utf8_bom_created");
    r = read("utf8_bom.txt");
    check(r.success && r.lines == std::vector<std::string>({"A"}), "read_utf8_bom");

    check(write("utf16le.txt", {0xFF,0xFE,0x41,0x00,0x0A,0x00,0x3D,0xD8,0x00,0xDE}), "fixture_utf16le_created");
    r = read("utf16le.txt");
    check(r.success && r.encoding == FileEncoding::UTF16LE, "read_utf16le");
    check(r.lines.size() == 2 && r.lines[0] == "A" && r.lines[1] == "\xF0\x9F\x98\x80", "utf16le_surrogate_pair");

    check(write("utf16be.txt", {0xFE,0xFF,0x00,0x42,0x00,0x0A,0xD8,0x3D,0xDE,0x00}), "fixture_utf16be_created");
    r = read("utf16be.txt");
    check(r.success && r.encoding == FileEncoding::UTF16BE, "read_utf16be");
    check(r.lines.size() == 2 && r.lines[0] == "B" && r.lines[1] == "\xF0\x9F\x98\x80", "utf16be_surrogate_pair");

    check(write("empty.txt", {}), "fixture_empty_created");
    r = read("empty.txt");
    check(r.success && r.lines.empty(), "empty_file_is_successful_read");

    check(write("bad_utf8.txt", {0xC0,0xAF}), "fixture_bad_utf8_created");
    r = read("bad_utf8.txt");
    check(!r.success && r.error.find("invalid UTF-8") != std::string::npos, "reject_overlong_utf8");

    check(write("truncated_utf8.txt", {0xE2,0x82}), "fixture_truncated_utf8_created");
    r = read("truncated_utf8.txt");
    check(!r.success, "reject_truncated_utf8");

    check(write("utf16_odd.txt", {0xFF,0xFE,0x41}), "fixture_utf16_odd_created");
    r = read("utf16_odd.txt");
    check(!r.success && r.error.find("incomplete") != std::string::npos, "reject_odd_utf16_byte_count");

    check(write("utf16_high.txt", {0xFF,0xFE,0x00,0xD8}), "fixture_utf16_high_created");
    r = read("utf16_high.txt");
    check(!r.success && r.error.find("high surrogate") != std::string::npos, "reject_unpaired_high_surrogate");

    check(write("utf16_low.txt", {0xFF,0xFE,0x00,0xDC}), "fixture_utf16_low_created");
    r = read("utf16_low.txt");
    check(!r.success && r.error.find("low surrogate") != std::string::npos, "reject_unpaired_low_surrogate");

    r = read("does_not_exist.dpl");
    check(!r.success && r.error == "cannot open file", "missing_file_is_read_error");

    fs::remove_all(dir, ec);
    std::cout << "STAGE13_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED")
              << " PASSED=" << passed << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
