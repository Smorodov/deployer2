#include "fuzzy_candidate_sorter.hpp"
#include "fuzzy_temp_file_io.hpp"

#include <algorithm>
#include <queue>


namespace {
bool fuzzyCandidateLess(const BuiltinFuzzyMatch& a, const BuiltinFuzzyMatch& b) {
    if (a.score != b.score) return a.score < b.score;
    return a.byteStart < b.byteStart;
}
}

FuzzyCandidateSorter::FuzzyCandidateSorter(size_t memoryLimitBytes) {
    capacity_ = std::max<size_t>(1, memoryLimitBytes / sizeof(BuiltinFuzzyMatch));
    buffer_.reserve(capacity_);
}
FuzzyCandidateSorter::~FuzzyCandidateSorter() {
    for (std::FILE* run : runs_) if (run) std::fclose(run);
}
bool FuzzyCandidateSorter::flushRun() {
    if (buffer_.empty()) return true;
    std::sort(buffer_.begin(), buffer_.end(), fuzzyCandidateLess);
    std::FILE* file = std::tmpfile();
    if (!file) { error_ = "cannot create temporary fuzzy candidate run"; return false; }
    const size_t written = std::fwrite(buffer_.data(), sizeof(BuiltinFuzzyMatch), buffer_.size(), file);
    if (written != buffer_.size() || std::fflush(file) != 0 || std::fseek(file, 0, SEEK_SET) != 0) {
        std::fclose(file); error_ = "cannot write temporary fuzzy candidate run"; return false;
    }
    runs_.push_back(file);
    buffer_.clear();
    return runs_.size() < 32 || compactRuns();
}

bool FuzzyCandidateSorter::compactRuns() {
    constexpr size_t fanIn = 32;
    while (runs_.size() >= fanIn) {
        std::FILE* merged = std::tmpfile();
        if (!merged) { error_ = "cannot create intermediate fuzzy merge run"; return false; }
        struct Head { BuiltinFuzzyMatch value; size_t run; };
        auto later = [](const Head& a, const Head& b) { return fuzzyCandidateLess(b.value, a.value); };
        std::priority_queue<Head, std::vector<Head>, decltype(later)> queue(later);
        bool ok = true;
        for (size_t i = 0; i < fanIn; ++i) {
            BuiltinFuzzyMatch item{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[i], item);
            if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({item, i});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete fuzzy candidate record during intermediate merge"; ok = false; break; }
        }
        while (ok && !queue.empty()) {
            Head head = queue.top(); queue.pop();
            if (std::fwrite(&head.value, sizeof(head.value), 1, merged) != 1) { error_ = "cannot write intermediate fuzzy merge run"; ok = false; break; }
            BuiltinFuzzyMatch next{};
            const auto read = fuzzy_temp_file_io::readRecord(runs_[head.run], next);
            if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({next, head.run});
            else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete fuzzy candidate record during intermediate merge"; ok = false; }
        }
        if (ok && (std::fflush(merged) != 0 || std::fseek(merged, 0, SEEK_SET) != 0)) { error_ = "cannot finalize intermediate fuzzy merge run"; ok = false; }
        if (!ok) { std::fclose(merged); return false; }
        for (size_t i = 0; i < fanIn; ++i) std::fclose(runs_[i]);
        runs_.erase(runs_.begin(), runs_.begin() + static_cast<std::ptrdiff_t>(fanIn));
        runs_.insert(runs_.begin(), merged);
    }
    return true;
}

bool FuzzyCandidateSorter::add(const BuiltinFuzzyMatch& candidate) {
    if (finished_ || !error_.empty()) return false;
    buffer_.push_back(candidate);
    return buffer_.size() < capacity_ || flushRun();
}
bool FuzzyCandidateSorter::finish(const Consumer& consume) {
    if (finished_ || !error_.empty()) return false;
    finished_ = true;
    if (runs_.empty()) {
        std::sort(buffer_.begin(), buffer_.end(), fuzzyCandidateLess);
        for (const auto& item : buffer_) if (!consume(item)) { error_ = "fuzzy candidate consumer rejected a record"; return false; }
        buffer_.clear(); return true;
    }
    if (!flushRun()) return false;
    struct Head { BuiltinFuzzyMatch value; size_t run; };
    auto later = [](const Head& a, const Head& b) { return fuzzyCandidateLess(b.value, a.value); };
    std::priority_queue<Head, std::vector<Head>, decltype(later)> queue(later);
    for (size_t i = 0; i < runs_.size(); ++i) {
        BuiltinFuzzyMatch item{};
        const auto read = fuzzy_temp_file_io::readRecord(runs_[i], item);
        if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({item, i});
        else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete temporary fuzzy candidate record"; return false; }
    }
    while (!queue.empty()) {
        Head head = queue.top(); queue.pop();
        if (!consume(head.value)) { error_ = "fuzzy candidate consumer rejected a record"; return false; }
        BuiltinFuzzyMatch next{};
        const auto read = fuzzy_temp_file_io::readRecord(runs_[head.run], next);
        if (read == fuzzy_temp_file_io::ReadResult::Record) queue.push({next, head.run});
        else if (read == fuzzy_temp_file_io::ReadResult::Error) { error_ = "cannot read complete temporary fuzzy candidate record"; return false; }
    }
    return true;
}
