#include "deployer_core.hpp"
#include "exact_stream_matcher.hpp"
#include "fuzzy_stream_matcher.hpp"
#include "fuzzy_disk_interval_index.hpp"
#include "fuzzy_selected_match_store.hpp"

#include <cmath>
#include <limits>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <filesystem>
#include <climits>
#include <locale>
#include <memory>
#include <cwchar>
#include <cctype>
#include <set>
#include <map>
#include <regex>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <charconv>
#include <string_view>
#include <ctime>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#include <winternl.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

fs::path pathFromUtf8(const std::string& value) {
    return fs::u8path(value);
}

// ============================================================
// НАСТРОЙКА ЛОКАЛИ И КОНСОЛИ
// ============================================================

void setupEnvironment() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    
    const char* locales[] = {".UTF-8", ".65001", "ru_RU.UTF-8", "en_US.UTF-8", ""};
    
    for (const char* loc : locales) {
        if (strlen(loc) == 0) {
            std::locale::global(std::locale::classic());
            std::setlocale(LC_ALL, "C");
            break;
        }
        try {
            std::locale::global(std::locale(loc));
            std::setlocale(LC_ALL, loc);
            break;
        } catch (...) {}
    }
    
    std::setlocale(LC_CTYPE, ".UTF-8");
    std::ios_base::sync_with_stdio(false);
    std::wcout.imbue(std::locale());
    std::wcin.imbue(std::locale());
}

std::string getCurrentLocale() {
    return std::setlocale(LC_ALL, NULL);
}

// ============================================================
// ВАЛИДАЦИЯ
// ============================================================

bool isValidOccurrence(const std::string& spec) {
    // The list form intentionally supports LAST as documented, including
    // combinations such as [1,3-5,7,LAST]. Zero and values outside int range
    // are rejected here, before deployment starts (not later in parseOccurrence).
    static const std::regex occRegex(
        R"(^(ALL|LAST|[1-9][0-9]*|[1-9][0-9]*-[1-9][0-9]*|\[(?:[1-9][0-9]*(?:-[1-9][0-9]*)?|LAST)(?:,(?:[1-9][0-9]*(?:-[1-9][0-9]*)?|LAST))*\])$)"
    );
    if (!std::regex_match(spec, occRegex)) return false;
    if (spec == "ALL" || spec == "LAST") return true;

    auto positiveInt = [](const std::string& value, int& parsed) {
        const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
        return result.ec == std::errc{} && result.ptr == value.data() + value.size() && parsed > 0;
    };
    auto validItem = [&](const std::string& item) {
        if (item == "LAST") return true;
        const size_t dash = item.find('-');
        if (dash == std::string::npos) {
            int number = 0;
            return positiveInt(item, number);
        }
        int first = 0, last = 0;
        return positiveInt(item.substr(0, dash), first) &&
               positiveInt(item.substr(dash + 1), last) && first <= last;
    };

    if (spec.front() != '[') return validItem(spec);
    const std::string body = spec.substr(1, spec.size() - 2);
    std::stringstream stream(body);
    std::string item;
    while (std::getline(stream, item, ',')) {
        if (!validItem(item)) return false;
    }
    return true;
}

bool hasForbiddenChars(const std::string& path) {
    std::regex forbiddenRegex(R"([<>:\"|?*])");
    return std::regex_search(path, forbiddenRegex);
}

// ============================================================
// КОНВЕРТАЦИЯ И КОДИРОВКИ
// ============================================================

// Строгая политика кодировок для DPL:
// - UTF-8 (с BOM или без BOM) — основной формат;
// - UTF-16LE и UTF-16BE поддерживаются только с соответствующим BOM;
// - некорректные последовательности и неполные кодовые единицы — ошибка;
// - файл без BOM трактуется как UTF-8, включая ASCII.
namespace {
void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool isValidUtf8(const std::string& s, size_t& badOffset) {
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c <= 0x7F) { ++i; continue; }
        size_t count = 0;
        uint32_t cp = 0;
        if (c >= 0xC2 && c <= 0xDF) { count = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { count = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { count = 4; cp = c & 0x07; }
        else { badOffset = i; return false; }
        if (i + count > s.size()) { badOffset = i; return false; }
        for (size_t j = 1; j < count; ++j) {
            const unsigned char d = static_cast<unsigned char>(s[i + j]);
            if ((d & 0xC0) != 0x80) { badOffset = i + j; return false; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if ((count == 3 && cp < 0x800) || (count == 4 && cp < 0x10000) ||
            (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
            badOffset = i; return false;
        }
        ++i;
        if (count > 1) i += count - 1;
    }
    return true;
}

bool decodeUtf16(const std::vector<unsigned char>& bytes, size_t offset,
                 bool littleEndian, std::string& output, std::string& error) {
    if ((bytes.size() - offset) % 2 != 0) {
        error = "UTF-16 file ends with an incomplete 16-bit code unit";
        return false;
    }
    auto unitAt = [&](size_t i) -> uint16_t {
        if (littleEndian)
            return static_cast<uint16_t>(bytes[i] | (static_cast<uint16_t>(bytes[i + 1]) << 8));
        return static_cast<uint16_t>((static_cast<uint16_t>(bytes[i]) << 8) | bytes[i + 1]);
    };
    for (size_t i = offset; i < bytes.size(); i += 2) {
        uint32_t cp = unitAt(i);
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (i + 3 >= bytes.size()) {
                error = "UTF-16 high surrogate is not followed by a low surrogate";
                return false;
            }
            const uint32_t low = unitAt(i + 2);
            if (low < 0xDC00 || low > 0xDFFF) {
                error = "UTF-16 high surrogate is followed by an invalid code unit";
                return false;
            }
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            i += 2;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            error = "UTF-16 contains an unpaired low surrogate";
            return false;
        }
        appendUtf8(output, cp);
    }
    return true;
}

std::vector<std::string> splitTextLines(const std::string& text) {
    std::vector<std::string> lines;
    size_t begin = 0;
    while (begin < text.size()) {
        size_t end = text.find('\n', begin);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(begin, end - begin);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        if (end == text.size()) break;
        begin = end + 1;
    }
    return lines;
}
} // namespace

namespace {
bool resolveWorkspacePath(const std::string& relativePath, fs::path& resolved, std::string* reason = nullptr);
}

bool fileExists(const std::string& path) {
    fs::path resolved;
    if (!resolveWorkspacePath(path, resolved)) return false;
    std::error_code ec;
    return fs::is_regular_file(resolved, ec) && !ec;
}

FileReadResult readScriptLines(const std::string& filename, bool debug) {
    FileReadResult result;
    std::ifstream file(pathFromUtf8(filename), std::ios::binary);
    if (!file.is_open()) {
        result.error = "cannot open file";
        return result;
    }

    std::vector<unsigned char> bytes;
    char buffer[64 * 1024];
    while (file) {
        file.read(buffer, sizeof(buffer));
        const std::streamsize count = file.gcount();
        if (count > 0) bytes.insert(bytes.end(), buffer, buffer + count);
    }
    if (file.bad()) {
        result.error = "I/O error while reading file";
        return result;
    }
    if (!file.eof()) {
        result.error = "unexpected stream state while reading file";
        return result;
    }

    size_t offset = 0;
    std::string decoded;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        result.encoding = FileEncoding::UTF8;
        offset = 3;
    } else if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        result.encoding = FileEncoding::UTF16LE;
        offset = 2;
        if (!decodeUtf16(bytes, offset, true, decoded, result.error)) return result;
    } else if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
        result.encoding = FileEncoding::UTF16BE;
        offset = 2;
        if (!decodeUtf16(bytes, offset, false, decoded, result.error)) return result;
    }

    if (result.encoding == FileEncoding::UTF8) {
        if (bytes.size() > offset) {
            decoded.assign(reinterpret_cast<const char*>(bytes.data() + offset), bytes.size() - offset);
        }
        size_t badOffset = 0;
        if (!isValidUtf8(decoded, badOffset)) {
            result.error = "invalid UTF-8 sequence at byte offset " + std::to_string(offset + badOffset);
            return result;
        }
    }

    result.lines = splitTextLines(decoded);
    result.success = true;
    if (debug) {
        const char* name = result.encoding == FileEncoding::UTF8 ? "UTF-8" :
                           result.encoding == FileEncoding::UTF16LE ? "UTF-16LE" : "UTF-16BE";
        std::cout << "Read " << name << " file, " << bytes.size() << " bytes, "
                  << result.lines.size() << " lines" << std::endl;
    }
    return result;
}


