#pragma once

#include <cstdio>

// Distinguishes a clean end-of-file from a truncated record or an I/O error.
// fread(record, sizeof(record), 1, ...) cannot report how many bytes of a
// partially written record were consumed, so read in bytes instead.
namespace fuzzy_temp_file_io {
enum class ReadResult { Record, End, Error };

template <typename Record>
ReadResult readRecord(std::FILE* file, Record& record) noexcept {
    if (!file) return ReadResult::Error;
    const std::size_t bytes = std::fread(&record, 1, sizeof(Record), file);
    if (bytes == sizeof(Record)) return ReadResult::Record;
    if (std::ferror(file)) return ReadResult::Error;
    if (bytes == 0 && std::feof(file)) return ReadResult::End;
    return ReadResult::Error; // partial record: corrupted/truncated spool
}
}
