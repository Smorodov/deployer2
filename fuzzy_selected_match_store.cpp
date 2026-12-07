#include "fuzzy_selected_match_store.hpp"
#include "fuzzy_temp_file_io.hpp"
#include <algorithm>
#include <cstdint>
#include <queue>
#include <limits>
#include <cstdio>
#ifndef _WIN32
#include <sys/types.h>
#endif


namespace {
bool seekFile(std::FILE* file, uint64_t offset, int origin) {
#ifdef _WIN32
    if (offset > static_cast<uint64_t>(std::numeric_limits<__int64>::max())) return false;
    return _fseeki64(file, static_cast<__int64>(offset), origin) == 0;
#else
    if (offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) return false;
    return fseeko(file, static_cast<off_t>(offset), origin) == 0;
#endif
}

bool spoolHasExpectedSize(std::FILE* file, size_t records) {
    if (records > std::numeric_limits<uint64_t>::max() / sizeof(FuzzySelectedMatchStore::Record)) return false;
    const uint64_t expected = static_cast<uint64_t>(records) * sizeof(FuzzySelectedMatchStore::Record);
    if (!seekFile(file, 0, SEEK_END)) return false;
#ifdef _WIN32
    const auto actual = _ftelli64(file);
#else
    const auto actual = ftello(file);
#endif
    return actual >= 0 && static_cast<uint64_t>(actual) == expected;
}

bool decodeRecord(const FuzzySelectedMatchStore::Record& record, size_t& start, size_t& length) {
    if (record.length == 0 || record.start > std::numeric_limits<size_t>::max() ||
        record.length > std::numeric_limits<size_t>::max() ||
        record.start > std::numeric_limits<uint64_t>::max() - record.length) return false;
    const uint64_t end = record.start + record.length;
    if (end > std::numeric_limits<size_t>::max()) return false;
    start = static_cast<size_t>(record.start);
    length = static_cast<size_t>(record.length);
    return true;
}
}

namespace {
bool lessRecord(const FuzzySelectedMatchStore::Record& a, const FuzzySelectedMatchStore::Record& b) {
    return a.start < b.start;
}
}
FuzzySelectedMatchStore::FuzzySelectedMatchStore(size_t limit) {
    capacity_ = std::max<size_t>(1, limit / sizeof(Record));
    buffer_.reserve(capacity_);
}
FuzzySelectedMatchStore::~FuzzySelectedMatchStore() {
    for (auto* f : runs_) if (f) std::fclose(f);
    if (sorted_) std::fclose(sorted_);
}
bool FuzzySelectedMatchStore::flushRun() {
    if (buffer_.empty()) return true;
    std::sort(buffer_.begin(), buffer_.end(), lessRecord);
    std::FILE* f = std::tmpfile();
    if (!f) { error_ = "cannot create selected FUZZY match run"; return false; }
    if (std::fwrite(buffer_.data(), sizeof(Record), buffer_.size(), f) != buffer_.size() ||
        std::fflush(f) != 0 || std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f); error_ = "cannot write selected FUZZY match run"; return false;
    }
    runs_.push_back(f); buffer_.clear(); return runs_.size() < 32 || compactRuns();
}

bool FuzzySelectedMatchStore::compactRuns() {
    constexpr size_t fanIn = 32;
    while (runs_.size() >= fanIn) {
        std::FILE* merged = std::tmpfile();
        if (!merged) { error_ = "cannot create intermediate selected FUZZY merge run"; return false; }
        struct Head { Record value; size_t run; };
        auto later = [](const Head& a, const Head& b) { return a.value.start > b.value.start; };
        std::priority_queue<Head, std::vector<Head>, decltype(later)> queue(later);
        bool ok = true;
        for (size_t i = 0; i < fanIn; ++i) {
            Record item{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[i], item);
            if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({item, i});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete selected FUZZY record during intermediate merge"; ok = false; break; }
        }
        while (ok && !queue.empty()) {
            Head head = queue.top(); queue.pop();
            if (std::fwrite(&head.value, sizeof(head.value), 1, merged) != 1) { error_ = "cannot write intermediate selected FUZZY merge run"; ok = false; break; }
            Record next{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[head.run], next);
            if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({next, head.run});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete selected FUZZY record during intermediate merge"; ok = false; }
        }
        if (ok && (std::fflush(merged) != 0 || std::fseek(merged, 0, SEEK_SET) != 0)) { error_ = "cannot finalize intermediate selected FUZZY merge run"; ok = false; }
        if (!ok) { std::fclose(merged); return false; }
        for (size_t i = 0; i < fanIn; ++i) std::fclose(runs_[i]);
        runs_.erase(runs_.begin(), runs_.begin() + static_cast<std::ptrdiff_t>(fanIn));
        runs_.insert(runs_.begin(), merged);
    }
    return true;
}