namespace {

bool samePathComponent(const fs::path& left, const fs::path& right) {
#ifdef _WIN32
    return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
    return left == right;
#endif
}

#ifdef _WIN32
// Windows handle-relative workspace access. NtCreateFile accepts a parent
// directory handle in OBJECT_ATTRIBUTES::RootDirectory, avoiding a second
// pathname lookup from the process current directory for every component.
using NtCreateFileFunction = NTSTATUS (NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES,
    PIO_STATUS_BLOCK, PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);

struct WindowsWorkspaceParent {
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::wstring leaf;
    WindowsWorkspaceParent() = default;
    WindowsWorkspaceParent(const WindowsWorkspaceParent&) = delete;
    WindowsWorkspaceParent& operator=(const WindowsWorkspaceParent&) = delete;
    ~WindowsWorkspaceParent() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

NtCreateFileFunction getNtCreateFile() {
    static NtCreateFileFunction function = []() -> NtCreateFileFunction {
        HMODULE module = GetModuleHandleW(L"ntdll.dll");
        return module ? reinterpret_cast<NtCreateFileFunction>(GetProcAddress(module, "NtCreateFile")) : nullptr;
    }();
    return function;
}

bool ntOpenRelative(HANDLE parent, const std::wstring& name, ACCESS_MASK access,
                    ULONG disposition, ULONG options, HANDLE& result, std::string& error) {
    auto ntCreateFile = getNtCreateFile();
    if (!ntCreateFile) { error = "NtCreateFile is unavailable"; return false; }
    UNICODE_STRING unicodeName{};
    unicodeName.Buffer = const_cast<PWSTR>(name.c_str());
    unicodeName.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    unicodeName.MaximumLength = unicodeName.Length;
    OBJECT_ATTRIBUTES attributes{};
    attributes.Length = sizeof(attributes);
    attributes.RootDirectory = parent;
    attributes.ObjectName = &unicodeName;
    attributes.Attributes = OBJ_CASE_INSENSITIVE | 0x00001000UL; // OBJ_DONT_REPARSE
    IO_STATUS_BLOCK io{};
    HANDLE opened = INVALID_HANDLE_VALUE;
    const NTSTATUS status = ntCreateFile(&opened, access | SYNCHRONIZE, &attributes, &io,
        nullptr, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        disposition, options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT,
        nullptr, 0);
    if (status < 0) {
        using RtlNtStatusToDosErrorFunction = ULONG (WINAPI*)(NTSTATUS);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto convert = ntdll ? reinterpret_cast<RtlNtStatusToDosErrorFunction>(
            GetProcAddress(ntdll, "RtlNtStatusToDosError")) : nullptr;
        const DWORD winError = convert ? convert(status) : ERROR_ACCESS_DENIED;
        error = "relative handle open failed (NTSTATUS " + std::to_string(static_cast<unsigned long>(status)) +
                ", Win32 " + std::to_string(winError) + ")";
        return false;
    }
    FILE_ATTRIBUTE_TAG_INFO tag{};
    if (!GetFileInformationByHandleEx(opened, FileAttributeTagInfo, &tag, sizeof(tag)) ||
        (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        const DWORD code = GetLastError();
        CloseHandle(opened);
        error = "reparse points are not allowed (Win32 " + std::to_string(code) + ")";
        return false;
    }
    result = opened;
    return true;
}

bool splitWindowsWorkspaceComponents(const std::string& relative, std::vector<std::wstring>& parts,
                                     std::string& error) {
    if (relative.empty() || relative.front() == '/' || relative.front() == '\\') {
        error = "path must be relative to the workspace"; return false;
    }
    std::string normalized = relative;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    std::stringstream stream(normalized);
    std::string part;
    while (std::getline(stream, part, '/')) {
        if (part.empty() || part == "." || part == "..") {
            error = "empty, current-directory, or parent-directory component is not allowed"; return false;
        }
        parts.push_back(pathFromUtf8(part).wstring());
    }
    return !parts.empty();
}

bool openWindowsWorkspaceParent(const std::string& relative, bool createParents,
                                WindowsWorkspaceParent& result, std::string& error) {
    std::vector<std::wstring> parts;
    if (!splitWindowsWorkspaceComponents(relative, parts, error)) return false;
    HANDLE current = CreateFileW(L".", FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (current == INVALID_HANDLE_VALUE) {
        error = "cannot open workspace root (Win32 " + std::to_string(GetLastError()) + ")"; return false;
    }
    FILE_ATTRIBUTE_TAG_INFO rootTag{};
    if (!GetFileInformationByHandleEx(current, FileAttributeTagInfo, &rootTag, sizeof(rootTag)) ||
        (rootTag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (rootTag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        CloseHandle(current); error = "workspace root is not a regular directory"; return false;
    }
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        HANDLE next = INVALID_HANDLE_VALUE;
        if (!ntOpenRelative(current, parts[i], FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_READ_ATTRIBUTES,
                            FILE_OPEN, FILE_DIRECTORY_FILE, next, error)) {
            if (!createParents) { CloseHandle(current); return false; }
            std::string createError;
            HANDLE created = INVALID_HANDLE_VALUE;
            if (!ntOpenRelative(current, parts[i], FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_READ_ATTRIBUTES,
                                FILE_CREATE, FILE_DIRECTORY_FILE, created, createError)) {
                // If another process created the directory concurrently, reopen it securely.
                if (!ntOpenRelative(current, parts[i], FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_READ_ATTRIBUTES,
                                    FILE_OPEN, FILE_DIRECTORY_FILE, next, error)) {
                    CloseHandle(current); error = createError + "; " + error; return false;
                }
            } else next = created;
        }
        CloseHandle(current);
        current = next;
    }
    result.handle = current;
    result.leaf = parts.back();
    return true;
}

bool markWindowsHandleForDeletion(HANDLE handle) {
    FILE_DISPOSITION_INFO disposition{};
    disposition.DeleteFile = TRUE;
    return SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition)) != 0;
}

// Use the native NT layout explicitly instead of the SDK/MinGW FILE_RENAME_INFO
// declaration. The first field is BOOLEAN (one byte), not BOOL (four bytes).
// Keeping the native structure local avoids header-version ABI differences.
struct NativeFileRenameInformation {
    BOOLEAN ReplaceIfExists;
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[1];
};
static_assert(sizeof(BOOLEAN) == 1, "Windows BOOLEAN must be one byte");
static_assert(offsetof(NativeFileRenameInformation, RootDirectory) == (sizeof(void*) == 8 ? 8u : 4u),
              "Unexpected native FILE_RENAME_INFORMATION RootDirectory offset");
using NtSetInformationFileFunction = NTSTATUS (NTAPI*)(HANDLE, PIO_STATUS_BLOCK,
    PVOID, ULONG, ULONG);

NtSetInformationFileFunction getNtSetInformationFile() {
    static NtSetInformationFileFunction function = []() -> NtSetInformationFileFunction {
        HMODULE module = GetModuleHandleW(L"ntdll.dll");
        return module ? reinterpret_cast<NtSetInformationFileFunction>(
            GetProcAddress(module, "NtSetInformationFile")) : nullptr;
    }();
    return function;
}

bool renameWindowsHandle(HANDLE handle, HANDLE parent, const std::wstring& name,
                         bool replace, std::string& error) {
    auto ntSetInformationFile = getNtSetInformationFile();
    if (!ntSetInformationFile) {
        error = "NtSetInformationFile is unavailable";
        return false;
    }
    if (name.empty() || name.size() > (std::numeric_limits<ULONG>::max() / sizeof(WCHAR))) {
        error = "invalid destination filename length";
        return false;
    }
    const ULONG nameBytes = static_cast<ULONG>(name.size() * sizeof(WCHAR));
    const size_t nameOffset = offsetof(NativeFileRenameInformation, FileName);
    const size_t bytes = nameOffset + static_cast<size_t>(nameBytes);
    std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
    auto* info = reinterpret_cast<NativeFileRenameInformation*>(storage.data());
    std::memset(info, 0, bytes);
    info->ReplaceIfExists = replace ? TRUE : FALSE;
    info->RootDirectory = parent;
    info->FileNameLength = nameBytes;
    std::memcpy(info->FileName, name.data(), nameBytes);
    IO_STATUS_BLOCK io{};
    // FileRenameInformation is information class 10 in the NT file API.
    const NTSTATUS status = ntSetInformationFile(handle, &io, info,
        static_cast<ULONG>(bytes), 10UL);
    if (status < 0) {
        using RtlNtStatusToDosErrorFunction = ULONG (WINAPI*)(NTSTATUS);
        HMODULE module = GetModuleHandleW(L"ntdll.dll");
        auto convert = module ? reinterpret_cast<RtlNtStatusToDosErrorFunction>(
            GetProcAddress(module, "RtlNtStatusToDosError")) : nullptr;
        const ULONG winError = convert ? convert(status) : ERROR_INVALID_PARAMETER;
        error = "native handle-relative rename failed (NTSTATUS " +
                std::to_string(static_cast<unsigned long>(status)) + ", Win32 " +
                std::to_string(winError) + ")";
        return false;
    }
    return true;
}

// Resolve the deepest existing path component through the Windows object
// manager. std::filesystem::weakly_canonical in some MinGW runtimes does not
// consistently resolve directory junctions, so use a handle-based final path.
bool windowsFinalPath(const fs::path& input, fs::path& output, std::string* error) {
    HANDLE handle = CreateFileW(input.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (error) *error = "cannot open path for final-path resolution (Win32 " +
                            std::to_string(GetLastError()) + ")";
        return false;
    }
    const DWORD needed = GetFinalPathNameByHandleW(handle, nullptr, 0,
        FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (needed == 0) {
        const DWORD code = GetLastError();
        CloseHandle(handle);
        if (error) *error = "GetFinalPathNameByHandleW failed (Win32 " + std::to_string(code) + ")";
        return false;
    }
    std::wstring buffer(static_cast<size_t>(needed) + 1, L'\0');
    const DWORD written = GetFinalPathNameByHandleW(handle, buffer.data(),
        static_cast<DWORD>(buffer.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    const DWORD code = GetLastError();
    CloseHandle(handle);
    if (written == 0 || written >= buffer.size()) {
        if (error) *error = "cannot obtain final path (Win32 " + std::to_string(code) + ")";
        return false;
    }
    buffer.resize(written);

    // GetFinalPathNameByHandleW returns extended-length paths (\\?\C:\...)
    // even for ordinary DOS paths. MinGW's std::filesystem path iterator and
    // several filesystem operations do not treat that prefix consistently.
    // Convert the result back to a normal DOS/UNC path before comparing it
    // with paths originating from current_path().
    const std::wstring extendedUncPrefix = LR"(\\?\UNC\)";
    const std::wstring extendedDosPrefix = LR"(\\?\)";
    if (buffer.rfind(extendedUncPrefix, 0) == 0) {
        buffer = L"\\\\" + buffer.substr(extendedUncPrefix.size());
    } else if (buffer.rfind(extendedDosPrefix, 0) == 0) {
        buffer.erase(0, extendedDosPrefix.size());
    }

    output = fs::path(buffer);
    return true;
}

bool windowsResolveExistingPrefix(const fs::path& input, fs::path& output,
                                  std::string* error) {
    fs::path probe = input;
    std::vector<fs::path> missing;
    std::error_code ec;
    while (!probe.empty() && !fs::exists(probe, ec)) {
        if (ec) {
            if (error) *error = "cannot inspect target path: " + ec.message();
            return false;
        }
        const fs::path name = probe.filename();
        if (name.empty()) break;
        missing.push_back(name);
        const fs::path parent = probe.parent_path();
        if (parent == probe) break;
        probe = parent;
    }
    if (probe.empty() || !fs::exists(probe, ec) || ec) {
        if (error) *error = "no existing path prefix for target";
        return false;
    }
    fs::path finalPrefix;
    if (!windowsFinalPath(probe, finalPrefix, error)) return false;
    for (auto it = missing.rbegin(); it != missing.rend(); ++it) finalPrefix /= *it;
    output = finalPrefix.lexically_normal();
    return true;
}
#endif

#ifndef _WIN32
// POSIX workspace operations are anchored to an open directory descriptor.
// Every existing parent component is opened with O_NOFOLLOW, so a symlink
// swapped into the path cannot redirect a later open/rename outside the root.
struct PosixWorkspaceParent {
    int fd = -1;
    std::string leaf;
    PosixWorkspaceParent() = default;
    PosixWorkspaceParent(const PosixWorkspaceParent&) = delete;
    PosixWorkspaceParent& operator=(const PosixWorkspaceParent&) = delete;
    ~PosixWorkspaceParent() { if (fd >= 0) ::close(fd); }
};

bool splitWorkspaceComponents(const std::string& relative, std::vector<std::string>& parts,
                              std::string& error) {
    if (relative.empty() || relative.front() == '/') {
        error = "path must be relative to the workspace";
        return false;
    }
    size_t begin = 0;
    while (begin <= relative.size()) {
        const size_t end = relative.find('/', begin);
        const std::string part = relative.substr(begin,
            end == std::string::npos ? std::string::npos : end - begin);
        if (part.empty() || part == "." || part == "..") {
            error = "empty, current-directory, or parent-directory component is not allowed";
            return false;
        }
        parts.push_back(part);
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return !parts.empty();
}

bool openWorkspaceParent(const std::string& relative, bool createParents,
                         PosixWorkspaceParent& result, std::string& error) {
    std::vector<std::string> parts;
    if (!splitWorkspaceComponents(relative, parts, error)) return false;
    int current = ::open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (current < 0) {
        error = "cannot open workspace directory: " + std::string(std::strerror(errno));
        return false;
    }
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        int next = ::openat(current, parts[i].c_str(),
                            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0 && errno == ENOENT && createParents) {
            if (::mkdirat(current, parts[i].c_str(), 0777) != 0 && errno != EEXIST) {
                error = "cannot create directory component '" + parts[i] + "': " + std::strerror(errno);
                ::close(current);
                return false;
            }
            next = ::openat(current, parts[i].c_str(),
                            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        }
        if (next < 0) {
            error = "unsafe or inaccessible directory component '" + parts[i] + "': " + std::strerror(errno);
            ::close(current);
            return false;
        }
        ::close(current);
        current = next;
    }
    result.fd = current;
    result.leaf = parts.back();
    return true;
}

bool createWorkspaceDirectoryPosix(const std::string& relative, std::string& error) {
    PosixWorkspaceParent parent;
    if (!openWorkspaceParent(relative, true, parent, error)) return false;
    if (::mkdirat(parent.fd, parent.leaf.c_str(), 0777) != 0 && errno != EEXIST) {
        error = "cannot create directory: " + std::string(std::strerror(errno));
        return false;
    }
    const int directory = ::openat(parent.fd, parent.leaf.c_str(),
                                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directory < 0) {
        error = "target is not a real directory or is a symbolic link: " + std::string(std::strerror(errno));
        return false;
    }
    ::close(directory);
    return true;
}

bool writeAllPosix(int fd, const std::string& content, std::string& error) {
    size_t offset = 0;
    while (offset < content.size()) {
        const ssize_t count = ::write(fd, content.data() + offset, content.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            error = "write failed: " + std::string(std::strerror(errno));
            return false;
        }
        offset += static_cast<size_t>(count);
    }
    return true;
}
#endif

// Resolves a relative workspace path through existing symlinks/junctions and
// rejects any result outside the canonical process working directory.
// On Windows, handle-based resolution is used because MinGW weakly_canonical
// may leave junction components unresolved. Missing leaf components are kept.
bool resolveWorkspacePath(const std::string& relativePath, fs::path& resolved, std::string* reason) {
    auto fail = [&](const std::string& message) {
        if (reason) *reason = message;
        return false;
    };
    if (relativePath.empty()) return fail("empty path");

    const fs::path relative = pathFromUtf8(relativePath);
    if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
        return fail("absolute paths are not allowed");

    std::error_code ec;
    const fs::path current = fs::current_path(ec);
    if (ec) return fail("cannot read workspace root: " + ec.message());
    fs::path root;
    fs::path canonicalCandidate;
#ifdef _WIN32
    std::string windowsError;
    if (!windowsResolveExistingPrefix(current, root, &windowsError))
        return fail("cannot resolve workspace root: " + windowsError);
    if (!windowsResolveExistingPrefix(root / relative, canonicalCandidate, &windowsError))
        return fail("cannot resolve target path: " + windowsError);
#else
    root = fs::canonical(current, ec);
    if (ec) return fail("cannot resolve workspace root: " + ec.message());
    canonicalCandidate = fs::weakly_canonical(root / relative, ec);
    if (ec) return fail("cannot resolve target path: " + ec.message());
#endif

    auto rootIt = root.begin();
    auto targetIt = canonicalCandidate.begin();
    for (; rootIt != root.end(); ++rootIt, ++targetIt) {
        if (targetIt == canonicalCandidate.end() || !samePathComponent(*rootIt, *targetIt))
            return fail("resolved path escapes the workspace root");
    }
    resolved = canonicalCandidate;
    return true;
}

} // namespace

// ============================================================
// НОРМАЛИЗАЦИЯ ПУТИ
// ============================================================

std::string normalizePath(const std::string& path) {
    std::string result = path;
    
    size_t start = result.find_first_not_of(" \t\r");
    if (start == std::string::npos) return "";
    result = result.substr(start);
    
    size_t end = result.find_last_not_of(" \t\r");
    if (end != std::string::npos) result = result.substr(0, end + 1);
    
    // Workspace paths are always relative. Do not silently turn an absolute
    // path (including UNC/rooted paths) into a different relative path.
    if (!result.empty() && (result.front() == '/' || result.front() == '\\')) {
        std::cerr << "  [ERROR] Absolute paths are not allowed: " << path << std::endl;
        return "";
    }

    if (hasForbiddenChars(result)) {
        std::cerr << "  [ERROR] Forbidden character in path: " << path << std::endl;
        return "";
    }
    
    std::replace(result.begin(), result.end(), '\\', '/');

    // Reject traversal components, not harmless filenames containing two dots.
    // Repeated separators and current-directory components are normalized below.
    {
        std::stringstream components(result);
        std::string component;
        while (std::getline(components, component, '/')) {
            if (component == "..") {
                std::cerr << "  [ERROR] '..' path component is not allowed: " << path << std::endl;
                return "";
            }
        }
    }

    std::string normalized;
    std::stringstream components(result);
    std::string component;
    while (std::getline(components, component, '/')) {
        if (component.empty() || component == ".") continue;
        if (!normalized.empty()) normalized.push_back('/');
        normalized += component;
    }
    result.swap(normalized);
    
    while (!result.empty() && result.back() == '/') {
        result.pop_back();
    }
    
    if (result.length() > 260) {
        std::cerr << "  [ERROR] Path too long (>260 chars): " << result << std::endl;
        return "";
    }
    
    return result;
}

std::string getCurrentDir() {
    std::error_code ec;
    const fs::path current = fs::current_path(ec);
    return ec ? std::string{} : current.u8string();
}

bool directoryExists(const std::string& path) {
    fs::path resolved;
    if (!resolveWorkspacePath(path, resolved)) return false;
    std::error_code ec;
    return fs::is_directory(resolved, ec) && !ec;
}

bool createDirectory(const std::string& path) {
    const std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;

#ifndef _WIN32
    std::string secureError;
    if (!createWorkspaceDirectoryPosix(normPath, secureError)) {
        std::cout << "  [DIR] FAILED - " << secureError << std::endl;
        return false;
    }
    std::cout << "  [DIR] OK" << std::endl;
    return true;
#else
    std::string pathError;
    WindowsWorkspaceParent parent;
    if (!openWindowsWorkspaceParent(normPath, true, parent, pathError)) {
        std::cout << "  [DIR] FAILED - " << pathError << std::endl;
        return false;
    }
    HANDLE directory = INVALID_HANDLE_VALUE;
    // Opening an existing directory must not request creation rights. Otherwise
    // read-only ACLs make FILE_OPEN fail and the subsequent FILE_CREATE reports
    // STATUS_OBJECT_NAME_COLLISION (Win32 183), hiding the original condition.
    constexpr ACCESS_MASK existingDirectoryAccess = FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES;
    if (!ntOpenRelative(parent.handle, parent.leaf, existingDirectoryAccess,
                        FILE_OPEN, FILE_DIRECTORY_FILE, directory, pathError)) {
        std::string openError = pathError;
        if (!ntOpenRelative(parent.handle, parent.leaf, existingDirectoryAccess,
                            FILE_CREATE, FILE_DIRECTORY_FILE, directory, pathError)) {
            // A concurrent creator may win between OPEN and CREATE. Reopen it
            // with read-only directory rights before reporting a failure.
            std::string createError = pathError;
            if (!ntOpenRelative(parent.handle, parent.leaf, existingDirectoryAccess,
                                FILE_OPEN, FILE_DIRECTORY_FILE, directory, pathError)) {
                std::cout << "  [DIR] FAILED - " << openError << "; create: "
                          << createError << "; reopen: " << pathError << std::endl;
                return false;
            }
        }
    }
    CloseHandle(directory);
    std::cout << "  [DIR] OK" << std::endl;
    return true;
#endif
}

// ============================================================
// ПРОТОКОЛИРОВАНИЕ (ЛОГ)
// ============================================================

bool writeToLog(const std::string& sessionTimestamp, const std::string& action, const std::string& filePath) {
    const std::string logFilePath = "backup/" + sessionTimestamp + "/deploy.log";
    const size_t pos = logFilePath.find_last_of("/\\");
    if (pos != std::string::npos && !createDirectory(logFilePath.substr(0, pos))) {
        std::cerr << "[LOG] ERROR: cannot create log directory for " << logFilePath << std::endl;
        return false;
    }

#ifndef _WIN32
    PosixWorkspaceParent parent;
    std::string pathError;
    if (!openWorkspaceParent(logFilePath, true, parent, pathError)) {
        std::cerr << "[LOG] ERROR: unsafe log path: " << pathError << std::endl;
        return false;
    }
    const int fd = ::openat(parent.fd, parent.leaf.c_str(),
                            O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0666);
    if (fd < 0) {
        std::cerr << "[LOG] ERROR: cannot open " << logFilePath << ": " << std::strerror(errno) << std::endl;
        return false;
    }
    const std::string entry = "[" + action + "] " + filePath + "\n";
    const bool written = writeAllPosix(fd, entry, pathError);
    const bool synced = written && ::fsync(fd) == 0;
    const int closeResult = ::close(fd);
    if (!written || !synced || closeResult != 0) {
        std::cerr << "[LOG] ERROR: write/flush/close failed for " << logFilePath << std::endl;
        return false;
    }
    return true;
#else
    WindowsWorkspaceParent parent;
    std::string pathError;
    if (!openWindowsWorkspaceParent(logFilePath, true, parent, pathError)) {
        std::cerr << "[LOG] ERROR: unsafe log path: " << pathError << std::endl;
        return false;
    }
    HANDLE logHandle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(parent.handle, parent.leaf, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
                        FILE_OPEN_IF, FILE_NON_DIRECTORY_FILE, logHandle, pathError)) {
        std::cerr << "[LOG] ERROR: cannot safely open log: " << pathError << std::endl;
        return false;
    }
    const std::string entry = "[" + action + "] " + filePath + "\n";
    size_t offset = 0;
    bool written = true;
    while (offset < entry.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(entry.size() - offset, 1u << 20));
        DWORD count = 0;
        if (!WriteFile(logHandle, entry.data() + offset, chunk, &count, nullptr) || count == 0) {
            written = false; break;
        }
        offset += count;
    }
    const bool flushed = written && FlushFileBuffers(logHandle) != 0;
    const bool closed = CloseHandle(logHandle) != 0;
    if (!written || !flushed || !closed) {
        std::cerr << "[LOG] ERROR: write/flush/close failed for " << logFilePath << std::endl;
        return false;
    }
    return true;
#endif
}

// ============================================================
// ЭКСКЛЮЗИВНОЕ СОЗДАНИЕ ВРЕМЕННОГО ФАЙЛА И АТОМАРНАЯ ЗАПИСЬ
// ============================================================

bool writeFileAtomically(const std::string& filePath, const std::string& content,
                         const std::string& sessionTimestamp, std::string& errorMessage) {
    fs::path target;
    if (!resolveWorkspacePath(filePath, target, &errorMessage)) return false;
#ifndef _WIN32
    PosixWorkspaceParent parent;
    if (!openWorkspaceParent(filePath, false, parent, errorMessage)) return false;
    std::string temporaryName;
    int fd = -1;
    for (unsigned int attempt = 0; attempt < 1000; ++attempt) {
        temporaryName = parent.leaf + ".deployer-tmp-" + sessionTimestamp + "-" + std::to_string(attempt);
        fd = ::openat(parent.fd, temporaryName.c_str(),
                      O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (fd >= 0) break;
        if (errno == EEXIST) continue;
        errorMessage = "cannot create temporary file exclusively: " + std::string(std::strerror(errno));
        return false;
    }
    if (fd < 0) {
        errorMessage = "cannot allocate a unique temporary file name after 1000 attempts";
        return false;
    }
    bool ok = writeAllPosix(fd, content, errorMessage);
    if (ok && ::fsync(fd) != 0) {
        errorMessage = "fsync failed: " + std::string(std::strerror(errno));
        ok = false;
    }
    if (::close(fd) != 0 && ok) {
        errorMessage = "close failed: " + std::string(std::strerror(errno));
        ok = false;
    }
    if (!ok) {
        ::unlinkat(parent.fd, temporaryName.c_str(), 0);
        return false;
    }
    if (::renameat(parent.fd, temporaryName.c_str(), parent.fd, parent.leaf.c_str()) != 0) {
        errorMessage = "atomic replacement failed: " + std::string(std::strerror(errno));
        ::unlinkat(parent.fd, temporaryName.c_str(), 0);
        return false;
    }
    if (::fsync(parent.fd) != 0) {
        errorMessage = "file was published atomically, but parent-directory fsync failed; crash durability is uncertain: " + std::string(std::strerror(errno));
        return false;
    }
    return true;
#else
    WindowsWorkspaceParent parent;
    if (!openWindowsWorkspaceParent(filePath, false, parent, errorMessage)) return false;
    std::wstring temporaryName;
    HANDLE temporaryHandle = INVALID_HANDLE_VALUE;
    for (unsigned int attempt = 0; attempt < 1000; ++attempt) {
        temporaryName = parent.leaf + L".deployer-tmp-" + pathFromUtf8(sessionTimestamp).wstring() +
                        L"-" + std::to_wstring(attempt);
        if (ntOpenRelative(parent.handle, temporaryName, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES,
                           FILE_CREATE, FILE_NON_DIRECTORY_FILE, temporaryHandle, errorMessage)) break;
        if (errorMessage.find("Win32 80") == std::string::npos &&
            errorMessage.find("Win32 183") == std::string::npos) break;
    }
    if (temporaryHandle == INVALID_HANDLE_VALUE) {
        errorMessage = "cannot create a unique temporary file relative to the verified parent: " + errorMessage;
        return false;
    }
    size_t offset = 0;
    bool ok = true;
    while (offset < content.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(content.size() - offset, 1u << 20));
        DWORD bytesWritten = 0;
        if (!WriteFile(temporaryHandle, content.data() + offset, chunk, &bytesWritten, nullptr) || bytesWritten == 0) {
            ok = false; break;
        }
        offset += bytesWritten;
    }
    if (ok && !FlushFileBuffers(temporaryHandle)) ok = false;
    if (ok) ok = renameWindowsHandle(temporaryHandle, parent.handle, parent.leaf, true, errorMessage);
    if (!ok) markWindowsHandleForDeletion(temporaryHandle);
    const bool closed = CloseHandle(temporaryHandle) != 0;
    if (!ok || !closed) {
        if (ok && !closed) errorMessage = "file was published atomically, but closing its handle failed (Win32 " + std::to_string(GetLastError()) + "); publication has already occurred";
        else if (errorMessage.empty()) errorMessage = "Windows handle-relative write/flush/close failed";
        return false;
    }
    return true;
#endif
}

// ============================================================
// РЕЗЕРВНОЕ КОПИРОВАНИЕ
// ============================================================

namespace {

#ifndef _WIN32
bool samePosixSnapshot(const struct stat& before, const struct stat& after) {
    if (before.st_dev != after.st_dev || before.st_ino != after.st_ino ||
        before.st_size != after.st_size || before.st_mtime != after.st_mtime ||
        before.st_ctime != after.st_ctime) return false;
#if defined(__APPLE__)
    return before.st_mtimespec.tv_nsec == after.st_mtimespec.tv_nsec &&
           before.st_ctimespec.tv_nsec == after.st_ctimespec.tv_nsec;
#elif defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    return before.st_mtim.tv_nsec == after.st_mtim.tv_nsec &&
           before.st_ctim.tv_nsec == after.st_ctim.tv_nsec;
#else
    return true;
#endif
}
#endif

bool readWorkspaceFile(const std::string& filePath, std::string& content, std::string& error) {
#ifndef _WIN32
    PosixWorkspaceParent parent;
    if (!openWorkspaceParent(filePath, false, parent, error)) return false;
    const int fd = ::openat(parent.fd, parent.leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { error = "cannot open source without following links: " + std::string(std::strerror(errno)); return false; }
    struct stat before {};
    if (::fstat(fd, &before) != 0 || !S_ISREG(before.st_mode)) {
        ::close(fd); error = "source is not a regular file"; return false;
    }
    std::string data;
    char buffer[64 * 1024];
    bool ok = true;
    while (ok) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) { error = "read failed: " + std::string(std::strerror(errno)); ok = false; break; }
        if (count == 0) break;
        data.append(buffer, static_cast<size_t>(count));
    }
    struct stat after {};
    if (ok && (::fstat(fd, &after) != 0 || !samePosixSnapshot(before, after))) {
        error = "source changed while it was being read"; ok = false;
    }
    if (::close(fd) != 0 && ok) { error = "close failed after reading source"; ok = false; }
    if (ok) content.swap(data);
    return ok;
#else
    WindowsWorkspaceParent parent;
    if (!openWindowsWorkspaceParent(filePath, false, parent, error)) return false;
    HANDLE handle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(parent.handle, parent.leaf, FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE, handle, error)) return false;
    FILE_BASIC_INFO basicBefore{}, basicAfter{};
    FILE_STANDARD_INFO standardBefore{}, standardAfter{};
    bool ok = GetFileInformationByHandleEx(handle, FileBasicInfo, &basicBefore, sizeof(basicBefore)) &&
              GetFileInformationByHandleEx(handle, FileStandardInfo, &standardBefore, sizeof(standardBefore)) &&
              !standardBefore.Directory;
    std::string data;
    char buffer[64 * 1024];
    while (ok) {
        DWORD count = 0;
        if (!ReadFile(handle, buffer, sizeof(buffer), &count, nullptr)) { error = "ReadFile failed (Win32 " + std::to_string(GetLastError()) + ")"; ok = false; break; }
        if (count == 0) break;
        data.append(buffer, count);
    }
    if (ok) {
        ok = GetFileInformationByHandleEx(handle, FileBasicInfo, &basicAfter, sizeof(basicAfter)) &&
             GetFileInformationByHandleEx(handle, FileStandardInfo, &standardAfter, sizeof(standardAfter));
        if (ok && (basicBefore.LastWriteTime.QuadPart != basicAfter.LastWriteTime.QuadPart ||
                   basicBefore.ChangeTime.QuadPart != basicAfter.ChangeTime.QuadPart ||
                   standardBefore.EndOfFile.QuadPart != standardAfter.EndOfFile.QuadPart)) {
            error = "source changed while it was being read"; ok = false;
        }
    }
    if (!ok && error.empty()) error = "source is not a readable regular file";
    if (!CloseHandle(handle) && ok) { error = "CloseHandle failed after reading source"; ok = false; }
    if (ok) content.swap(data);
    return ok;
#endif
}

} // namespace

bool backupFile(const std::string& filePath, const std::string& sessionTimestamp,
                std::set<std::string>& backedUpFiles, std::string* capturedContent) {
    if (backedUpFiles.find(filePath) != backedUpFiles.end()) {
        if (!capturedContent) return true;
        std::string error;
        if (!readWorkspaceFile(filePath, *capturedContent, error)) {
            std::cout << "  [BACKUP] ERROR: Cannot safely read already-backed-up source: " << error << std::endl;
            return false;
        }
        return true;
    }
    std::string sourceSnapshot;
    
    if (!fileExists(filePath)) {
        return false;
    }
    
    std::string backupDir = "backup/" + sessionTimestamp;
    std::string backupPath = backupDir + "/" + filePath;
    
    size_t pos = backupPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string backupParent = backupPath.substr(0, pos);
        if (!createDirectory(backupParent)) {
            std::cout << "  [BACKUP] ERROR: Cannot create backup directory: "
                      << backupParent << std::endl;
            return false;
        }
    }

#ifndef _WIN32
    PosixWorkspaceParent sourceParent;
    PosixWorkspaceParent backupParent;
    std::string pathError;
    if (!openWorkspaceParent(filePath, false, sourceParent, pathError) ||
        !openWorkspaceParent(backupPath, true, backupParent, pathError)) {
        std::cout << "  [BACKUP] ERROR: Unsafe path: " << pathError << std::endl;
        return false;
    }
    const int sourceFd = ::openat(sourceParent.fd, sourceParent.leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (sourceFd < 0) {
        std::cout << "  [BACKUP] ERROR: Cannot open source without following links: "
                  << std::strerror(errno) << std::endl;
        return false;
    }
    struct stat sourceInfo {};
    if (::fstat(sourceFd, &sourceInfo) != 0 || !S_ISREG(sourceInfo.st_mode)) {
        ::close(sourceFd);
        std::cout << "  [BACKUP] ERROR: Source is not a regular file" << std::endl;
        return false;
    }

    std::string temporaryName;
    int destinationFd = -1;
    for (unsigned int attempt = 0; attempt < 1000; ++attempt) {
        temporaryName = backupParent.leaf + ".deployer-backup-tmp-" + std::to_string(attempt);
        destinationFd = ::openat(backupParent.fd, temporaryName.c_str(),
                                 O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (destinationFd >= 0) break;
        if (errno == EEXIST) continue;
        const std::string reason = std::strerror(errno);
        ::close(sourceFd);
        std::cout << "  [BACKUP] ERROR: Cannot create temporary backup: " << reason << std::endl;
        return false;
    }
    if (destinationFd < 0) {
        ::close(sourceFd);
        std::cout << "  [BACKUP] ERROR: Cannot allocate a unique temporary backup" << std::endl;
        return false;
    }

    bool copyOk = true;
    char buffer[64 * 1024];
    while (copyOk) {
        const ssize_t count = ::read(sourceFd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) { copyOk = false; break; }
        if (count == 0) break;
        if (capturedContent) sourceSnapshot.append(buffer, static_cast<size_t>(count));
        size_t offset = 0;
        while (offset < static_cast<size_t>(count)) {
            const ssize_t written = ::write(destinationFd, buffer + offset,
                                            static_cast<size_t>(count) - offset);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { copyOk = false; break; }
            offset += static_cast<size_t>(written);
        }
    }
    struct stat sourceInfoAfter {};
    if (copyOk && (::fstat(sourceFd, &sourceInfoAfter) != 0 ||
                   !samePosixSnapshot(sourceInfo, sourceInfoAfter))) {
        copyOk = false;
        std::cout << "  [BACKUP] ERROR: Source changed while backup was being read" << std::endl;
    }
    if (copyOk && ::fsync(destinationFd) != 0) copyOk = false;
    const int sourceClose = ::close(sourceFd);
    const int destinationClose = ::close(destinationFd);
    if (sourceClose != 0 || destinationClose != 0) copyOk = false;
    if (!copyOk) {
        ::unlinkat(backupParent.fd, temporaryName.c_str(), 0);
        std::cout << "  [BACKUP] ERROR: Failed while copying source file" << std::endl;
        return false;
    }

    // linkat publishes atomically and never replaces an existing backup.
    if (::linkat(backupParent.fd, temporaryName.c_str(), backupParent.fd,
                 backupParent.leaf.c_str(), 0) != 0) {
        const std::string reason = std::strerror(errno);
        ::unlinkat(backupParent.fd, temporaryName.c_str(), 0);
        std::cout << "  [BACKUP] ERROR: Cannot publish backup for " << filePath
                  << " (" << reason << ")" << std::endl;
        return false;
    }
    if (::unlinkat(backupParent.fd, temporaryName.c_str(), 0) != 0 || ::fsync(backupParent.fd) != 0) {
        std::cout << "  [BACKUP] WARNING: Backup published, but cleanup or directory sync failed" << std::endl;
    }
#else
    WindowsWorkspaceParent sourceParent;
    WindowsWorkspaceParent backupParent;
    std::string pathError;
    if (!openWindowsWorkspaceParent(filePath, false, sourceParent, pathError) ||
        !openWindowsWorkspaceParent(backupPath, true, backupParent, pathError)) {
        std::cout << "  [BACKUP] ERROR: Unsafe path: " << pathError << std::endl;
        return false;
    }
    HANDLE sourceHandle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(sourceParent.handle, sourceParent.leaf,
                        FILE_READ_DATA | FILE_READ_ATTRIBUTES, FILE_OPEN,
                        FILE_NON_DIRECTORY_FILE, sourceHandle, pathError)) {
        std::cout << "  [BACKUP] ERROR: Cannot safely open source: " << pathError << std::endl;
        return false;
    }
    FILE_STANDARD_INFO sourceInfo{}, sourceInfoAfter{};
    FILE_BASIC_INFO sourceBasic{}, sourceBasicAfter{};
    if (!GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &sourceInfo, sizeof(sourceInfo)) ||
        !GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &sourceBasic, sizeof(sourceBasic)) ||
        sourceInfo.Directory) {
        CloseHandle(sourceHandle);
        std::cout << "  [BACKUP] ERROR: Source is not a regular file" << std::endl;
        return false;
    }

