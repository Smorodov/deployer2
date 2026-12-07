#include "fuzzy_candidate_sorter.hpp"
#include "../fuzzy_temp_file_io.hpp"
#include <cstdio>
#include <iostream>
#include <vector>

int main() {
    int failed = 0;
    auto check = [&](bool ok, const char* name) { std::cout << (ok ? "PASS " : "FAIL ") << name << '\n'; if (!ok) ++failed; };
    {
        std::FILE* file = std::tmpfile();
        uint64_t value = 0;
        check(file != nullptr, "temporary_io_test_file_created");
        if (file) {
            check(fuzzy_temp_file_io::readRecord(file, value) == fuzzy_temp_file_io::ReadResult::End,
                  "temporary_io_clean_eof_detected");
            const unsigned char partial[] = {0x11, 0x22, 0x33};
            check(std::fwrite(partial, 1, sizeof(partial), file) == sizeof(partial),
                  "temporary_io_partial_record_fixture_written");
            check(std::fflush(file) == 0 && std::fseek(file, 0, SEEK_SET) == 0,
                  "temporary_io_partial_record_fixture_rewound");
            check(fuzzy_temp_file_io::readRecord(file, value) == fuzzy_temp_file_io::ReadResult::Error,
                  "temporary_io_truncated_record_rejected");
            std::fclose(file);
        }
    }
    {
        FuzzyCandidateSorter sorter(sizeof(BuiltinFuzzyMatch) * 2);
        const double scores[] = {0.4, 0.1, 0.2, 0.1, 0.3, 0.2, 0.0};
        for (size_t i = 0; i < 7; ++i) { BuiltinFuzzyMatch m{}; m.found = true; m.score = scores[i]; m.byteStart = 100 - i; m.byteLength = 3; check(sorter.add(m), "add_candidate"); }
        std::vector<BuiltinFuzzyMatch> out;
        check(sorter.finish([&](const BuiltinFuzzyMatch& m) { out.push_back(m); return true; }), "external_merge_succeeds");
        bool ordered = out.size() == 7;
        for (size_t i = 1; i < out.size(); ++i) ordered = ordered &&
            (out[i-1].score < out[i].score || (out[i-1].score == out[i].score && out[i-1].byteStart < out[i].byteStart));
        check(ordered, "global_score_then_offset_order");
        check(sorter.runCount() >= 3, "bounded_buffer_spills_multiple_runs");
    }
    {
        FuzzyCandidateSorter sorter(sizeof(BuiltinFuzzyMatch));
        for (size_t i = 0; i < 200; ++i) {
            BuiltinFuzzyMatch m{}; m.found = true; m.score = static_cast<double>(200 - i) / 200.0;
            m.byteStart = i; m.byteLength = 1;
            check(sorter.add(m), "many_run_add");
        }
        check(sorter.runCount() < 32, "intermediate_merge_bounds_open_runs");
        size_t seen = 0; double previous = -1.0;
        check(sorter.finish([&](const BuiltinFuzzyMatch& m) { if (m.score < previous) return false; previous = m.score; ++seen; return true; }), "multi_pass_merge_succeeds");
        check(seen == 200, "multi_pass_merge_preserves_all_records");
    }
    {
        FuzzyCandidateSorter sorter(1);
        check(sorter.finish([](const BuiltinFuzzyMatch&) { return true; }), "empty_input_succeeds");
    }
    std::cout << "STAGE36_FUZZY_TEMP_IO_SORTER_RESULT=" << (failed == 0 ? "SUCCESS" : "FAILED") << " FAILED=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