bool FuzzySelectedMatchStore::add(size_t start, size_t length) {
    if (finished_ || !error_.empty() || length == 0) return false;
    if (count_ == std::numeric_limits<size_t>::max()) { error_ = "too many selected FUZZY matches"; return false; }
    if (length == 0 || static_cast<uint64_t>(start) > std::numeric_limits<uint64_t>::max() - static_cast<uint64_t>(length)) { error_ = "invalid selected FUZZY match range"; return false; }
    buffer_.push_back({static_cast<uint64_t>(start), static_cast<uint64_t>(length)});
    ++count_;
    return buffer_.size() < capacity_ || flushRun();
}
bool FuzzySelectedMatchStore::finish() {
    if (finished_ || !error_.empty()) return false;
    finished_ = true;
    sorted_ = std::tmpfile();
    if (!sorted_) { error_ = "cannot create sorted selected FUZZY spool"; return false; }
    if (runs_.empty()) {
        std::sort(buffer_.begin(), buffer_.end(), lessRecord);
        if (!buffer_.empty() && std::fwrite(buffer_.data(), sizeof(Record), buffer_.size(), sorted_) != buffer_.size()) {
            error_ = "cannot write sorted selected FUZZY spool"; return false;
        }
        buffer_.clear();
    } else {
        if (!flushRun()) return false;
        struct Head { Record value; size_t run; };
        auto later = [](const Head& a, const Head& b) { return a.value.start > b.value.start; };
        std::priority_queue<Head, std::vector<Head>, decltype(later)> q(later);
        for (size_t i = 0; i < runs_.size(); ++i) {
            Record r{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[i], r);
            if (read == fuzzy_temp_file_io::ReadResult::Record) q.push({r, i});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete selected FUZZY record"; return false; }
        }
        while (!q.empty()) {
            auto h = q.top(); q.pop();
            if (std::fwrite(&h.value, sizeof(Record), 1, sorted_) != 1) { error_ = "cannot merge selected FUZZY runs"; return false; }
            Record next{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[h.run], next);
            if (read == fuzzy_temp_file_io::ReadResult::Record) q.push({next, h.run});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete selected FUZZY record"; return false; }
        }
    }
    if (std::fflush(sorted_) != 0) { error_ = "cannot flush sorted selected FUZZY spool"; return false; }
    if (!spoolHasExpectedSize(sorted_, count_)) { error_ = "selected FUZZY spool size does not match its record count"; return false; }
    if (!seekFile(sorted_, 0, SEEK_SET)) { error_ = "cannot rewind sorted selected FUZZY spool"; return false; }
    return true;
}
bool FuzzySelectedMatchStore::forEachReverse(const Consumer& consume) {
    if (!finished_ || !sorted_ || !error_.empty()) return false;
    if (!spoolHasExpectedSize(sorted_, count_)) { error_ = "selected FUZZY spool size mismatch before reverse replay"; return false; }
    for (size_t i = count_; i > 0; --i) {
        const uint64_t index = static_cast<uint64_t>(i - 1);
        if (index > std::numeric_limits<uint64_t>::max() / sizeof(Record)) { error_ = "selected FUZZY spool offset overflow"; return false; }
        const uint64_t offset = index * sizeof(Record);
        if (!seekFile(sorted_, offset, SEEK_SET)) { error_ = "cannot seek selected FUZZY spool"; return false; }
        Record r{};
        if (fuzzy_temp_file_io::readRecord(sorted_, r) != fuzzy_temp_file_io::ReadResult::Record) { error_ = "cannot read complete selected FUZZY spool record"; return false; }
        size_t start = 0, length = 0;
        if (!decodeRecord(r, start, length)) { error_ = "invalid selected FUZZY spool record"; return false; }
        if (!consume(start, length)) return false;
    }
    return true;
}

bool FuzzySelectedMatchStore::forEachForward(const Consumer& consume) {
    if (!finished_ || !sorted_ || !error_.empty()) return false;
    if (!spoolHasExpectedSize(sorted_, count_)) { error_ = "selected FUZZY spool size mismatch before forward replay"; return false; }
    if (!seekFile(sorted_, 0, SEEK_SET)) { error_ = "cannot rewind selected FUZZY spool"; return false; }
    for (size_t i = 0; i < count_; ++i) {
        Record r{};
        if (fuzzy_temp_file_io::readRecord(sorted_, r) != fuzzy_temp_file_io::ReadResult::Record) { error_ = "cannot read complete selected FUZZY spool record"; return false; }
        size_t start = 0, length = 0;
        if (!decodeRecord(r, start, length)) { error_ = "invalid selected FUZZY spool record"; return false; }
        if (!consume(start, length)) return false;
    }
    return true;
}