    std::wstring temporaryName;
    HANDLE destinationHandle = INVALID_HANDLE_VALUE;
    for (unsigned int attempt = 0; attempt < 1000; ++attempt) {
        temporaryName = backupParent.leaf + L".deployer-backup-tmp-" + std::to_wstring(attempt);
        if (ntOpenRelative(backupParent.handle, temporaryName,
                           GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES, FILE_CREATE,
                           FILE_NON_DIRECTORY_FILE, destinationHandle, pathError)) break;
        if (pathError.find("Win32 80") == std::string::npos &&
            pathError.find("Win32 183") == std::string::npos) break;
    }
    if (destinationHandle == INVALID_HANDLE_VALUE) {
        CloseHandle(sourceHandle);
        std::cout << "  [BACKUP] ERROR: Cannot create temporary backup: " << pathError << std::endl;
        return false;
    }
    bool copyOk = true;
    char buffer[64 * 1024];
    while (copyOk) {
        DWORD bytesRead = 0;
        if (!ReadFile(sourceHandle, buffer, sizeof(buffer), &bytesRead, nullptr)) { copyOk = false; break; }
        if (bytesRead == 0) break;
        if (capturedContent) sourceSnapshot.append(buffer, bytesRead);
        DWORD offset = 0;
        while (offset < bytesRead) {
            DWORD bytesWritten = 0;
            if (!WriteFile(destinationHandle, buffer + offset, bytesRead - offset, &bytesWritten, nullptr) ||
                bytesWritten == 0) { copyOk = false; break; }
            offset += bytesWritten;
        }
    }
    if (copyOk) {
        copyOk = GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &sourceInfoAfter, sizeof(sourceInfoAfter)) &&
                 GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &sourceBasicAfter, sizeof(sourceBasicAfter));
        if (copyOk && (sourceInfo.EndOfFile.QuadPart != sourceInfoAfter.EndOfFile.QuadPart ||
                       sourceBasic.LastWriteTime.QuadPart != sourceBasicAfter.LastWriteTime.QuadPart ||
                       sourceBasic.ChangeTime.QuadPart != sourceBasicAfter.ChangeTime.QuadPart)) {
            copyOk = false;
            std::cout << "  [BACKUP] ERROR: Source changed while backup was being read" << std::endl;
        }
    }
    if (copyOk && !FlushFileBuffers(destinationHandle)) copyOk = false;
    CloseHandle(sourceHandle);
    if (copyOk) copyOk = renameWindowsHandle(destinationHandle, backupParent.handle,
                                               backupParent.leaf, false, pathError);
    if (!copyOk) markWindowsHandleForDeletion(destinationHandle);
    const bool destinationClosed = CloseHandle(destinationHandle) != 0;
    if (!copyOk || !destinationClosed) {
        std::cout << "  [BACKUP] ERROR: Failed to publish backup for " << filePath
                  << " (" << pathError << ")" << std::endl;
        return false;
    }

