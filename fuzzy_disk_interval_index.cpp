#include "fuzzy_disk_interval_index.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>

namespace {
bool seek64(std::FILE* f, uint64_t offset) {
#ifdef _WIN32
    if (offset > static_cast<uint64_t>(std::numeric_limits<__int64>::max())) return false;
    return _fseeki64(f, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
    if (offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) return false;
    return fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

size_t bitmapBytes(size_t sourceSize) {
    return sourceSize / 8 + (sourceSize % 8 != 0 ? 1u : 0u);
}

bool pageOffset(size_t page, size_t pageBytes, uint64_t& offset) {
    if (pageBytes == 0 || page > std::numeric_limits<uint64_t>::max() / pageBytes) return false;
    offset = static_cast<uint64_t>(page) * static_cast<uint64_t>(pageBytes);
    return true;
}
}

FuzzyDiskIntervalIndex::FuzzyDiskIntervalIndex(size_t sourceSize, size_t cacheBytes)
    : sourceSize_(sourceSize), cacheBytes_(std::max<size_t>(4096, cacheBytes)) {
    if (cacheBytes_ > std::numeric_limits<size_t>::max() - 4095) {
        error_ = "fuzzy interval cache size overflow";
        return;
    }
    cacheBytes_ = (cacheBytes_ + 4095) & ~size_t(4095);
    try {
        cache_.resize(cacheBytes_);
    } catch (const std::bad_alloc&) {
        error_ = "cannot allocate fuzzy interval cache";
        return;
    } catch (const std::length_error&) {
        error_ = "fuzzy interval cache size is not representable";
        return;
    }
    file_ = std::tmpfile();
    if (!file_) { error_ = "cannot create fuzzy interval bitmap"; return; }
    const size_t bytes = bitmapBytes(sourceSize_);
    if (bytes) {
        const uint64_t last = static_cast<uint64_t>(bytes - 1);
        if (!seek64(file_, last) || std::fputc(0, file_) == EOF || std::fflush(file_) != 0)
            error_ = "cannot initialize fuzzy interval bitmap";
    }
}

FuzzyDiskIntervalIndex::~FuzzyDiskIntervalIndex() { if (file_) std::fclose(file_); }

bool FuzzyDiskIntervalIndex::flushPage() {
    if (!dirty_ || page_ == static_cast<size_t>(-1)) return true;
    uint64_t offset = 0;
    if (!pageOffset(page_, cacheBytes_, offset)) {
        error_ = "fuzzy interval page offset overflow";
        return false;
    }
    const size_t total = bitmapBytes(sourceSize_);
    if (offset > total) {
        error_ = "fuzzy interval page offset exceeds bitmap";
        return false;
    }
    const size_t count = std::min(cacheBytes_, total - static_cast<size_t>(offset));
    if (!seek64(file_, offset) || std::fwrite(cache_.data(), 1, count, file_) != count || std::fflush(file_) != 0) {
        error_ = "cannot flush fuzzy interval bitmap";
        return false;
    }
    dirty_ = false;
    return true;
}

bool FuzzyDiskIntervalIndex::loadPage(size_t page) {
    if (page_ == page) return true;
    if (!flushPage()) return false;
    std::fill(cache_.begin(), cache_.end(), 0);
    uint64_t offset = 0;
    if (!pageOffset(page, cacheBytes_, offset)) {
        error_ = "fuzzy interval page offset overflow";
        return false;
    }
    const size_t total = bitmapBytes(sourceSize_);
    if (offset > total) {
        error_ = "fuzzy interval page offset exceeds bitmap";
        return false;
    }
    const size_t count = std::min(cacheBytes_, total - static_cast<size_t>(offset));
    if (count && (!seek64(file_, offset) || std::fread(cache_.data(), 1, count, file_) != count)) {
        error_ = "cannot read fuzzy interval bitmap";
        return false;
    }
    page_ = page;
    return true;
}

bool FuzzyDiskIntervalIndex::bitAt(size_t offset, bool& value) {
    if (offset >= sourceSize_) { error_ = "fuzzy interval byte offset is outside source"; return false; }
    const size_t byte = offset / 8;
    const size_t page = byte / cacheBytes_;
    if (!loadPage(page)) return false;
    value = (cache_[byte % cacheBytes_] & (1u << (offset % 8))) != 0;
    return true;
}

bool FuzzyDiskIntervalIndex::setBit(size_t offset) {
    if (offset >= sourceSize_) { error_ = "fuzzy interval byte offset is outside source"; return false; }
    const size_t byte = offset / 8;
    const size_t page = byte / cacheBytes_;
    if (!loadPage(page)) return false;
    cache_[byte % cacheBytes_] |= static_cast<unsigned char>(1u << (offset % 8));
    dirty_ = true;
    return true;
}

bool FuzzyDiskIntervalIndex::accept(size_t begin, size_t length) {
    if (!error_.empty() || !file_) return false;
    if (length == 0 || begin > sourceSize_ || length > sourceSize_ - begin) return false;
    const size_t end = begin + length; // proven not to overflow by the range check above
    for (size_t i = begin; i < end; ++i) {
        bool occupied = false;
        if (!bitAt(i, occupied)) return false;
        if (occupied) return false;
    }
    for (size_t i = begin; i < end; ++i) if (!setBit(i)) return false;
    return true;
}