#endif
    if (!writeToLog(sessionTimestamp, "BACKUP", filePath)) {
        std::cout << "  [BACKUP] ERROR: Backup exists but its log entry could not be written; deployment stopped." << std::endl;
        return false;
    }
    backedUpFiles.insert(filePath);
    if (capturedContent) capturedContent->swap(sourceSnapshot);
    std::cout << "  [BACKUP] Saved: " << backupPath << std::endl;
    return true;
}

// ============================================================
// ПОИСК С ИГНОРИРОВАНИЕМ ПРОБЕЛОВ
// ============================================================

// Ищет последовательность слов непосредственно в исходной строке.
// Сравнение выполняется по диапазонам, без substr() и копирования слов.
std::vector<FuzzyMatchResult> findAllIgnoreWhitespace(const std::string& text,
                                                       const std::string& pattern) {
    std::vector<FuzzyMatchResult> matches;
    std::vector<std::string> patternWords;
    std::istringstream input(pattern);
    std::string word;
    while (input >> word) patternWords.push_back(word);
    if (patternWords.empty()) return matches;

    size_t cursor = 0;
    while (cursor < text.size()) {
        while (cursor < text.size() && std::isspace(static_cast<unsigned char>(text[cursor]))) ++cursor;
        if (cursor >= text.size()) break;

        const size_t matchStart = cursor;
        size_t wordIndex = 0;
        size_t scan = cursor;
        while (wordIndex < patternWords.size()) {
            while (scan < text.size() && std::isspace(static_cast<unsigned char>(text[scan]))) ++scan;
            if (scan >= text.size()) break;
            const size_t wordStart = scan;
            while (scan < text.size() && !std::isspace(static_cast<unsigned char>(text[scan]))) ++scan;
            const size_t wordLength = scan - wordStart;
            if (text.compare(wordStart, wordLength, patternWords[wordIndex]) != 0) break;
            ++wordIndex;
        }

        if (wordIndex == patternWords.size()) {
            matches.push_back({matchStart, scan, true});
            cursor = scan;
        } else {
            cursor = matchStart + 1;
        }
    }
    return matches;
}

// ============================================================
// ДЕТЕРМИНИРОВАННЫЙ РАЗБОР КОМАНДНЫХ МАРКЕРОВ
// ============================================================

ParsedCommand parseCommandLine(const std::string& line, bool debugMode) {
    ParsedCommand result{};
    result.valid = false;
    result.isClosing = false;

    std::string_view input(line);
    if (input.size() >= 3 &&
        static_cast<unsigned char>(input[0]) == 0xEF &&
        static_cast<unsigned char>(input[1]) == 0xBB &&
        static_cast<unsigned char>(input[2]) == 0xBF) {
        input.remove_prefix(3);
    }
    auto isSpace = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!input.empty() && isSpace(input.front())) input.remove_prefix(1);
    while (!input.empty() && isSpace(input.back())) input.remove_suffix(1);

    if (debugMode) std::cout << "  [DEBUG] parseCommandLine line: '" << input << "'" << std::endl;
    if (input.size() < 5 || input[0] != '<' || input[1] != '@') return result;

    const size_t markerEnd = input.find('@', 2);
    if (markerEnd == std::string_view::npos) return result;
    const std::string type(input.substr(2, markerEnd - 2));
    if (type != "DIR" && type != "FILE" && type != "PATCH" && type != "ENDFILE" && type != "ENDPATCH") return result;

    size_t pos = markerEnd + 1;
    if (pos >= input.size() || !isSpace(input[pos])) return result;
    while (pos < input.size() && isSpace(input[pos])) ++pos;
    const size_t timestampStart = pos;
    while (pos < input.size() && input[pos] >= '0' && input[pos] <= '9') ++pos;
    if (pos - timestampStart != 14) return result;
    result.timestamp.assign(input.substr(timestampStart, 14));

    const bool closing = (type == "ENDFILE" || type == "ENDPATCH");
    if (closing) {
        while (pos < input.size() && isSpace(input[pos])) ++pos;
        if (pos + 1 != input.size() || input[pos] != '>') return ParsedCommand{};
        result.type = type;
        result.isClosing = true;
        result.valid = true;
    } else {
        if (pos >= input.size() || !isSpace(input[pos])) return ParsedCommand{};
        while (pos < input.size() && isSpace(input[pos])) ++pos;
        if (pos >= input.size() || input.back() != '>') return ParsedCommand{};
        std::string rawPath(input.substr(pos, input.size() - pos - 1));
        result.type = type;
        result.path = normalizePath(rawPath);
        result.valid = !result.path.empty();
    }
    if (debugMode && result.valid) std::cout << "  [DEBUG] Matched " << result.type << std::endl;
    return result;
}

bool startsWith(const std::string& str, const std::string& prefix) {
    if (str.length() < prefix.length()) return false;
    return str.substr(0, prefix.length()) == prefix;
}

// ============================================================
// ВАЛИДАЦИЯ СИНТАКСИСА
// ============================================================

bool validateScriptSyntax(const std::vector<std::string>& lines, const std::string& sessionTimestamp, 
                          bool debugMode, std::vector<ScriptError>& errors) {
    ParserState state = ParserState::IDLE;
    int expectedClosingLine = 0;
    
    for (size_t i = 0; i < lines.size(); i++) {
        const std::string& line = lines[i];
        int lineNum = static_cast<int>(i + 1);
        
        ParsedCommand cmd = parseCommandLine(line, debugMode);

        if (!cmd.valid) continue;
        // Outside a block, process only this deployment session. Inside a block,
        // a closing marker with another timestamp is a syntax error, not content.
        if (state == ParserState::IDLE && cmd.timestamp != sessionTimestamp) continue;

        switch (state) {
            case ParserState::IDLE:
                if (cmd.type == "FILE") {
                    state = ParserState::IN_FILE;
                    expectedClosingLine = lineNum;
                } else if (cmd.type == "PATCH") {
                    state = ParserState::IN_PATCH;
                    expectedClosingLine = lineNum;
                } else if (cmd.type == "DIR") {
                    // DIR не требует закрытия
                } else if (cmd.isClosing) {
                    errors.push_back({lineNum, "Unexpected closing tag " + cmd.type + " without opening tag", line});
                }
                break;
                
            case ParserState::IN_FILE:
                if (cmd.valid && cmd.isClosing) {
                    if (cmd.timestamp != sessionTimestamp) {
                        errors.push_back({lineNum, "Closing tag timestamp does not match deployment session", line});
                    } else if (cmd.type == "ENDFILE") {
                        state = ParserState::IDLE;
                    } else {
                        errors.push_back({lineNum, "Expected ENDFILE but got " + cmd.type + " while in FILE block", line});
                    }
                }
                break;
                
            case ParserState::IN_PATCH:
                if (cmd.valid && cmd.isClosing) {
                    if (cmd.timestamp != sessionTimestamp) {
                        errors.push_back({lineNum, "Closing tag timestamp does not match deployment session", line});
                    } else if (cmd.type == "ENDPATCH") {
                        state = ParserState::IDLE;
                    } else {
                        errors.push_back({lineNum, "Expected ENDPATCH but got " + cmd.type + " while in PATCH block", line});
                    }
                }
                break;
        }
    }
    
    if (state == ParserState::IN_FILE) {
        errors.push_back({expectedClosingLine, "Unclosed FILE block, expected ENDFILE at end of file", ""});
    } else if (state == ParserState::IN_PATCH) {
        errors.push_back({expectedClosingLine, "Unclosed PATCH block, expected ENDPATCH at end of file", ""});
    }
    
    return errors.empty();
}

bool validateTagPairing(const std::vector<std::string>& lines, const std::string& sessionTimestamp, bool debugMode) {
    std::vector<ScriptError> errors;
    
    std::cout << "\n============================================================\n";
    std::cout << "                 VALIDATING SCRIPT SYNTAX                    \n";
    std::cout << "============================================================\n\n";
    
    validateScriptSyntax(lines, sessionTimestamp, debugMode, errors);
    
    if (errors.empty()) {
        std::cout << "  ✓ Script syntax is VALID\n";
        std::cout << "  ✓ All tags are properly paired\n";
        std::cout << "  ✓ All timestamps match session\n\n";
        return true;
    }
    
    std::cout << "  ✗ Found " << errors.size() << " error(s):\n\n";
    for (const auto& err : errors) {
        std::cout << "    Line " << err.lineNumber << ": " << err.message << "\n";
        if (!err.line.empty()) {
            std::cout << "      >> " << err.line << "\n";
        }
    }
    std::cout << "\n";
    
    return false;
}

// ============================================================
// ПАРСИНГ OCCURRENCE
// ============================================================

std::vector<int> parseOccurrence(const std::string& spec, int maxOccurrence, bool debug) {
    std::vector<int> result;
    
    if (!isValidOccurrence(spec)) {
        if (debug) std::cout << "  [PATCH] Invalid OCCURRENCE spec: " << spec << std::endl;
        return result;
    }
    
    if (spec == "ALL") {
        for (int64_t i = 1; i <= maxOccurrence; ++i) result.push_back(static_cast<int>(i));
        return result;
    }
    
    if (spec == "LAST") {
        if (maxOccurrence > 0) result.push_back(maxOccurrence);
        return result;
    }
    
    std::string s = spec;
    if (s.front() == '[' && s.back() == ']') s = s.substr(1, s.length() - 2);
    std::stringstream ss(s);
    std::string token;
    
    while (std::getline(ss, token, ',')) {
        token.erase(0, token.find_first_not_of(" \t"));
        token.erase(token.find_last_not_of(" \t") + 1);
        if (token.empty()) continue;
        
        size_t dash = token.find('-');
        if (dash != std::string::npos) {
            {
                std::string startStr = token.substr(0, dash);
                std::string endStr = token.substr(dash + 1);
                
                if (startStr.empty() || endStr.empty()) {
                    if (debug) std::cout << "  [PATCH] Invalid range format: " << token << std::endl;
                    continue;
                }
                
                int start = 0, end = 0;
                const auto a = std::from_chars(startStr.data(), startStr.data() + startStr.size(), start);
                const auto b = std::from_chars(endStr.data(), endStr.data() + endStr.size(), end);
                if (a.ec != std::errc{} || a.ptr != startStr.data() + startStr.size() ||
                    b.ec != std::errc{} || b.ptr != endStr.data() + endStr.size()) return {};
                
                if (start <= 0 || end <= 0) {
                    if (debug) std::cout << "  [PATCH] Range values must be positive: " << token << std::endl;
                    return {};
                }

                if (start > end) {
                    if (debug) std::cout << "  [PATCH] Invalid range (start > end): " << token << std::endl;
                    return {};
                }
                
                const int cappedEnd = std::min(end, maxOccurrence);
                for (int64_t i = start; i <= cappedEnd; ++i) result.push_back(static_cast<int>(i));
            }
        } else if (token == "LAST") {
            if (maxOccurrence > 0) result.push_back(maxOccurrence);
        } else {
            {
                int num = 0;
                const auto parsed = std::from_chars(token.data(), token.data() + token.size(), num);
                if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size()) return {};
                if (num <= 0) {
                    if (debug) std::cout << "  [PATCH] Occurrence number must be positive: " << num << std::endl;
                    return {};
                }
                if (num <= maxOccurrence) result.push_back(num);
            }
        }
    }
    
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

// Stage 26: bounded-memory EXACT patching. The source is opened once through
// the verified workspace parent handle. Three sequential passes count matches,
// collect only selected offsets, and stream the transformed bytes to a sibling
// temporary file. No whole-file buffer or all-occurrences vector is created.
bool streamPatchExact(const std::string& inputPath, const std::string& targetPath,
                      const std::string& searchText, const std::string& replaceText,
                      const std::string& occurrenceSpec, const std::string& sessionTimestamp,
                      bool debug, std::string& error) {
    if (searchText.empty()) { error = "SEARCH text is empty"; return false; }
    fs::path resolved;
    if (!resolveWorkspacePath(targetPath, resolved, &error)) return false;

    constexpr size_t kChunkSize = 64 * 1024;
    char buffer[kChunkSize];
    std::function<bool()> resetInput;
    std::function<bool(size_t&)> readInput;
    std::function<bool(const char*, size_t)> writeOutput;
    std::function<bool()> verifySnapshot;
    std::function<bool()> releaseInput;
    std::function<bool()> publishOutput;
    std::function<void()> discardOutput;

#ifndef _WIN32
    PosixWorkspaceParent sourceParent, targetParent;
    if (!openWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWorkspaceParent(targetPath, false, targetParent, error)) return false;
    const int sourceFd = ::openat(sourceParent.fd, sourceParent.leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (sourceFd < 0) { error = "cannot securely open EXACT input: " + std::string(std::strerror(errno)); return false; }
    struct stat before{};
    if (::fstat(sourceFd, &before) != 0 || !S_ISREG(before.st_mode)) {
        error = "EXACT input is not a regular file"; ::close(sourceFd); return false;
    }
    std::string tempName;
    int outputFd = -1;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + ".deployer-tmp-" + sessionTimestamp + "-stream-" + std::to_string(i);
        outputFd = ::openat(targetParent.fd, tempName.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (outputFd >= 0) break;
        if (errno != EEXIST) { error = "cannot create streaming temporary file: " + std::string(std::strerror(errno)); ::close(sourceFd); return false; }
    }
    if (outputFd < 0) { error = "cannot allocate streaming temporary filename"; ::close(sourceFd); return false; }
    bool outputFdOpen = true;
    bool outputPublished = false;
    resetInput = [sourceFd, &error]() { if (::lseek(sourceFd, 0, SEEK_SET) < 0) { error = "cannot rewind EXACT input: " + std::string(std::strerror(errno)); return false; } return true; };
    readInput = [sourceFd, &buffer, &error](size_t& count) { for (;;) { const ssize_t n = ::read(sourceFd, buffer, sizeof(buffer)); if (n < 0 && errno == EINTR) continue; if (n < 0) { error = "EXACT input read failed: " + std::string(std::strerror(errno)); return false; } count = static_cast<size_t>(n); return true; } };
    writeOutput = [outputFd, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { const size_t request = std::min<size_t>(size - done, 1u << 20); const ssize_t n = ::write(outputFd, data + done, request); if (n < 0 && errno == EINTR) continue; if (n <= 0) { error = "streaming output write failed: " + std::string(std::strerror(errno)); return false; } done += static_cast<size_t>(n); } return true; };
    verifySnapshot = [sourceFd, &before, &error]() { struct stat after{}; if (::fstat(sourceFd, &after) != 0 || !samePosixSnapshot(before, after)) { error = "EXACT input changed during streaming patch"; return false; } return true; };
    publishOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName, &error]() { if (::fsync(outputFd) != 0) { error = "streaming output fsync failed before publication: " + std::string(std::strerror(errno)); return false; } const int closeResult = ::close(outputFd); outputFdOpen = false; if (closeResult != 0) { error = "streaming output close failed before publication: " + std::string(std::strerror(errno)); return false; } if (::renameat(targetParent.fd, tempName.c_str(), targetParent.fd, targetParent.leaf.c_str()) != 0) { error = "atomic streaming replacement failed before publication: " + std::string(std::strerror(errno)); return false; } outputPublished = true; if (::fsync(targetParent.fd) != 0) { error = "output was published atomically, but parent-directory fsync failed; crash durability is uncertain: " + std::string(std::strerror(errno)); return false; } return true; };
    discardOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName]() { if (outputFdOpen) { ::close(outputFd); outputFdOpen = false; } if (!outputPublished) ::unlinkat(targetParent.fd, tempName.c_str(), 0); };
    // Keep the source descriptor alive through every pass and snapshot check.
    // Release it explicitly before publication so the destination can be atomically
    // replaced on platforms/filesystems that reject replacement while the source
    // file is still open (notably Windows when inputPath == targetPath).
    int sourceFdToClose = sourceFd;
    releaseInput = [&sourceFdToClose, &error]() {
        if (sourceFdToClose < 0) return true;
        if (::close(sourceFdToClose) != 0) {
            error = "cannot close EXACT input before publication: " + std::string(std::strerror(errno));
            return false;
        }
        sourceFdToClose = -1;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceFdToClose](void*) {
        if (sourceFdToClose >= 0) ::close(sourceFdToClose);
    });
#else
    WindowsWorkspaceParent sourceParent, targetParent;
    if (!openWindowsWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWindowsWorkspaceParent(targetPath, false, targetParent, error)) return false;
    HANDLE sourceHandle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(sourceParent.handle, sourceParent.leaf, FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE, sourceHandle, error)) return false;
    FILE_BASIC_INFO basicBefore{}; FILE_STANDARD_INFO standardBefore{};
    if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &basicBefore, sizeof(basicBefore)) ||
        !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &standardBefore, sizeof(standardBefore)) ||
        standardBefore.Directory) { error = "EXACT input is not a readable regular file"; CloseHandle(sourceHandle); return false; }
    std::wstring tempName; HANDLE outputHandle = INVALID_HANDLE_VALUE;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + L".deployer-tmp-" + pathFromUtf8(sessionTimestamp).wstring() + L"-stream-" + std::to_wstring(i);
        if (ntOpenRelative(targetParent.handle, tempName, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES,
                           FILE_CREATE, FILE_NON_DIRECTORY_FILE, outputHandle, error)) break;
        if (error.find("Win32 80") == std::string::npos && error.find("Win32 183") == std::string::npos) break;
    }
    if (outputHandle == INVALID_HANDLE_VALUE) { error = "cannot create streaming temporary file: " + error; CloseHandle(sourceHandle); return false; }
    bool outputHandleOpen = true;
    bool outputPublished = false;
    resetInput = [sourceHandle, &error]() { LARGE_INTEGER zero{}; if (!SetFilePointerEx(sourceHandle, zero, nullptr, FILE_BEGIN)) { error = "cannot rewind EXACT input (Win32 " + std::to_string(GetLastError()) + ")"; return false; } return true; };
    readInput = [sourceHandle, &buffer, &error](size_t& count) { DWORD n = 0; if (!ReadFile(sourceHandle, buffer, static_cast<DWORD>(sizeof(buffer)), &n, nullptr)) { error = "EXACT input read failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } count = n; return true; };
    writeOutput = [outputHandle, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { DWORD n = 0; const DWORD request = static_cast<DWORD>(std::min<size_t>(size - done, 1u << 20)); if (!WriteFile(outputHandle, data + done, request, &n, nullptr) || n == 0) { error = "streaming output write failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } done += n; } return true; };
    verifySnapshot = [sourceHandle, &basicBefore, &standardBefore, &error]() { FILE_BASIC_INFO b{}; FILE_STANDARD_INFO st{}; if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &b, sizeof(b)) || !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &st, sizeof(st)) || b.LastWriteTime.QuadPart != basicBefore.LastWriteTime.QuadPart || b.ChangeTime.QuadPart != basicBefore.ChangeTime.QuadPart || st.EndOfFile.QuadPart != standardBefore.EndOfFile.QuadPart) { error = "EXACT input changed during streaming patch"; return false; } return true; };
    // Rename the temporary handle itself to the target leaf (handle-relative).
    publishOutput = [outputHandle, &outputHandleOpen, &outputPublished, &targetParent, &error]() { if (!FlushFileBuffers(outputHandle)) { error = "streaming output flush failed before publication (Win32 " + std::to_string(GetLastError()) + ")"; return false; } if (!renameWindowsHandle(outputHandle, targetParent.handle, targetParent.leaf, true, error)) return false; outputPublished = true; const BOOL closed = CloseHandle(outputHandle); outputHandleOpen = false; if (!closed) { error = "output was published atomically, but closing its handle failed (Win32 " + std::to_string(GetLastError()) + "); publication has already occurred"; return false; } return true; };
    discardOutput = [outputHandle, &outputHandleOpen, &outputPublished]() { if (outputHandleOpen) { if (!outputPublished) markWindowsHandleForDeletion(outputHandle); CloseHandle(outputHandle); outputHandleOpen = false; } };
    // Windows cannot reliably replace a destination while this function still
    // holds a read handle to that same file. Keep it open for both passes and
    // snapshot validation, then close it immediately before the atomic rename.
    HANDLE sourceHandleToClose = sourceHandle;
    releaseInput = [&sourceHandleToClose, &error]() {
        if (sourceHandleToClose == INVALID_HANDLE_VALUE) return true;
        if (!CloseHandle(sourceHandleToClose)) {
            error = "cannot close EXACT input before publication (Win32 " + std::to_string(GetLastError()) + ")";
            return false;
        }
        sourceHandleToClose = INVALID_HANDLE_VALUE;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceHandleToClose](void*) {
        if (sourceHandleToClose != INVALID_HANDLE_VALUE) CloseHandle(sourceHandleToClose);
    });
#endif

    auto scanMatches = [&](const std::function<void(size_t)>& onMatch) -> bool {
        if (!resetInput()) return false;
        ExactStreamMatcher matcher(searchText);
        for (;;) {
            size_t count = 0;
            if (!readInput(count)) return false;
            if (count == 0) break;
            matcher.feed(buffer, count, onMatch);
        }
        return true;
    };

    const bool replaceAll = occurrenceSpec == "ALL";
    size_t occurrenceCount = 0;
    std::vector<int> selectedIndices;

    // OCCURRENCE=ALL does not need a preliminary counting pass: every match
    // is selected as it arrives. Numbered/ranged selections still require a
    // first pass so LAST and bounds can be resolved before output is built.
    if (!replaceAll) {
        if (!scanMatches([&](size_t) {
                if (occurrenceCount < static_cast<size_t>(INT_MAX) + 1)
                    ++occurrenceCount;
            })) {
            discardOutput();
            return false;
        }
        if (occurrenceCount == 0) {
            error = "SEARCH text not found";
            discardOutput();
            return false;
        }
        if (occurrenceCount > static_cast<size_t>(INT_MAX)) {
            error = "too many EXACT occurrences for OCCURRENCE index range";
            discardOutput();
            return false;
        }
        selectedIndices = parseOccurrence(occurrenceSpec,
                                          static_cast<int>(occurrenceCount), debug);
        if (selectedIndices.empty()) {
            error = "no valid OCCURRENCE values";
            discardOutput();
            return false;
        }
        std::sort(selectedIndices.begin(), selectedIndices.end());
    }

    if (!verifySnapshot() || !resetInput()) {
        discardOutput();
        return false;
    }

    // The transform pass is also the only pass for OCCURRENCE=ALL. The pending
    // window retains at most one input chunk plus SEARCH length; bytes are
    // emitted once no future match can begin before them.
    ExactStreamMatcher transformMatcher(searchText);
    std::string pending;
    if (searchText.size() <= pending.max_size() - kChunkSize)
        pending.reserve(kChunkSize + searchText.size());
    size_t pendingStart = 0, ordinal = 0, selectedCursor = 0, replacementsDone = 0;
    bool transformOk = true;
    for (;;) {
        size_t count = 0;
        if (!readInput(count)) { discardOutput(); return false; }
        if (count == 0) break;
        pending.append(buffer, count);
        transformMatcher.feed(buffer, count, [&](size_t matchPosition) {
            if (ordinal >= static_cast<size_t>(INT_MAX)) {
                error = "too many EXACT occurrences for OCCURRENCE index range";
                transformOk = false;
                return;
            }
            ++ordinal;
            const bool selected = replaceAll ||
                (selectedCursor < selectedIndices.size() &&
                 ordinal == static_cast<size_t>(selectedIndices[selectedCursor]));
            if (!selected || !transformOk) return;
            if (matchPosition < pendingStart) {
                error = "streaming matcher produced an already-emitted offset";
                transformOk = false; return;
            }
            const size_t prefixLength = matchPosition - pendingStart;
            const size_t consumeLength = prefixLength + searchText.size();
            if (consumeLength > pending.size()) {
                error = "streaming match exceeds pending input window";
                transformOk = false; return;
            }
            if (prefixLength && !writeOutput(pending.data(), prefixLength)) { transformOk = false; return; }
            if (!replaceText.empty() && !writeOutput(replaceText.data(), replaceText.size())) { transformOk = false; return; }
            pending.erase(0, consumeLength);
            pendingStart = matchPosition + searchText.size();
            ++replacementsDone;
            if (!replaceAll) ++selectedCursor;
        });
        if (!transformOk) { discardOutput(); return false; }
        const size_t safeEnd = transformMatcher.bytesProcessed() >= searchText.size()
            ? transformMatcher.bytesProcessed() - searchText.size() + 1 : 0;
        if (safeEnd > pendingStart) {
            const size_t flushLength = std::min(safeEnd - pendingStart, pending.size());
            if (flushLength && !writeOutput(pending.data(), flushLength)) { discardOutput(); return false; }
            pending.erase(0, flushLength);
            pendingStart += flushLength;
        }
    }
    if (ordinal == 0) {
        error = "SEARCH text not found";
        discardOutput();
        return false;
    }
    if (!replaceAll && (ordinal != occurrenceCount || selectedCursor != selectedIndices.size())) {
        error = "EXACT occurrence set changed between streaming passes";
        discardOutput(); return false;
    }
    occurrenceCount = ordinal;
    if (!pending.empty() && !writeOutput(pending.data(), pending.size())) { discardOutput(); return false; }
    if (!verifySnapshot()) { discardOutput(); return false; }
    if (!releaseInput()) { discardOutput(); return false; }
    if (!publishOutput()) { discardOutput(); return false; }
    if (debug) std::cout << "  [PATCH] EXACT streamed " << occurrenceCount
                         << " matches; replaced " << replacementsDone << std::endl;
    return true;
}


bool streamPatchFuzzy(const std::string& inputPath, const std::string& targetPath,
                      const std::string& replaceText, const std::string& occurrenceSpec,
                      const std::string& sessionTimestamp, bool debug,
                      FuzzySelectedMatchStore& selectedMatches, std::string& error) {
    fs::path resolved;
    if (!resolveWorkspacePath(targetPath, resolved, &error)) return false;

    constexpr size_t kChunkSize = 64 * 1024;
    char buffer[kChunkSize];
    std::function<bool()> resetInput;
    std::function<bool(size_t&)> readInput;
    std::function<bool(const char*, size_t)> writeOutput;
    std::function<bool()> verifySnapshot;
    std::function<bool()> releaseInput;
    std::function<bool()> publishOutput;
    std::function<void()> discardOutput;

#ifndef _WIN32
    PosixWorkspaceParent sourceParent, targetParent;
    if (!openWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWorkspaceParent(targetPath, false, targetParent, error)) return false;
    const int sourceFd = ::openat(sourceParent.fd, sourceParent.leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (sourceFd < 0) { error = "cannot securely open FUZZY input: " + std::string(std::strerror(errno)); return false; }
    struct stat before{};
    if (::fstat(sourceFd, &before) != 0 || !S_ISREG(before.st_mode)) {
        error = "FUZZY input is not a regular file"; ::close(sourceFd); return false;
    }
    std::string tempName;
    int outputFd = -1;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + ".deployer-tmp-" + sessionTimestamp + "-stream-" + std::to_string(i);
        outputFd = ::openat(targetParent.fd, tempName.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (outputFd >= 0) break;
        if (errno != EEXIST) { error = "cannot create streaming temporary file: " + std::string(std::strerror(errno)); ::close(sourceFd); return false; }
    }
    if (outputFd < 0) { error = "cannot allocate streaming temporary filename"; ::close(sourceFd); return false; }
    bool outputFdOpen = true;
    bool outputPublished = false;
    resetInput = [sourceFd, &error]() { if (::lseek(sourceFd, 0, SEEK_SET) < 0) { error = "cannot rewind FUZZY input: " + std::string(std::strerror(errno)); return false; } return true; };
    readInput = [sourceFd, &buffer, &error](size_t& count) { for (;;) { const ssize_t n = ::read(sourceFd, buffer, sizeof(buffer)); if (n < 0 && errno == EINTR) continue; if (n < 0) { error = "FUZZY input read failed: " + std::string(std::strerror(errno)); return false; } count = static_cast<size_t>(n); return true; } };
    writeOutput = [outputFd, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { const size_t request = std::min<size_t>(size - done, 1u << 20); const ssize_t n = ::write(outputFd, data + done, request); if (n < 0 && errno == EINTR) continue; if (n <= 0) { error = "streaming output write failed: " + std::string(std::strerror(errno)); return false; } done += static_cast<size_t>(n); } return true; };
    verifySnapshot = [sourceFd, &before, &error]() { struct stat after{}; if (::fstat(sourceFd, &after) != 0 || !samePosixSnapshot(before, after)) { error = "FUZZY input changed during streaming patch"; return false; } return true; };
    publishOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName, &error]() { if (::fsync(outputFd) != 0) { error = "streaming output fsync failed before publication: " + std::string(std::strerror(errno)); return false; } const int closeResult = ::close(outputFd); outputFdOpen = false; if (closeResult != 0) { error = "streaming output close failed before publication: " + std::string(std::strerror(errno)); return false; } if (::renameat(targetParent.fd, tempName.c_str(), targetParent.fd, targetParent.leaf.c_str()) != 0) { error = "atomic streaming replacement failed before publication: " + std::string(std::strerror(errno)); return false; } outputPublished = true; if (::fsync(targetParent.fd) != 0) { error = "output was published atomically, but parent-directory fsync failed; crash durability is uncertain: " + std::string(std::strerror(errno)); return false; } return true; };
    discardOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName]() { if (outputFdOpen) { ::close(outputFd); outputFdOpen = false; } if (!outputPublished) ::unlinkat(targetParent.fd, tempName.c_str(), 0); };
    // Keep the source descriptor alive through every pass and snapshot check.
    // Release it explicitly before publication so the destination can be atomically
    // replaced on platforms/filesystems that reject replacement while the source
    // file is still open (notably Windows when inputPath == targetPath).
    int sourceFdToClose = sourceFd;
    releaseInput = [&sourceFdToClose, &error]() {
        if (sourceFdToClose < 0) return true;
        if (::close(sourceFdToClose) != 0) {
            error = "cannot close FUZZY input before publication: " + std::string(std::strerror(errno));
            return false;
        }
        sourceFdToClose = -1;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceFdToClose](void*) {
        if (sourceFdToClose >= 0) ::close(sourceFdToClose);
    });
#else
    WindowsWorkspaceParent sourceParent, targetParent;
    if (!openWindowsWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWindowsWorkspaceParent(targetPath, false, targetParent, error)) return false;
    HANDLE sourceHandle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(sourceParent.handle, sourceParent.leaf, FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE, sourceHandle, error)) return false;
    FILE_BASIC_INFO basicBefore{}; FILE_STANDARD_INFO standardBefore{};
    if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &basicBefore, sizeof(basicBefore)) ||
        !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &standardBefore, sizeof(standardBefore)) ||
        standardBefore.Directory) { error = "FUZZY input is not a readable regular file"; CloseHandle(sourceHandle); return false; }
    std::wstring tempName; HANDLE outputHandle = INVALID_HANDLE_VALUE;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + L".deployer-tmp-" + pathFromUtf8(sessionTimestamp).wstring() + L"-stream-" + std::to_wstring(i);
        if (ntOpenRelative(targetParent.handle, tempName, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES,
                           FILE_CREATE, FILE_NON_DIRECTORY_FILE, outputHandle, error)) break;
        if (error.find("Win32 80") == std::string::npos && error.find("Win32 183") == std::string::npos) break;
    }
    if (outputHandle == INVALID_HANDLE_VALUE) { error = "cannot create streaming temporary file: " + error; CloseHandle(sourceHandle); return false; }
    bool outputHandleOpen = true;
    bool outputPublished = false;
    resetInput = [sourceHandle, &error]() { LARGE_INTEGER zero{}; if (!SetFilePointerEx(sourceHandle, zero, nullptr, FILE_BEGIN)) { error = "cannot rewind FUZZY input (Win32 " + std::to_string(GetLastError()) + ")"; return false; } return true; };
    readInput = [sourceHandle, &buffer, &error](size_t& count) { DWORD n = 0; if (!ReadFile(sourceHandle, buffer, static_cast<DWORD>(sizeof(buffer)), &n, nullptr)) { error = "FUZZY input read failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } count = n; return true; };
    writeOutput = [outputHandle, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { DWORD n = 0; const DWORD request = static_cast<DWORD>(std::min<size_t>(size - done, 1u << 20)); if (!WriteFile(outputHandle, data + done, request, &n, nullptr) || n == 0) { error = "streaming output write failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } done += n; } return true; };
    verifySnapshot = [sourceHandle, &basicBefore, &standardBefore, &error]() { FILE_BASIC_INFO b{}; FILE_STANDARD_INFO st{}; if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &b, sizeof(b)) || !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &st, sizeof(st)) || b.LastWriteTime.QuadPart != basicBefore.LastWriteTime.QuadPart || b.ChangeTime.QuadPart != basicBefore.ChangeTime.QuadPart || st.EndOfFile.QuadPart != standardBefore.EndOfFile.QuadPart) { error = "FUZZY input changed during streaming patch"; return false; } return true; };
    // Rename the temporary handle itself to the target leaf (handle-relative).
    publishOutput = [outputHandle, &outputHandleOpen, &outputPublished, &targetParent, &error]() { if (!FlushFileBuffers(outputHandle)) { error = "streaming output flush failed before publication (Win32 " + std::to_string(GetLastError()) + ")"; return false; } if (!renameWindowsHandle(outputHandle, targetParent.handle, targetParent.leaf, true, error)) return false; outputPublished = true; const BOOL closed = CloseHandle(outputHandle); outputHandleOpen = false; if (!closed) { error = "output was published atomically, but closing its handle failed (Win32 " + std::to_string(GetLastError()) + "); publication has already occurred"; return false; } return true; };
    discardOutput = [outputHandle, &outputHandleOpen, &outputPublished]() { if (outputHandleOpen) { if (!outputPublished) markWindowsHandleForDeletion(outputHandle); CloseHandle(outputHandle); outputHandleOpen = false; } };
    // Windows cannot reliably replace a destination while this function still
    // holds a read handle to that same file. Keep it open for both passes and
    // snapshot validation, then close it immediately before the atomic rename.
    HANDLE sourceHandleToClose = sourceHandle;
    releaseInput = [&sourceHandleToClose, &error]() {
        if (sourceHandleToClose == INVALID_HANDLE_VALUE) return true;
        if (!CloseHandle(sourceHandleToClose)) {
            error = "cannot close FUZZY input before publication (Win32 " + std::to_string(GetLastError()) + ")";
            return false;
        }
        sourceHandleToClose = INVALID_HANDLE_VALUE;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceHandleToClose](void*) {
        if (sourceHandleToClose != INVALID_HANDLE_VALUE) CloseHandle(sourceHandleToClose);
    });
#endif

    const size_t occurrenceCount = selectedMatches.count();
    if (occurrenceCount == 0) { error = "SEARCH text not found"; discardOutput(); return false; }
    if (occurrenceCount > static_cast<size_t>(INT_MAX)) { error = "too many FUZZY occurrences for OCCURRENCE index range"; discardOutput(); return false; }
    const bool replaceAll = occurrenceSpec == "ALL";
    std::vector<int> selectedIndices;
    if (!replaceAll) {
        selectedIndices = parseOccurrence(occurrenceSpec, static_cast<int>(occurrenceCount), debug);
        if (selectedIndices.empty()) { error = "no valid OCCURRENCE values"; discardOutput(); return false; }
        std::sort(selectedIndices.begin(), selectedIndices.end());
    }
    if (!verifySnapshot() || !resetInput()) { discardOutput(); return false; }

    size_t inputOffset = 0, ordinal = 0, selectedCursor = 0, replacementsDone = 0;
    size_t bufferedCount = 0, bufferedPosition = 0;
    auto transfer = [&](uint64_t amount, bool emit) -> bool {
        while (amount) {
            if (bufferedPosition == bufferedCount) {
                if (!readInput(bufferedCount)) return false;
                bufferedPosition = 0;
                if (bufferedCount == 0) { error = "FUZZY selected range extends beyond input"; return false; }
            }
            const size_t available = bufferedCount - bufferedPosition;
            const size_t take = static_cast<size_t>(std::min<uint64_t>(amount, available));
            if (emit && take && !writeOutput(buffer + bufferedPosition, take)) return false;
            bufferedPosition += take;
            amount -= take;
            inputOffset += take;
        }
        return true;
    };
    bool iterationOk = selectedMatches.forEachForward([&](size_t position, size_t length) {
        ++ordinal;
        const bool selected = replaceAll ||
            (selectedCursor < selectedIndices.size() && ordinal == static_cast<size_t>(selectedIndices[selectedCursor]));
        if (!selected) return true;
        if (position < inputOffset) { error = "FUZZY selected matches are not ordered or overlap"; return false; }
        if (!transfer(static_cast<uint64_t>(position - inputOffset), true)) return false;
        if (!transfer(static_cast<uint64_t>(length), false)) return false;
        if (!replaceText.empty() && !writeOutput(replaceText.data(), replaceText.size())) return false;
        ++replacementsDone;
        if (!replaceAll) ++selectedCursor;
        if (debug) std::cout << "  [PATCH] Replaced FUZZY occurrence #" << ordinal << " at position " << position << std::endl;
        return true;
    });
    if (!iterationOk) {
        if (error.empty()) error = selectedMatches.error().empty() ? "cannot replay selected FUZZY matches" : selectedMatches.error();
        discardOutput(); return false;
    }
    if (ordinal != occurrenceCount || (!replaceAll && selectedCursor != selectedIndices.size())) {
        error = "FUZZY selected match spool is inconsistent"; discardOutput(); return false;
    }
    if (bufferedPosition < bufferedCount) {
        const size_t remaining = bufferedCount - bufferedPosition;
        if (!writeOutput(buffer + bufferedPosition, remaining)) { discardOutput(); return false; }
        inputOffset += remaining;
    }
    for (;;) {
        size_t count = 0;
        if (!readInput(count)) { discardOutput(); return false; }
        if (count == 0) break;
        if (!writeOutput(buffer, count)) { discardOutput(); return false; }
        inputOffset += count;
    }
    if (!verifySnapshot()) { discardOutput(); return false; }
    if (!releaseInput()) { discardOutput(); return false; }
    if (!publishOutput()) { discardOutput(); return false; }
    if (debug) std::cout << "  [PATCH] FUZZY streamed " << occurrenceCount
                         << " matches; replaced " << replacementsDone << std::endl;
    return true;
}



bool streamPatchIgnoreWhitespace(const std::string& inputPath, const std::string& targetPath,
                      const std::string& searchText, const std::string& replaceText,
                      const std::string& occurrenceSpec, const std::string& sessionTimestamp,
                      bool debug, std::string& error) {
    if (searchText.empty()) { error = "SEARCH text is empty"; return false; }
    fs::path resolved;
    if (!resolveWorkspacePath(targetPath, resolved, &error)) return false;

    constexpr size_t kChunkSize = 64 * 1024;
    char buffer[kChunkSize];
    std::function<bool()> resetInput;
    std::function<bool(size_t&)> readInput;
    std::function<bool(const char*, size_t)> writeOutput;
    std::function<bool()> verifySnapshot;
    std::function<bool()> releaseInput;
    std::function<bool()> publishOutput;
    std::function<void()> discardOutput;

#ifndef _WIN32
    PosixWorkspaceParent sourceParent, targetParent;
    if (!openWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWorkspaceParent(targetPath, false, targetParent, error)) return false;
    const int sourceFd = ::openat(sourceParent.fd, sourceParent.leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (sourceFd < 0) { error = "cannot securely open IGNORE_WS input: " + std::string(std::strerror(errno)); return false; }
    struct stat before{};
    if (::fstat(sourceFd, &before) != 0 || !S_ISREG(before.st_mode)) {
        error = "IGNORE_WS input is not a regular file"; ::close(sourceFd); return false;
    }
    std::string tempName;
    int outputFd = -1;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + ".deployer-tmp-" + sessionTimestamp + "-stream-" + std::to_string(i);
        outputFd = ::openat(targetParent.fd, tempName.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (outputFd >= 0) break;
        if (errno != EEXIST) { error = "cannot create streaming temporary file: " + std::string(std::strerror(errno)); ::close(sourceFd); return false; }
    }
    if (outputFd < 0) { error = "cannot allocate streaming temporary filename"; ::close(sourceFd); return false; }
    bool outputFdOpen = true;
    bool outputPublished = false;
    resetInput = [sourceFd, &error]() { if (::lseek(sourceFd, 0, SEEK_SET) < 0) { error = "cannot rewind IGNORE_WS input: " + std::string(std::strerror(errno)); return false; } return true; };
    readInput = [sourceFd, &buffer, &error](size_t& count) { for (;;) { const ssize_t n = ::read(sourceFd, buffer, sizeof(buffer)); if (n < 0 && errno == EINTR) continue; if (n < 0) { error = "IGNORE_WS input read failed: " + std::string(std::strerror(errno)); return false; } count = static_cast<size_t>(n); return true; } };
    writeOutput = [outputFd, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { const size_t request = std::min<size_t>(size - done, 1u << 20); const ssize_t n = ::write(outputFd, data + done, request); if (n < 0 && errno == EINTR) continue; if (n <= 0) { error = "streaming output write failed: " + std::string(std::strerror(errno)); return false; } done += static_cast<size_t>(n); } return true; };
    verifySnapshot = [sourceFd, &before, &error]() { struct stat after{}; if (::fstat(sourceFd, &after) != 0 || !samePosixSnapshot(before, after)) { error = "IGNORE_WS input changed during streaming patch"; return false; } return true; };
    publishOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName, &error]() { if (::fsync(outputFd) != 0) { error = "streaming output fsync failed before publication: " + std::string(std::strerror(errno)); return false; } const int closeResult = ::close(outputFd); outputFdOpen = false; if (closeResult != 0) { error = "streaming output close failed before publication: " + std::string(std::strerror(errno)); return false; } if (::renameat(targetParent.fd, tempName.c_str(), targetParent.fd, targetParent.leaf.c_str()) != 0) { error = "atomic streaming replacement failed before publication: " + std::string(std::strerror(errno)); return false; } outputPublished = true; if (::fsync(targetParent.fd) != 0) { error = "output was published atomically, but parent-directory fsync failed; crash durability is uncertain: " + std::string(std::strerror(errno)); return false; } return true; };
    discardOutput = [outputFd, &outputFdOpen, &outputPublished, &targetParent, &tempName]() { if (outputFdOpen) { ::close(outputFd); outputFdOpen = false; } if (!outputPublished) ::unlinkat(targetParent.fd, tempName.c_str(), 0); };
    // Keep the source descriptor alive through every pass and snapshot check.
    // Release it explicitly before publication so the destination can be atomically
    // replaced on platforms/filesystems that reject replacement while the source
    // file is still open (notably Windows when inputPath == targetPath).
    int sourceFdToClose = sourceFd;
    releaseInput = [&sourceFdToClose, &error]() {
        if (sourceFdToClose < 0) return true;
        if (::close(sourceFdToClose) != 0) {
            error = "cannot close IGNORE_WS input before publication: " + std::string(std::strerror(errno));
            return false;
        }
        sourceFdToClose = -1;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceFdToClose](void*) {
        if (sourceFdToClose >= 0) ::close(sourceFdToClose);
    });
#else
    WindowsWorkspaceParent sourceParent, targetParent;
    if (!openWindowsWorkspaceParent(inputPath, false, sourceParent, error) ||
        !openWindowsWorkspaceParent(targetPath, false, targetParent, error)) return false;
    HANDLE sourceHandle = INVALID_HANDLE_VALUE;
    if (!ntOpenRelative(sourceParent.handle, sourceParent.leaf, FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE, sourceHandle, error)) return false;
    FILE_BASIC_INFO basicBefore{}; FILE_STANDARD_INFO standardBefore{};
    if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &basicBefore, sizeof(basicBefore)) ||
        !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &standardBefore, sizeof(standardBefore)) ||
        standardBefore.Directory) { error = "IGNORE_WS input is not a readable regular file"; CloseHandle(sourceHandle); return false; }
    std::wstring tempName; HANDLE outputHandle = INVALID_HANDLE_VALUE;
    for (unsigned int i = 0; i < 1000; ++i) {
        tempName = targetParent.leaf + L".deployer-tmp-" + pathFromUtf8(sessionTimestamp).wstring() + L"-stream-" + std::to_wstring(i);
        if (ntOpenRelative(targetParent.handle, tempName, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES,
                           FILE_CREATE, FILE_NON_DIRECTORY_FILE, outputHandle, error)) break;
        if (error.find("Win32 80") == std::string::npos && error.find("Win32 183") == std::string::npos) break;
    }
    if (outputHandle == INVALID_HANDLE_VALUE) { error = "cannot create streaming temporary file: " + error; CloseHandle(sourceHandle); return false; }
    bool outputHandleOpen = true;
    bool outputPublished = false;
    resetInput = [sourceHandle, &error]() { LARGE_INTEGER zero{}; if (!SetFilePointerEx(sourceHandle, zero, nullptr, FILE_BEGIN)) { error = "cannot rewind IGNORE_WS input (Win32 " + std::to_string(GetLastError()) + ")"; return false; } return true; };
    readInput = [sourceHandle, &buffer, &error](size_t& count) { DWORD n = 0; if (!ReadFile(sourceHandle, buffer, static_cast<DWORD>(sizeof(buffer)), &n, nullptr)) { error = "IGNORE_WS input read failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } count = n; return true; };
    writeOutput = [outputHandle, &error](const char* data, size_t size) { size_t done = 0; while (done < size) { DWORD n = 0; const DWORD request = static_cast<DWORD>(std::min<size_t>(size - done, 1u << 20)); if (!WriteFile(outputHandle, data + done, request, &n, nullptr) || n == 0) { error = "streaming output write failed (Win32 " + std::to_string(GetLastError()) + ")"; return false; } done += n; } return true; };
    verifySnapshot = [sourceHandle, &basicBefore, &standardBefore, &error]() { FILE_BASIC_INFO b{}; FILE_STANDARD_INFO st{}; if (!GetFileInformationByHandleEx(sourceHandle, FileBasicInfo, &b, sizeof(b)) || !GetFileInformationByHandleEx(sourceHandle, FileStandardInfo, &st, sizeof(st)) || b.LastWriteTime.QuadPart != basicBefore.LastWriteTime.QuadPart || b.ChangeTime.QuadPart != basicBefore.ChangeTime.QuadPart || st.EndOfFile.QuadPart != standardBefore.EndOfFile.QuadPart) { error = "IGNORE_WS input changed during streaming patch"; return false; } return true; };
    // Rename the temporary handle itself to the target leaf (handle-relative).
    publishOutput = [outputHandle, &outputHandleOpen, &outputPublished, &targetParent, &error]() { if (!FlushFileBuffers(outputHandle)) { error = "streaming output flush failed before publication (Win32 " + std::to_string(GetLastError()) + ")"; return false; } if (!renameWindowsHandle(outputHandle, targetParent.handle, targetParent.leaf, true, error)) return false; outputPublished = true; const BOOL closed = CloseHandle(outputHandle); outputHandleOpen = false; if (!closed) { error = "output was published atomically, but closing its handle failed (Win32 " + std::to_string(GetLastError()) + "); publication has already occurred"; return false; } return true; };
    discardOutput = [outputHandle, &outputHandleOpen, &outputPublished]() { if (outputHandleOpen) { if (!outputPublished) markWindowsHandleForDeletion(outputHandle); CloseHandle(outputHandle); outputHandleOpen = false; } };
    // Windows cannot reliably replace a destination while this function still
    // holds a read handle to that same file. Keep it open for both passes and
    // snapshot validation, then close it immediately before the atomic rename.
    HANDLE sourceHandleToClose = sourceHandle;
    releaseInput = [&sourceHandleToClose, &error]() {
        if (sourceHandleToClose == INVALID_HANDLE_VALUE) return true;
        if (!CloseHandle(sourceHandleToClose)) {
            error = "cannot close IGNORE_WS input before publication (Win32 " + std::to_string(GetLastError()) + ")";
            return false;
        }
        sourceHandleToClose = INVALID_HANDLE_VALUE;
        return true;
    };
    auto closeSource = std::shared_ptr<void>(nullptr, [&sourceHandleToClose](void*) {
        if (sourceHandleToClose != INVALID_HANDLE_VALUE) CloseHandle(sourceHandleToClose);
    });
#endif

    // Parse the same whitespace-delimited pattern words used by the legacy
    // matcher. The token window is bounded by SEARCH size; arbitrarily long
    // source tokens are consumed without being retained.
    std::vector<std::string> patternWords;
    {
        std::istringstream patternInput(searchText);
        std::string word;
        while (patternInput >> word) patternWords.push_back(word);
    }
    if (patternWords.empty()) { error = "SEARCH text contains no words"; discardOutput(); return false; }
    size_t maxWordLength = 0;
    for (const auto& word : patternWords) maxWordLength = std::max(maxWordLength, word.size());

    // Match ranges are written to an automatically removed temporary disk
    // index. This prevents memory use from growing with the number of matches
    // or with the amount of whitespace between pattern words.
    FILE* rawIndex = std::tmpfile();
    if (!rawIndex) { error = "cannot create temporary IGNORE_WS range index"; discardOutput(); return false; }
    std::unique_ptr<FILE, int(*)(FILE*)> rangeIndex(rawIndex, &std::fclose);
    std::vector<size_t> tokenPrefix(patternWords.size(), 0);
    for (size_t i = 1; i < patternWords.size(); ++i) {
        size_t matched = tokenPrefix[i - 1];
        while (matched > 0 && patternWords[i] != patternWords[matched])
            matched = tokenPrefix[matched - 1];
        if (patternWords[i] == patternWords[matched]) ++matched;
        tokenPrefix[i] = matched;
    }
    std::vector<uint64_t> tokenStarts(patternWords.size(), 0);
    size_t matchedWords = 0;
    uint64_t tokenOrdinal = 0;
    std::string tokenBuffer;
    tokenBuffer.reserve(maxWordLength);
    bool tokenTooLong = false;
    uint64_t tokenStart = 0;
    uint64_t bytePosition = 0;
    uint64_t occurrenceCount64 = 0;
    auto finishToken = [&](uint64_t tokenEnd) -> bool {
        if (tokenEnd == tokenStart) return true;
        const std::string_view tokenValue = tokenTooLong
            ? std::string_view{} : std::string_view(tokenBuffer);
        tokenStarts[static_cast<size_t>(tokenOrdinal % patternWords.size())] = tokenStart;
        ++tokenOrdinal;
        while (matchedWords > 0 && tokenValue != patternWords[matchedWords])
            matchedWords = tokenPrefix[matchedWords - 1];
        if (tokenValue == patternWords[matchedWords]) ++matchedWords;
        if (matchedWords == patternWords.size()) {
            const uint64_t begin = tokenStarts[static_cast<size_t>((tokenOrdinal - patternWords.size()) % patternWords.size())];
            const uint64_t finish = tokenEnd;
            if (occurrenceCount64 >= static_cast<uint64_t>(INT_MAX)) {
                error = "too many IGNORE_WS occurrences for OCCURRENCE index range";
                return false;
            }
            if (std::fwrite(&begin, sizeof(begin), 1, rangeIndex.get()) != 1 ||
                std::fwrite(&finish, sizeof(finish), 1, rangeIndex.get()) != 1) {
                error = "cannot write IGNORE_WS range index";
                return false;
            }
            ++occurrenceCount64;
            matchedWords = 0; // Preserve the legacy non-overlapping match rule.
        }
        tokenBuffer.clear();
        tokenTooLong = false;
        return true;
    };

    if (!resetInput()) { discardOutput(); return false; }
    for (;;) {
        size_t count = 0;
        if (!readInput(count)) { discardOutput(); return false; }
        if (count == 0) break;
        for (size_t i = 0; i < count; ++i, ++bytePosition) {
            const unsigned char ch = static_cast<unsigned char>(buffer[i]);
            if (std::isspace(ch)) {
                if (!finishToken(bytePosition)) { discardOutput(); return false; }
                tokenStart = bytePosition + 1;
            } else {
                if (tokenBuffer.size() < maxWordLength && !tokenTooLong)
                    tokenBuffer.push_back(static_cast<char>(ch));
                else {
                    tokenTooLong = true;
                    tokenBuffer.clear();
                }
            }
        }
    }
    if (!finishToken(bytePosition)) { discardOutput(); return false; }
    if (occurrenceCount64 == 0) { error = "SEARCH text not found"; discardOutput(); return false; }
    if (occurrenceCount64 > static_cast<uint64_t>(INT_MAX)) {
        error = "too many IGNORE_WS occurrences for OCCURRENCE index range";
        discardOutput(); return false;
    }
    const size_t occurrenceCount = static_cast<size_t>(occurrenceCount64);
    const bool replaceAll = occurrenceSpec == "ALL";
    // Store the user-supplied selection as compact intervals rather than
    // expanding ranges into one integer per occurrence.
    std::vector<std::pair<size_t, size_t>> selectedRanges;
    if (!replaceAll) {
        if (!isValidOccurrence(occurrenceSpec)) {
            error = "invalid OCCURRENCE specification"; discardOutput(); return false;
        }
        auto addSelection = [&](const std::string& item) -> bool {
            if (item == "LAST") {
                selectedRanges.emplace_back(occurrenceCount, occurrenceCount);
                return true;
            }
            const size_t dash = item.find('-');
            int first = 0, last = 0;
            if (dash == std::string::npos) {
                const auto parsed = std::from_chars(item.data(), item.data() + item.size(), first);
                if (parsed.ec != std::errc{} || parsed.ptr != item.data() + item.size()) return false;
                last = first;
            } else {
                const std::string firstText = item.substr(0, dash);
                const std::string lastText = item.substr(dash + 1);
                const auto a = std::from_chars(firstText.data(), firstText.data() + firstText.size(), first);
                const auto b = std::from_chars(lastText.data(), lastText.data() + lastText.size(), last);
                if (a.ec != std::errc{} || a.ptr != firstText.data() + firstText.size() ||
                    b.ec != std::errc{} || b.ptr != lastText.data() + lastText.size()) return false;
            }
            if (first <= 0 || last < first) return false;
            const size_t begin = static_cast<size_t>(first);
            const size_t finish = std::min(static_cast<size_t>(last), occurrenceCount);
            if (begin <= finish) selectedRanges.emplace_back(begin, finish);
            return true;
        };
        if (occurrenceSpec == "LAST") {
            selectedRanges.emplace_back(occurrenceCount, occurrenceCount);
        } else {
            std::string spec = occurrenceSpec;
            if (spec.front() == '[') spec = spec.substr(1, spec.size() - 2);
            std::stringstream items(spec);
            std::string item;
            while (std::getline(items, item, ',')) {
                if (!addSelection(item)) {
                    error = "invalid OCCURRENCE item"; discardOutput(); return false;
                }
            }
        }
        std::sort(selectedRanges.begin(), selectedRanges.end());
        std::vector<std::pair<size_t, size_t>> merged;
        for (const auto& range : selectedRanges) {
            if (merged.empty() || range.first > merged.back().second + 1)
                merged.push_back(range);
            else
                merged.back().second = std::max(merged.back().second, range.second);
        }
        selectedRanges.swap(merged);
        if (selectedRanges.empty()) {
            error = "no valid OCCURRENCE values"; discardOutput(); return false;
        }
    }
    if (std::fflush(rangeIndex.get()) != 0 || std::fseek(rangeIndex.get(), 0, SEEK_SET) != 0) {
        error = "cannot rewind IGNORE_WS range index";
        discardOutput(); return false;
    }
    if (!verifySnapshot() || !resetInput()) { discardOutput(); return false; }

    struct MatchRange { uint64_t start = 0; uint64_t end = 0; };
    MatchRange currentRange;
    bool haveRange = false;
    size_t indexOrdinal = 0;
    size_t selectedRangeCursor = 0;
    auto loadNextSelectedRange = [&]() -> bool {
        uint64_t begin = 0, finish = 0;
        while (std::fread(&begin, sizeof(begin), 1, rangeIndex.get()) == 1) {
            if (std::fread(&finish, sizeof(finish), 1, rangeIndex.get()) != 1 || finish < begin) {
                error = "corrupt IGNORE_WS range index";
                return false;
            }
            ++indexOrdinal;
            if (replaceAll) {
                currentRange = {begin, finish};
                return true;
            }
            while (selectedRangeCursor < selectedRanges.size() &&
                   indexOrdinal > selectedRanges[selectedRangeCursor].second)
                ++selectedRangeCursor;
            if (selectedRangeCursor < selectedRanges.size() &&
                indexOrdinal >= selectedRanges[selectedRangeCursor].first &&
                indexOrdinal <= selectedRanges[selectedRangeCursor].second) {
                currentRange = {begin, finish};
                if (indexOrdinal == selectedRanges[selectedRangeCursor].second)
                    ++selectedRangeCursor;
                return true;
            }
        }
        if (std::ferror(rangeIndex.get())) error = "cannot read IGNORE_WS range index";
        return false;
    };
    haveRange = loadNextSelectedRange();
    if (!haveRange && !error.empty()) { discardOutput(); return false; }

    uint64_t inputOffset = 0;
    size_t replacementsDone = 0;
    for (;;) {
        size_t count = 0;
        if (!readInput(count)) { discardOutput(); return false; }
        if (count == 0) break;
        size_t cursor = 0;
        while (cursor < count) {
            const uint64_t absolute = inputOffset + cursor;
            if (!haveRange) {
                if (!writeOutput(buffer + cursor, count - cursor)) { discardOutput(); return false; }
                cursor = count;
                continue;
            }
            if (absolute < currentRange.start) {
                const uint64_t available = currentRange.start - absolute;
                const size_t amount = static_cast<size_t>(std::min<uint64_t>(available, count - cursor));
                if (amount && !writeOutput(buffer + cursor, amount)) { discardOutput(); return false; }
                cursor += amount;
                continue;
            }
            if (absolute < currentRange.end) {
                const uint64_t remaining = currentRange.end - absolute;
                const size_t amount = static_cast<size_t>(std::min<uint64_t>(remaining, count - cursor));
                cursor += amount;
                if (absolute + amount == currentRange.end) {
                    if (!replaceText.empty() && !writeOutput(replaceText.data(), replaceText.size())) { discardOutput(); return false; }
                    ++replacementsDone;
                    haveRange = loadNextSelectedRange();
                    if (!haveRange && !error.empty()) { discardOutput(); return false; }
                }
                continue;
            }
            error = "IGNORE_WS range ordering is invalid";
            discardOutput(); return false;
        }
        inputOffset += count;
    }
    if (haveRange) { error = "IGNORE_WS match extends beyond input end"; discardOutput(); return false; }
    if (indexOrdinal != occurrenceCount || (!replaceAll && selectedRangeCursor != selectedRanges.size())) {
        error = "IGNORE_WS occurrence index changed during streaming transform";
        discardOutput(); return false;
    }
    if (!verifySnapshot()) { discardOutput(); return false; }
    if (!releaseInput()) { discardOutput(); return false; }
    if (!publishOutput()) { discardOutput(); return false; }
    if (debug) std::cout << "  [PATCH] IGNORE_WS streamed " << occurrenceCount
                         << " matches; replaced " << replacementsDone << std::endl;
    return true;
}

// ============================================================
// ПРИМЕНЕНИЕ ПАТЧЕЙ (с поддержкой разных режимов поиска)
// ============================================================

bool applyPatch(const std::string& filePath, const PatchCommand& patch, 
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles,
                bool debug) {
    std::string normPath = normalizePath(filePath);
    if (normPath.empty()) return false;
    
    std::error_code statusError;
    const fs::file_status fileStatus = fs::status(pathFromUtf8(normPath), statusError);
    if (statusError || !fs::exists(fileStatus)) {
        std::cout << "  [PATCH] ERROR: File does not exist: " << normPath << std::endl;
        return false;
    }
    if (fs::is_directory(fileStatus)) {
        std::cout << "  [PATCH] ERROR: Path is a directory: " << normPath << std::endl;
        return false;
    }

    // Stage 23: do not keep a second full in-memory copy while creating the
    // backup. On the first PATCH, read the published backup as the immutable
    // input snapshot. For later PATCH commands in the same session, read the
    // current target (the original backup must remain unchanged).
    const bool alreadyBackedUp = backedUpFiles.find(normPath) != backedUpFiles.end();
    if (!backupFile(normPath, sessionTimestamp, backedUpFiles, nullptr)) {
        std::cout << "  [PATCH] ERROR: Backup failed; original file was not modified" << std::endl;
        return false;
    }
    const std::string inputPath = alreadyBackedUp
        ? normPath
        : ("backup/" + sessionTimestamp + "/" + normPath);
    std::string searchText = patch.searchText;
    std::string replaceText = patch.replaceText;
    while (!searchText.empty() && searchText.back() == '\r') searchText.pop_back();
    while (!replaceText.empty() && replaceText.back() == '\r') replaceText.pop_back();
    if (searchText.empty()) {
        std::cout << "  [PATCH] ERROR: SEARCH text is empty" << std::endl;
        return false;
    }

    // EXACT, IGNORE_WS and FUZZY candidate discovery read the stable backup/current
    // input incrementally. FUZZY uses external ordering to preserve legacy priority.
    if (patch.mode == SearchMode::EXACT) {
        std::string streamError;
        if (!streamPatchExact(inputPath, normPath, searchText, replaceText,
                              patch.occurrenceSpec, sessionTimestamp, debug, streamError)) {
            std::cout << "  [PATCH] ERROR: Streaming EXACT failed: " << streamError << std::endl;
            return false;
        }
        std::cout << "  [PATCH] SUCCESS" << std::endl;
        if (!writeToLog(sessionTimestamp, "PATCHED", normPath))
            std::cerr << "[LOG] WARNING: file was patched, but its log entry is missing: " << normPath << std::endl;
        return true;
    }

    if (patch.mode == SearchMode::IGNORE_WS) {
        std::string streamError;
        if (!streamPatchIgnoreWhitespace(inputPath, normPath, searchText, replaceText,
                                         patch.occurrenceSpec, sessionTimestamp, debug, streamError)) {
            std::cout << "  [PATCH] ERROR: Streaming IGNORE_WS failed: " << streamError << std::endl;
            return false;
        }
        std::cout << "  [PATCH] SUCCESS" << std::endl;
        if (!writeToLog(sessionTimestamp, "PATCHED", normPath))
            std::cerr << "[LOG] WARNING: file was patched, but its log entry is missing: " << normPath << std::endl;
        return true;
    }

    if (patch.mode == SearchMode::FUZZY) {
        // Stage 34: apply the disk-spooled selected intervals directly to a
        // sibling temporary file. The source is never materialized in RAM.
        std::error_code scanSizeError, scanTimeError;
        const auto scanSizeBefore = fs::file_size(pathFromUtf8(inputPath), scanSizeError);
        const auto scanTimeBefore = fs::last_write_time(pathFromUtf8(inputPath), scanTimeError);
        if (scanSizeError || scanTimeError) {
            std::cout << "  [PATCH] ERROR: Cannot snapshot FUZZY input before scanning" << std::endl;
            return false;
        }
        std::ifstream fuzzyInput(pathFromUtf8(inputPath), std::ios::binary);
        if (!fuzzyInput) {
            std::cout << "  [PATCH] ERROR: Cannot open FUZZY input stream" << std::endl;
            return false;
        }
        FuzzyCandidateSorter sorter(4u * 1024u * 1024u);
        std::string fuzzyError;
        if (!streamFuzzyCandidates(fuzzyInput, searchText, patch.fuzzyThreshold, sorter, fuzzyError)) {
            std::cout << "  [PATCH] ERROR: FUZZY candidate scan failed: " << fuzzyError << std::endl;
            return false;
        }
        fuzzyInput.close();
        std::error_code scanSizeAfterError, scanTimeAfterError;
        const auto scanSizeAfter = fs::file_size(pathFromUtf8(inputPath), scanSizeAfterError);
        const auto scanTimeAfter = fs::last_write_time(pathFromUtf8(inputPath), scanTimeAfterError);
        if (scanSizeAfterError || scanTimeAfterError || scanSizeBefore != scanSizeAfter || scanTimeBefore != scanTimeAfter) {
            std::cout << "  [PATCH] ERROR: FUZZY input changed during candidate scan" << std::endl;
            return false;
        }
        std::error_code sizeError;
        const uintmax_t inputSize = fs::file_size(pathFromUtf8(inputPath), sizeError);
        if (sizeError || inputSize > static_cast<uintmax_t>(std::numeric_limits<size_t>::max())) {
            std::cout << "  [PATCH] ERROR: Cannot determine FUZZY input size" << std::endl;
            return false;
        }
        FuzzyDiskIntervalIndex accepted(static_cast<size_t>(inputSize));
        FuzzySelectedMatchStore selected(1024u * 1024u);
        if (!sorter.finish([&](const BuiltinFuzzyMatch& candidate) {
                if (accepted.accept(candidate.byteStart, candidate.byteLength) &&
                    !selected.add(candidate.byteStart, candidate.byteLength)) return false;
                return accepted.error().empty() && selected.error().empty();
            }) || !selected.finish()) {
            const std::string why = !accepted.error().empty() ? accepted.error() :
                (!selected.error().empty() ? selected.error() : sorter.error());
            std::cout << "  [PATCH] ERROR: FUZZY selection failed: " << why << std::endl;
            return false;
        }
        std::string streamError;
        if (!streamPatchFuzzy(inputPath, normPath, replaceText, patch.occurrenceSpec,
                              sessionTimestamp, debug, selected, streamError)) {
            std::cout << "  [PATCH] ERROR: Streaming FUZZY failed: " << streamError << std::endl;
            return false;
        }
        std::cout << "  [PATCH] SUCCESS" << std::endl;
        if (!writeToLog(sessionTimestamp, "PATCHED", normPath))
            std::cerr << "[LOG] WARNING: file was patched, but its log entry is missing: " << normPath << std::endl;
        return true;
    }

    std::string fileContent;
    std::string readError;
    if (!readWorkspaceFile(inputPath, fileContent, readError)) {
        std::cout << "  [PATCH] ERROR: Cannot read stable PATCH input: " << readError << std::endl;
        return false;
    }
    
    std::vector<size_t> positions;
    std::vector<size_t> positionLengths;
    std::unique_ptr<FuzzySelectedMatchStore> fuzzySelected;
    
    switch (patch.mode) {
        case SearchMode::IGNORE_WS: {
            // Поиск с игнорированием пробелов
            const auto matches = findAllIgnoreWhitespace(fileContent, searchText);
            for (const auto& match : matches) {
                positions.push_back(match.start);
                positionLengths.push_back(match.end - match.start);
            }
            if (debug) {
                std::cout << "  [PATCH] IGNORE_WS mode found " << positions.size() << " occurrences" << std::endl;
            }
            break;
        }
        
        case SearchMode::EXACT:
        default: {
            // Stage 24: linear-time incremental KMP scan. Feeding fixed-size
            // chunks exercises the same matcher contract needed by the later
            // file-handle streaming reader and avoids quadratic find() behavior
            // for long/repetitive search patterns.
            ExactStreamMatcher matcher(searchText);
            constexpr size_t scanChunkSize = 64 * 1024;
            for (size_t offset = 0; offset < fileContent.size(); offset += scanChunkSize) {
                const size_t count = std::min(scanChunkSize, fileContent.size() - offset);
                matcher.feed(fileContent.data() + offset, count,
                    [&positions](size_t matchOffset) { positions.push_back(matchOffset); });
            }
            positionLengths.assign(positions.size(), searchText.length());
            if (debug) {
                std::cout << "  [PATCH] EXACT mode found " << positions.size() << " occurrences" << std::endl;
            }
            break;
        }
    }
    
    const size_t occurrenceCount = fuzzySelected ? fuzzySelected->count() : positions.size();
    if (occurrenceCount == 0) {
        std::cout << "  [PATCH] ERROR: SEARCH text not found" << std::endl;
        return false;
    }
    if (occurrenceCount > static_cast<size_t>(INT_MAX)) {
        std::cout << "  [PATCH] ERROR: too many occurrences for OCCURRENCE index range" << std::endl;
        return false;
    }
    
    std::vector<int> indices;
    if (!fuzzySelected || patch.occurrenceSpec != "ALL")
        indices = parseOccurrence(patch.occurrenceSpec, static_cast<int>(occurrenceCount), debug);
    if (indices.empty() && !(fuzzySelected && patch.occurrenceSpec == "ALL")) {
        std::cout << "  [PATCH] ERROR: No valid occurrences" << std::endl;
        return false;
    }
    
    // Сортируем индексы в порядке убывания (замена с конца).
    std::sort(indices.begin(), indices.end(), std::greater<int>());

    if (fuzzySelected) {
        size_t ordinal = occurrenceCount;
        size_t selectedCursor = 0;
        const bool replaceAll = patch.occurrenceSpec == "ALL";
        const bool applied = fuzzySelected->forEachReverse([&](size_t position, size_t length) {
            const bool selected = replaceAll ||
                (selectedCursor < indices.size() && ordinal == static_cast<size_t>(indices[selectedCursor]));
            if (selected) {
                if (position > fileContent.size() || length > fileContent.size() - position) return false;
                fileContent.replace(position, length, replaceText);
                if (selectedCursor < indices.size() && !replaceAll) ++selectedCursor;
                if (debug) std::cout << "  [PATCH] Replaced FUZZY occurrence #" << ordinal
                                     << " at position " << position << std::endl;
            }
            if (ordinal > 0) --ordinal;
            return true;
        });
        if (!applied) {
            std::cout << "  [PATCH] ERROR: Cannot replay selected FUZZY matches: "
                      << fuzzySelected->error() << std::endl;
            return false;
        }
    }

    // Apply replacements in descending byte-offset order directly to the
    // single working buffer. This avoids the former full-size resultContent
    // copy while preserving all earlier offsets.
    for (int idx : indices) {
        if (fuzzySelected) break;
        if (idx <= 0) continue;
        const size_t positionIndex = static_cast<size_t>(idx - 1);
        if (positionIndex >= positions.size()) continue;

        const size_t replacePos = positions[positionIndex];
        const size_t replaceLen = positionIndex < positionLengths.size()
            ? positionLengths[positionIndex] : searchText.length();
        
        
        // Проверяем, что там действительно нужный текст (для EXACT режима)
        if (patch.mode == SearchMode::EXACT) {
            if (fileContent.substr(replacePos, searchText.length()) != searchText) {
                if (debug) std::cout << "  [PATCH] Warning: text mismatch" << std::endl;
                continue;
            }
        }
        
        fileContent.replace(replacePos, replaceLen, replaceText);
        
        if (debug) {
            std::cout << "  [PATCH] Replaced occurrence #" << idx << " at position " << replacePos << std::endl;
        }
    }
    
    // Write to a sibling temporary file and replace the target only after the
    // complete output has been flushed and closed successfully.
    std::string writeError;
    if (!writeFileAtomically(normPath, fileContent, sessionTimestamp, writeError)) {
        std::cout << "  [PATCH] FAILED - " << writeError << std::endl;
        return false;
    }

    std::cout << "  [PATCH] SUCCESS" << std::endl;
    if (!writeToLog(sessionTimestamp, "PATCHED", normPath))
        std::cerr << "[LOG] WARNING: file was patched, but its log entry is missing: " << normPath << std::endl;
    return true;
}

bool createFile(const std::string& path, const std::vector<std::string>& content,
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles) {
    std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;
    
    std::cout << "  [FILE] Creating: " << normPath << std::endl;
    
    bool fileAlreadyExists = fileExists(normPath);
    
    if (fileAlreadyExists) {
        if (!backupFile(normPath, sessionTimestamp, backedUpFiles)) {
            std::cout << "  [FILE] ERROR: Backup failed; original file was not modified" << std::endl;
            return false;
        }
    }

    size_t pos = normPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string dir = normPath.substr(0, pos);
        if (!directoryExists(dir) && !createDirectory(dir)) {
            std::cout << "  [FILE] FAILED - cannot create parent directory: " << dir << std::endl;
            return false;
        }
    }

    std::string fullContent;
    for (size_t i = 0; i < content.size(); i++) {
        fullContent += content[i];
        if (i < content.size() - 1) fullContent += "\n";
    }
    
    std::string writeError;
    if (!writeFileAtomically(normPath, fullContent, sessionTimestamp, writeError)) {
        std::cout << "  [FILE] FAILED - " << writeError << std::endl;
        return false;
    }

    std::cout << "  [FILE] SUCCESS - wrote " << fullContent.size() << " bytes" << std::endl;
    if (!writeToLog(sessionTimestamp, fileAlreadyExists ? "MODIFIED" : "CREATED", normPath))
        std::cerr << "[LOG] WARNING: file was written, but its log entry is missing: " << normPath << std::endl;
    return true;
}

