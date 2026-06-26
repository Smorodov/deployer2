#include <limits>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <windows.h>
#include <locale>
#include <memory>
#include <cwchar>
#include <cctype>
#include <set>
#include <regex>
#include <cstring>
#include <ctime>

#pragma push_macro("DELETE")
#pragma push_macro("INSERT")
#pragma push_macro("EQUAL")
#undef DELETE
#undef INSERT
#undef EQUAL

#include "diff_match_patch.h"

#pragma pop_macro("DELETE")
#pragma pop_macro("INSERT")
#pragma pop_macro("EQUAL")

// Константы
const size_t MAX_DIRECTORY_DEPTH = 1000;
const std::string FORBIDDEN_PATH_CHARS = "<>:\"|?*";

// Состояния парсера
enum class ParserState {
    IDLE,
    IN_FILE,
    IN_PATCH
};

// Режимы поиска
enum class SearchMode {
    EXACT,      // Точное совпадение (по умолчанию)
    IGNORE_WS,  // Игнорировать пробельные символы
    FUZZY       // Нечёткий поиск через diff_match_patch
};

// Структуры
struct PatchCommand {
    std::string path;
    std::string searchText;
    std::string occurrenceSpec;
    std::string replaceText;
    SearchMode mode = SearchMode::EXACT;
    float fuzzyThreshold = 0.5f;
};

struct Command {
    std::string type;
    std::string path;
    std::vector<std::string> content;
    std::string timestamp;
};

struct PatchInfo {
    std::string path;
    PatchCommand patch;
    std::string timestamp;
};

struct ParsedCommand {
    std::string type;
    std::string timestamp;
    std::string path;
    bool valid;
    bool isClosing;
};

struct ScriptError {
    int lineNumber;
    std::string message;
    std::string line;
};

struct FuzzyMatchResult {
    size_t start;
    size_t end;
    bool found;
};

enum class FileEncoding { UTF8, UTF16LE, UTF16BE, ASCII };

// ============================================================
// НАСТРОЙКА ЛОКАЛИ И КОНСОЛИ
// ============================================================

void setupEnvironment() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    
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

bool isValidTimestamp(const std::string& ts) {
    std::regex tsRegex(R"(^[0-9]{14}$)");
    return std::regex_match(ts, tsRegex);
}

bool isValidOccurrence(const std::string& spec) {
    std::regex occRegex(
        R"(^(ALL|LAST|\d+|\d+-\d+|\[\d+(?:,\d+)*(?:,\d+-\d+)*\]|\[\d+(?:-\d+)?(?:,\d+(?:-\d+)?)*\])$)"
    );
    return std::regex_match(spec, occRegex);
}

bool hasForbiddenChars(const std::string& path) {
    std::regex forbiddenRegex(R"([<>:\"|?*])");
    return std::regex_search(path, forbiddenRegex);
}

// ============================================================
// КОНВЕРТАЦИЯ И КОДИРОВКИ
// ============================================================

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, NULL, 0);
    if (len <= 0) return L"";
    if (len == 1) return L"";
    std::wstring result(len - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &result[0], len);
    return result;
}

std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, NULL, 0, NULL, NULL);
    if (len <= 0) return "";
    std::string result(len - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &result[0], len, NULL, NULL);
    return result;
}

FileEncoding detectEncoding(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return FileEncoding::ASCII;
    unsigned char bom[3] = {0};
    file.read(reinterpret_cast<char*>(bom), 3);
    file.close();
    if (bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF) return FileEncoding::UTF8;
    else if (bom[0] == 0xFF && bom[1] == 0xFE) return FileEncoding::UTF16LE;
    else if (bom[0] == 0xFE && bom[1] == 0xFF) return FileEncoding::UTF16BE;
    return FileEncoding::ASCII;
}

// Функция для проверки наличия BOM в UTF-16 файле
bool hasUtf16Bom(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return false;
    unsigned char bom[2] = {0};
    file.read(reinterpret_cast<char*>(bom), 2);
    file.close();
    return (bom[0] == 0xFF && bom[1] == 0xFE);
}

// Функция для проверки существования файла (не директории)
bool fileExists(const std::string& path) {
    if (path.empty()) return false;
    std::wstring wpath = utf8ToWide(path);
    DWORD attrib = GetFileAttributesW(wpath.c_str());
    return (attrib != INVALID_FILE_ATTRIBUTES && !(attrib & FILE_ATTRIBUTE_DIRECTORY));
}

std::vector<std::string> readUtf16LeFile(const std::string& filename, bool debug = false) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return {};
    file.seekg(2);
    std::vector<char> buffer((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    if (buffer.size() % sizeof(wchar_t) != 0) {
        if (debug) std::cout << "Warning: UTF-16 file has odd size, truncating" << std::endl;
        buffer.resize(buffer.size() - (buffer.size() % sizeof(wchar_t)));
    }
    if (buffer.empty()) return {};
    size_t wcharCount = buffer.size() / sizeof(wchar_t);
    std::wstring wstr;
    wstr.resize(wcharCount);
    if (wcharCount > 0) {
        memcpy(&wstr[0], buffer.data(), buffer.size());
    }
    std::vector<std::string> lines;
    std::wstring currentLine;
    for (wchar_t ch : wstr) {
        if (ch == L'\n') {
            std::string utf8Line = wideToUtf8(currentLine);
            if (!utf8Line.empty() && utf8Line.back() == '\r') utf8Line.pop_back();
            lines.push_back(utf8Line);
            currentLine.clear();
        } else if (ch != L'\r') {
            currentLine += ch;
        }
    }
    if (!currentLine.empty()) {
        std::string utf8Line = wideToUtf8(currentLine);
        if (!utf8Line.empty() && utf8Line.back() == '\r') utf8Line.pop_back();
        lines.push_back(utf8Line);
    }
    if (debug) std::cout << "Read UTF-16LE file, " << lines.size() << " lines" << std::endl;
    return lines;
}

std::vector<std::string> readUtf8File(const std::string& filename, bool debug = false) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return {};
    unsigned char bom[3] = {0};
    file.read(reinterpret_cast<char*>(bom), 3);
    bool hasBOM = (file.gcount() == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF);
    if (!hasBOM) {
        file.clear();
        file.seekg(0);
    } else if (debug) {
        std::cout << "UTF-8 BOM detected and skipped" << std::endl;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    file.close();
    if (debug) std::cout << "Read UTF-8 file, " << lines.size() << " lines" << std::endl;
    return lines;
}

std::vector<std::string> readScriptLines(const std::string& filename, bool debug = false) {
    FileEncoding encoding = detectEncoding(filename);
    if (debug) {
        std::cout << "Detected encoding: ";
        switch (encoding) {
            case FileEncoding::UTF8: std::cout << "UTF-8"; break;
            case FileEncoding::UTF16LE: std::cout << "UTF-16LE"; break;
            case FileEncoding::UTF16BE: std::cout << "UTF-16BE"; break;
            default: std::cout << "ASCII"; break;
        }
        std::cout << std::endl;
    }
    switch (encoding) {
        case FileEncoding::UTF16LE: return readUtf16LeFile(filename, debug);
        case FileEncoding::UTF16BE: std::cout << "ERROR: UTF-16BE not supported" << std::endl; return {};
        default: return readUtf8File(filename, debug);
    }
}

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
    
    while (!result.empty() && (result.front() == '/' || result.front() == '\\')) {
        result.erase(0, 1);
    }
    
    if (hasForbiddenChars(result)) {
        std::cerr << "  [ERROR] Forbidden character in path: " << path << std::endl;
        return "";
    }
    
    if (result.find("..") != std::string::npos) {
        std::cerr << "  [ERROR] '..' not allowed: " << path << std::endl;
        return "";
    }
    
    std::replace(result.begin(), result.end(), '\\', '/');
    
    while (result.find("./") == 0) result = result.substr(2);
    while (result.find("../") == 0) result = result.substr(3);
    
    size_t pos;
    while ((pos = result.find("//")) != std::string::npos) {
        result.erase(pos, 1);
    }
    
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
    DWORD len = GetCurrentDirectoryW(0, NULL);
    if (len == 0) return "";
    std::vector<wchar_t> buffer(len);
    GetCurrentDirectoryW(len, buffer.data());
    return wideToUtf8(std::wstring(buffer.data()));
}

bool directoryExists(const std::string& path) {
    if (path.empty()) return false;
    std::wstring wpath = utf8ToWide(path);
    DWORD attrib = GetFileAttributesW(wpath.c_str());
    return (attrib != INVALID_FILE_ATTRIBUTES && (attrib & FILE_ATTRIBUTE_DIRECTORY));
}

bool createDirectory(const std::string& path) {
    std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;
    
    std::cout << "  [DIR] Creating: " << normPath << std::endl;
    
    size_t pos = 0;
    std::string currentPath;
    bool success = true;
    
    while (pos < normPath.length()) {
        pos = normPath.find_first_of("/\\", pos);
        if (pos == std::string::npos) {
            currentPath = normPath;
        } else {
            currentPath = normPath.substr(0, pos);
            pos++;
        }
        
        if (!currentPath.empty() && !directoryExists(currentPath)) {
            std::wstring wcurrent = utf8ToWide(currentPath);
            if (!CreateDirectoryW(wcurrent.c_str(), NULL)) {
                DWORD error = GetLastError();
                if (error != ERROR_ALREADY_EXISTS) {
                    std::cout << "  [DIR] FAILED - error: " << error << std::endl;
                    success = false;
                    break;
                }
            }
        }
        
        if (pos >= normPath.length() || pos == std::string::npos) break;
    }
    
    if (success) {
        std::cout << "  [DIR] OK" << std::endl;
        return true;
    }
    
    return false;
}

// ============================================================
// ПРОТОКОЛИРОВАНИЕ (ЛОГ)
// ============================================================

void writeToLog(const std::string& sessionTimestamp, const std::string& action, const std::string& filePath) {
    std::string logFilePath = "backup/" + sessionTimestamp + "/deploy.log";
    
    size_t pos = logFilePath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string logDir = logFilePath.substr(0, pos);
        createDirectory(logDir);
    }
    
    std::ofstream logFile(logFilePath, std::ios::app);
    if (logFile.is_open()) {
        logFile << "[" << action << "] " << filePath << "\n";
        logFile.close();
    }
}

// ============================================================
// РЕЗЕРВНОЕ КОПИРОВАНИЕ
// ============================================================

bool backupFile(const std::string& filePath, const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles) {
    if (backedUpFiles.find(filePath) != backedUpFiles.end()) {
        return true;
    }
    
    if (!fileExists(filePath)) {
        return false;
    }
    
    std::string backupDir = "backup/" + sessionTimestamp;
    std::string backupPath = backupDir + "/" + filePath;
    
    size_t pos = backupPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string backupParent = backupPath.substr(0, pos);
        createDirectory(backupParent);
    }
    
    std::wstring wsrc = utf8ToWide(filePath);
    std::wstring wdst = utf8ToWide(backupPath);
    
    if (!CopyFileW(wsrc.c_str(), wdst.c_str(), FALSE)) {
        DWORD error = GetLastError();
        std::cout << "  [BACKUP] WARNING: Failed to backup " << filePath << " (error: " << error << ")" << std::endl;
        return false;
    }
    
    backedUpFiles.insert(filePath);
    std::cout << "  [BACKUP] Saved: " << backupPath << std::endl;
    writeToLog(sessionTimestamp, "BACKUP", filePath);
    return true;
}

// ============================================================
// ПОИСК С ИГНОРИРОВАНИЕМ ПРОБЕЛОВ
// ============================================================

FuzzyMatchResult findIgnoreWhitespace(const std::string& text, const std::string& pattern) {
    FuzzyMatchResult result = {0, 0, false};
    
    if (pattern.empty()) return result;
    
    // Разбиваем паттерн на слова
    std::vector<std::string> patternWords;
    std::stringstream ss(pattern);
    std::string word;
    while (ss >> word) {
        patternWords.push_back(word);
    }
    
    if (patternWords.empty()) return result;
    
    // Ищем последовательность слов в тексте
    size_t textPos = 0;
    while (textPos < text.length()) {
        // Находим начало первого слова
        while (textPos < text.length() && std::isspace(static_cast<unsigned char>(text[textPos]))) {
            textPos++;
        }
        
        if (textPos >= text.length()) break;
        
        size_t matchStart = textPos;
        size_t wordIdx = 0;
        size_t currentPos = textPos;
        
        // Пытаемся найти все слова паттерна по порядку
        while (wordIdx < patternWords.size()) {
            // Пропускаем пробелы перед словом
            while (currentPos < text.length() && std::isspace(static_cast<unsigned char>(text[currentPos]))) {
                currentPos++;
            }
            
            if (currentPos >= text.length()) break;
            
            // Находим конец текущего слова в тексте
            size_t wordStart = currentPos;
            while (currentPos < text.length() && !std::isspace(static_cast<unsigned char>(text[currentPos]))) {
                currentPos++;
            }
            
            std::string currentWord = text.substr(wordStart, currentPos - wordStart);
            
            if (currentWord == patternWords[wordIdx]) {
                wordIdx++;
            } else {
                break;
            }
        }
        
        // Если все слова найдены
        if (wordIdx == patternWords.size()) {
            result.start = matchStart;
            result.end = currentPos;
            result.found = true;
            break;
        }
        
        // Переходим к следующей позиции
        textPos++;
    }
    
    return result;
}

// ============================================================
// ПАРСИНГ КОМАНД С ПОМОЩЬЮ REGEX
// ============================================================

ParsedCommand parseCommandLine(const std::string& line, bool debugMode = false) {
    ParsedCommand result;
    result.valid = false;
    result.isClosing = false;
    
    std::string l = line;
    if (l.size() >= 3 && 
        static_cast<unsigned char>(l[0]) == 0xEF &&
        static_cast<unsigned char>(l[1]) == 0xBB &&
        static_cast<unsigned char>(l[2]) == 0xBF) {
        l = l.substr(3);
    }
    
    if (debugMode) {
        std::cout << "  [DEBUG] parseCommandLine line: '" << l << "'" << std::endl;
    }
    
    std::smatch match;
    
    std::regex dirRegex(R"(^\s*<@DIR@\s+(\d{14})\s+(.+?)\s*>$)");
    if (std::regex_match(l, match, dirRegex)) {
        if (debugMode) std::cout << "  [DEBUG] Matched DIR" << std::endl;
        result.type = "DIR";
        result.timestamp = match[1].str();
        result.path = normalizePath(match[2].str());
        result.valid = true;
        return result;
    }
    
    std::regex fileRegex(R"(^\s*<@FILE@\s+(\d{14})\s+(.+?)\s*>$)");
    if (std::regex_match(l, match, fileRegex)) {
        if (debugMode) std::cout << "  [DEBUG] Matched FILE" << std::endl;
        result.type = "FILE";
        result.timestamp = match[1].str();
        result.path = normalizePath(match[2].str());
        result.valid = true;
        return result;
    }
    
    std::regex patchRegex(R"(^\s*<@PATCH@\s+(\d{14})\s+(.+?)\s*>$)");
    if (std::regex_match(l, match, patchRegex)) {
        if (debugMode) std::cout << "  [DEBUG] Matched PATCH" << std::endl;
        result.type = "PATCH";
        result.timestamp = match[1].str();
        result.path = normalizePath(match[2].str());
        result.valid = true;
        return result;
    }
    
    std::regex endfileRegex(R"(^\s*<@ENDFILE@\s+(\d{14})\s*>$)");
    if (std::regex_match(l, match, endfileRegex)) {
        if (debugMode) std::cout << "  [DEBUG] Matched ENDFILE" << std::endl;
        result.type = "ENDFILE";
        result.timestamp = match[1].str();
        result.isClosing = true;
        result.valid = true;
        return result;
    }
    
    std::regex endpatchRegex(R"(^\s*<@ENDPATCH@\s+(\d{14})\s*>$)");
    if (std::regex_match(l, match, endpatchRegex)) {
        if (debugMode) std::cout << "  [DEBUG] Matched ENDPATCH" << std::endl;
        result.type = "ENDPATCH";
        result.timestamp = match[1].str();
        result.isClosing = true;
        result.valid = true;
        return result;
    }
    
    if (debugMode) {
        std::cout << "  [DEBUG] No match for line" << std::endl;
    }
    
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
        if (cmd.timestamp != sessionTimestamp) continue;
        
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
                    if (cmd.type == "ENDFILE") {
                        state = ParserState::IDLE;
                    } else {
                        errors.push_back({lineNum, "Expected ENDFILE but got " + cmd.type + " while in FILE block", line});
                    }
                }
                break;
                
            case ParserState::IN_PATCH:
                if (cmd.valid && cmd.isClosing) {
                    if (cmd.type == "ENDPATCH") {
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
    
    bool isValid = validateScriptSyntax(lines, sessionTimestamp, debugMode, errors);
    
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

std::vector<int> parseOccurrence(const std::string& spec, int maxOccurrence, bool debug = false) {
    std::vector<int> result;
    
    if (!isValidOccurrence(spec)) {
        if (debug) std::cout << "  [PATCH] Invalid OCCURRENCE spec: " << spec << std::endl;
        return result;
    }
    
    if (spec == "ALL") {
        for (int i = 1; i <= maxOccurrence; i++) result.push_back(i);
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
            try {
                std::string startStr = token.substr(0, dash);
                std::string endStr = token.substr(dash + 1);
                
                if (startStr.empty() || endStr.empty()) {
                    if (debug) std::cout << "  [PATCH] Invalid range format: " << token << std::endl;
                    continue;
                }
                
                int start = std::stoi(startStr);
                int end = std::stoi(endStr);
                
                if (start <= 0 || end <= 0) {
                    if (debug) std::cout << "  [PATCH] Range values must be positive: " << token << std::endl;
                    continue;
                }
                
                if (start > end) {
                    if (debug) std::cout << "  [PATCH] Invalid range (start > end): " << token << std::endl;
                    continue;
                }
                
                for (int i = start; i <= end && i <= maxOccurrence; i++) result.push_back(i);
            } catch (const std::exception& e) {
                if (debug) std::cout << "  [PATCH] Exception parsing range: " << token << " - " << e.what() << std::endl;
                continue;
            }
        } else if (token == "LAST") {
            if (maxOccurrence > 0) result.push_back(maxOccurrence);
        } else {
            try {
                int num = std::stoi(token);
                if (num <= 0) {
                    if (debug) std::cout << "  [PATCH] Occurrence number must be positive: " << num << std::endl;
                    continue;
                }
                if (num <= maxOccurrence) result.push_back(num);
            } catch (const std::exception& e) {
                if (debug) std::cout << "  [PATCH] Exception parsing number: " << token << " - " << e.what() << std::endl;
                continue;
            }
        }
    }
    
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

// ============================================================
// ПРИМЕНЕНИЕ ПАТЧЕЙ (с поддержкой разных режимов поиска)
// ============================================================

bool applyPatch(const std::string& filePath, const PatchCommand& patch, 
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles,
                bool strict = false, bool debug = false) {
    std::string normPath = normalizePath(filePath);
    if (normPath.empty()) return false;
    
    std::wstring wpath = utf8ToWide(normPath);
    DWORD attrib = GetFileAttributesW(wpath.c_str());
    if (attrib == INVALID_FILE_ATTRIBUTES) {
        std::cout << "  [PATCH] ERROR: File does not exist: " << normPath << std::endl;
        return false;
    }
    if (attrib & FILE_ATTRIBUTE_DIRECTORY) {
        std::cout << "  [PATCH] ERROR: Path is a directory: " << normPath << std::endl;
        return false;
    }
    
    backupFile(normPath, sessionTimestamp, backedUpFiles);
    
    // Читаем файл как единый блок
    std::ifstream file(normPath, std::ios::binary);
    if (!file.is_open()) {
        std::cout << "  [PATCH] ERROR: Cannot read file" << std::endl;
        return false;
    }
    
    std::string fileContent((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    
    std::string searchText = patch.searchText;
    std::string replaceText = patch.replaceText;
    
    while (!searchText.empty() && searchText.back() == '\r') searchText.pop_back();
    while (!replaceText.empty() && replaceText.back() == '\r') replaceText.pop_back();
    
    if (searchText.empty()) {
        std::cout << "  [PATCH] ERROR: SEARCH text is empty" << std::endl;
        return false;
    }
    
    std::vector<size_t> positions;
    
    switch (patch.mode) {
        case SearchMode::IGNORE_WS: {
            // Поиск с игнорированием пробелов
            std::string tempContent = fileContent;
            size_t offset = 0;
            while (true) {
                FuzzyMatchResult match = findIgnoreWhitespace(tempContent, searchText);
                if (!match.found) break;
                positions.push_back(offset + match.start);
                offset += match.end;
                if (offset >= tempContent.length()) break;
                tempContent = tempContent.substr(match.end);
            }
            if (debug) {
                std::cout << "  [PATCH] IGNORE_WS mode found " << positions.size() << " occurrences" << std::endl;
            }
            break;
        }
        
        case SearchMode::FUZZY: {
            // Нечёткий поиск через diff_match_patch
            diff_match_patch<std::wstring> dmp;
            dmp.Match_Threshold = patch.fuzzyThreshold;
            dmp.Match_Distance = 1000;
            
            std::wstring wideContent = utf8ToWide(fileContent);
            std::wstring wideSearch = utf8ToWide(searchText);
            
            int pos = 0;
            while (true) {
                int matchPos = dmp.match_main(wideContent, wideSearch, pos);
                if (matchPos == -1) break;
                positions.push_back((size_t)matchPos);
                pos = matchPos + 1;
            }
            if (debug) {
                std::cout << "  [PATCH] FUZZY mode (threshold=" << patch.fuzzyThreshold 
                          << ") found " << positions.size() << " occurrences" << std::endl;
            }
            break;
        }
        
        case SearchMode::EXACT:
        default: {
            // Точный поиск
            size_t pos = 0;
            while ((pos = fileContent.find(searchText, pos)) != std::string::npos) {
                positions.push_back(pos);
                pos += searchText.length();
            }
            if (debug) {
                std::cout << "  [PATCH] EXACT mode found " << positions.size() << " occurrences" << std::endl;
            }
            break;
        }
    }
    
    if (positions.empty()) {
        std::cout << "  [PATCH] ERROR: SEARCH text not found" << std::endl;
        return false;
    }
    
    std::vector<int> indices = parseOccurrence(patch.occurrenceSpec, (int)positions.size(), debug);
    if (indices.empty()) {
        std::cout << "  [PATCH] ERROR: No valid occurrences" << std::endl;
        return false;
    }
    
    // Сортируем индексы в порядке убывания (замена с конца)
    std::sort(indices.begin(), indices.end(), std::greater<int>());
    
    std::string resultContent = fileContent;
    
    for (int idx : indices) {
        if (idx - 1 >= (int)positions.size()) continue;
        
        size_t replacePos = positions[idx - 1];
        size_t replaceLen = searchText.length();
        
        // Для IGNORE_WS нужно найти реальную длину фрагмента
        if (patch.mode == SearchMode::IGNORE_WS) {
            std::string temp = resultContent.substr(replacePos);
            FuzzyMatchResult match = findIgnoreWhitespace(temp, searchText);
            if (match.found) {
                replaceLen = match.end;
            }
        }
        
        // Проверяем, что там действительно нужный текст (для EXACT режима)
        if (patch.mode == SearchMode::EXACT) {
            if (resultContent.substr(replacePos, searchText.length()) != searchText) {
                if (debug) std::cout << "  [PATCH] Warning: text mismatch" << std::endl;
                continue;
            }
        }
        
        resultContent.replace(replacePos, replaceLen, replaceText);
        
        if (debug) {
            std::cout << "  [PATCH] Replaced occurrence #" << idx << " at position " << replacePos << std::endl;
        }
    }
    
    // Записываем файл
    std::ofstream outFile(normPath, std::ios::binary);
    if (!outFile.is_open()) {
        std::cout << "  [PATCH] FAILED - Cannot write file" << std::endl;
        return false;
    }
    
    outFile.write(resultContent.c_str(), resultContent.size());
    outFile.close();
    
    if (outFile.good()) {
        std::cout << "  [PATCH] SUCCESS" << std::endl;
        writeToLog(sessionTimestamp, "PATCHED", normPath);
        return true;
    }
    
    std::cout << "  [PATCH] FAILED - write error" << std::endl;
    return false;
}

bool createFile(const std::string& path, const std::vector<std::string>& content,
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles) {
    std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;
    
    std::cout << "  [FILE] Creating: " << normPath << std::endl;
    
    bool fileAlreadyExists = fileExists(normPath);
    
    if (fileAlreadyExists) {
        backupFile(normPath, sessionTimestamp, backedUpFiles);
        writeToLog(sessionTimestamp, "MODIFIED", normPath);
    } else {
        writeToLog(sessionTimestamp, "CREATED", normPath);
    }
    
    size_t pos = normPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string dir = normPath.substr(0, pos);
        if (!directoryExists(dir)) createDirectory(dir);
    }
    
    std::string fullContent;
    for (size_t i = 0; i < content.size(); i++) {
        fullContent += content[i];
        if (i < content.size() - 1) fullContent += "\n";
    }
    
    std::wstring wpath = utf8ToWide(normPath);
    HANDLE hFile = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        std::cout << "  [FILE] FAILED - CreateFile error: " << GetLastError() << std::endl;
        return false;
    }
    
    DWORD bytesWritten;
    BOOL result = WriteFile(hFile, fullContent.c_str(), static_cast<DWORD>(fullContent.size()), &bytesWritten, NULL);
    CloseHandle(hFile);
    
    if (result && bytesWritten == fullContent.size()) {
        std::cout << "  [FILE] SUCCESS - wrote " << bytesWritten << " bytes" << std::endl;
        return true;
    }
    
    std::cout << "  [FILE] FAILED - write error" << std::endl;
    return false;
}

// ============================================================
// MAIN
// ============================================================

int main(int argc, char* argv[]) {
    setupEnvironment();
    
    std::cout << "\n";
    std::cout << "============================================================\n";
    std::cout << "                 D E P L O Y E R   v7.0                      \n";
    std::cout << "   (DPL v4.0: Regex Parser, PATCH support)                  \n";
    std::cout << "   (Backup system, Log protocol, Syntax validation)         \n";
    std::cout << "   (Search modes: EXACT, IGNORE_WS, FUZZY)                   \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "Current directory: " << getCurrentDir() << "\n";
    std::cout << "Code page: " << GetConsoleOutputCP() << "\n";
    std::cout << "Locale: " << getCurrentLocale() << "\n\n";
    
    if (argc < 2) {
        std::cout << "Usage: deployer.exe <script_file> [--debug] [--strict]\n";
        std::cout << "Example: deployer.exe example.dpl\n\n";
        return 0;
    }
    
    std::string scriptFile = argv[1];
    bool debugMode = false;
    bool strictMode = false;
    
    for (int i = 2; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--debug") debugMode = true;
        if (arg == "--strict") strictMode = true;
    }
    
    std::cout << "Script file: " << scriptFile << "\n";
    std::cout << "Debug mode: " << (debugMode ? "ON" : "OFF") << "\n";
    std::cout << "Strict mode: " << (strictMode ? "ON" : "OFF") << "\n\n";
    
    std::vector<std::string> lines = readScriptLines(scriptFile, debugMode);
    if (lines.empty()) {
        std::cout << "ERROR: Cannot open file " << scriptFile << std::endl;
        return 1;
    }
    
    std::cout << "Read " << lines.size() << " lines from script\n\n";
    
    std::string sessionTimestamp;
    for (const auto& l : lines) {
        if (l.empty()) continue;
        ParsedCommand cmd = parseCommandLine(l, debugMode);
        if (cmd.valid && !cmd.isClosing && (cmd.type == "DIR" || cmd.type == "FILE" || cmd.type == "PATCH")) {
            sessionTimestamp = cmd.timestamp;
            if (debugMode) std::cout << "  [DEBUG] Session timestamp: " << sessionTimestamp << std::endl;
            break;
        }
    }
    
    if (sessionTimestamp.empty()) {
        std::cout << "ERROR: No valid timestamp markers found!" << std::endl;
        std::cout << "Expected format: <@DIR@ YYYYMMDDHHMMSS path>, <@FILE@ YYYYMMDDHHMMSS path>, or <@PATCH@ YYYYMMDDHHMMSS path>" << std::endl;
        return 1;
    }
    
    std::cout << "Session timestamp: " << sessionTimestamp << std::endl;
    std::cout << "Processing only commands with this timestamp\n\n";
    
    if (!validateTagPairing(lines, sessionTimestamp, debugMode)) {
        std::cout << "ERROR: Script validation failed. Aborting deployment.\n";
        std::cout << "Please fix the errors above and try again.\n";
        return 1;
    }
    
    std::string logFilePath = "backup/" + sessionTimestamp + "/deploy.log";
    size_t logPos = logFilePath.find_last_of("/\\");
    if (logPos != std::string::npos) {
        std::string logDir = logFilePath.substr(0, logPos);
        createDirectory(logDir);
    }
    
    std::ofstream logFile(logFilePath);
    if (logFile.is_open()) {
        logFile << "=== DEPLOYMENT SESSION: " << sessionTimestamp << " ===\n";
        logFile << "Working directory: " << getCurrentDir() << "\n";
        logFile << "Script: " << scriptFile << "\n\n";
        logFile.close();
    }
    
    std::set<std::string> backedUpFiles;
    
    std::vector<Command> commands;
    std::vector<PatchInfo> patches;
    ParserState state = ParserState::IDLE;
    
    std::string currentFilePath, currentFileTimestamp;
    std::vector<std::string> currentFileContent;
    
    PatchCommand currentPatch;
    std::string currentPatchTimestamp;
    std::string currentSearchText, currentReplaceText, currentOccurrenceSpec;
    SearchMode currentMode = SearchMode::EXACT;
    float currentFuzzyThreshold = 0.5f;
    bool inSearch = false;
    bool inReplace = false;
    
    for (const auto& line : lines) {
        ParsedCommand cmd = parseCommandLine(line, debugMode);
        
        if (debugMode && state != ParserState::IDLE) {
            std::cout << "  [DEBUG] State=" << int(state) << " | Line: " << line << std::endl;
        }
        
        switch (state) {
            case ParserState::IDLE:
                if (cmd.valid && cmd.timestamp == sessionTimestamp && !cmd.isClosing) {
                    if (cmd.type == "DIR") {
                        commands.push_back({"DIR", cmd.path, {}, cmd.timestamp});
                        if (debugMode) std::cout << "  [DIR] " << cmd.path << std::endl;
                    } else if (cmd.type == "FILE") {
                        currentFilePath = cmd.path;
                        currentFileTimestamp = cmd.timestamp;
                        currentFileContent.clear();
                        state = ParserState::IN_FILE;
                        if (debugMode) std::cout << "  [FILE START] " << cmd.path << std::endl;
                    } else if (cmd.type == "PATCH") {
                        currentPatch.path = cmd.path;
                        currentPatchTimestamp = cmd.timestamp;
                        currentSearchText.clear();
                        currentReplaceText.clear();
                        currentOccurrenceSpec.clear();
                        currentMode = SearchMode::EXACT;
                        currentFuzzyThreshold = 0.5f;
                        inSearch = false;
                        inReplace = false;
                        state = ParserState::IN_PATCH;
                        if (debugMode) std::cout << "  [PATCH START] " << cmd.path << std::endl;
                    }
                }
                break;
                
            case ParserState::IN_FILE:
                if (cmd.valid && cmd.isClosing && cmd.type == "ENDFILE" && cmd.timestamp == sessionTimestamp) {
                    if (cmd.timestamp != currentFileTimestamp) {
                        std::cout << "  [ERROR] ENDFILE timestamp mismatch! Expected: " 
                                  << currentFileTimestamp << ", got: " << cmd.timestamp << std::endl;
                        if (strictMode) return 1;
                    }
                    commands.push_back({"FILE", currentFilePath, currentFileContent, currentFileTimestamp});
                    state = ParserState::IDLE;
                    if (debugMode) std::cout << "  [FILE END] " << currentFilePath << std::endl;
                } else {
                    currentFileContent.push_back(line);
                }
                break;
                
            case ParserState::IN_PATCH:
                {
                    std::string trimmedLine = line;
                    while (!trimmedLine.empty() && (trimmedLine.front() == ' ' || trimmedLine.front() == '\t')) {
                        trimmedLine.erase(0, 1);
                    }
                    
                    if (cmd.valid && cmd.isClosing && cmd.type == "ENDPATCH" && cmd.timestamp == sessionTimestamp) {
                        if (cmd.timestamp != currentPatchTimestamp) {
                            std::cout << "  [ERROR] ENDPATCH timestamp mismatch! Expected: " 
                                      << currentPatchTimestamp << ", got: " << cmd.timestamp << std::endl;
                            if (strictMode) return 1;
                        }
                        currentPatch.searchText = currentSearchText;
                        currentPatch.occurrenceSpec = currentOccurrenceSpec;
                        currentPatch.replaceText = currentReplaceText;
                        currentPatch.mode = currentMode;
                        currentPatch.fuzzyThreshold = currentFuzzyThreshold;
                        patches.push_back({currentPatch.path, currentPatch, currentPatchTimestamp});
                        state = ParserState::IDLE;
                        if (debugMode) std::cout << "  [PATCH END] " << currentPatch.path << std::endl;
                    } 
                    else if (startsWith(trimmedLine, "SEARCH:")) {
                        currentSearchText.clear();
                        inSearch = true;
                        inReplace = false;
                        if (debugMode) std::cout << "  [PATCH] SEARCH block started" << std::endl;
                    }
                    else if (startsWith(trimmedLine, "OCCURRENCE:")) {
                        inSearch = false;
                        inReplace = false;
                        currentOccurrenceSpec = trimmedLine.substr(11);
                        while (!currentOccurrenceSpec.empty() && 
                               (currentOccurrenceSpec.front() == ' ' || currentOccurrenceSpec.front() == '\t')) {
                            currentOccurrenceSpec.erase(0, 1);
                        }
                        if (!isValidOccurrence(currentOccurrenceSpec)) {
                            std::cout << "  [WARNING] Invalid OCCURRENCE spec: " << currentOccurrenceSpec << std::endl;
                        }
                        if (debugMode) std::cout << "  [PATCH] OCCURRENCE: " << currentOccurrenceSpec << std::endl;
                    }
                    else if (startsWith(trimmedLine, "REPLACE:")) {
                        currentReplaceText.clear();
                        inSearch = false;
                        inReplace = true;
                        if (debugMode) std::cout << "  [PATCH] REPLACE block started" << std::endl;
                    }
                    else if (startsWith(trimmedLine, "MODE:")) {
                        inSearch = false;
                        inReplace = false;
                        std::string value = trimmedLine.substr(5);
                        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
                            value.erase(0, 1);
                        }
                        if (value == "EXACT") currentMode = SearchMode::EXACT;
                        else if (value == "IGNORE_WS") currentMode = SearchMode::IGNORE_WS;
                        else if (value == "FUZZY") currentMode = SearchMode::FUZZY;
                        if (debugMode) std::cout << "  [PATCH] MODE: " << value << std::endl;
                    }
                    else if (startsWith(trimmedLine, "FUZZY_THRESHOLD:")) {
                        inSearch = false;
                        inReplace = false;
                        std::string value = trimmedLine.substr(16);
                        currentFuzzyThreshold = std::stof(value);
                        if (currentFuzzyThreshold < 0.0f) currentFuzzyThreshold = 0.0f;
                        if (currentFuzzyThreshold > 1.0f) currentFuzzyThreshold = 1.0f;
                        if (debugMode) std::cout << "  [PATCH] FUZZY_THRESHOLD: " << currentFuzzyThreshold << std::endl;
                    }
                    else if (inSearch) {
                        if (!currentSearchText.empty()) currentSearchText += "\n";
                        currentSearchText += line;
                    }
                    else if (inReplace) {
                        if (!currentReplaceText.empty()) currentReplaceText += "\n";
                        currentReplaceText += line;
                    }
                }
                break;
        }
    }
    
    if (state == ParserState::IN_FILE) {
        std::cout << "  [WARNING] Unclosed FILE block: " << currentFilePath << std::endl;
        commands.push_back({"FILE", currentFilePath, currentFileContent, currentFileTimestamp});
    }
    if (state == ParserState::IN_PATCH) {
        std::cout << "  [WARNING] Unclosed PATCH block: " << currentPatch.path << std::endl;
        currentPatch.searchText = currentSearchText;
        currentPatch.occurrenceSpec = currentOccurrenceSpec;
        currentPatch.replaceText = currentReplaceText;
        currentPatch.mode = currentMode;
        currentPatch.fuzzyThreshold = currentFuzzyThreshold;
        patches.push_back({currentPatch.path, currentPatch, currentPatchTimestamp});
    }
    
    std::cout << "Commands found: " << commands.size() << " (DIR/FILE)" << std::endl;
    std::cout << "Patches found: " << patches.size() << " (PATCH)" << std::endl;
    std::cout << "\n============================================================\n";
    std::cout << "                 EXECUTING COMMANDS                         \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "--- STEP 1: Creating directories ---\n" << std::endl;
    int dirCount = 0, fileCount = 0, patchCount = 0;
    std::vector<std::string> createdDirs, createdFiles, failedDirs, failedFiles, failedPatches;
    
    for (const auto& cmd : commands) {
        if (cmd.type == "DIR") {
            if (createDirectory(cmd.path)) {
                dirCount++;
                createdDirs.push_back(cmd.path);
            } else {
                failedDirs.push_back(cmd.path);
            }
        }
    }
    
    std::cout << "\n--- STEP 2: Creating files ---\n" << std::endl;
    for (const auto& cmd : commands) {
        if (cmd.type == "FILE") {
            if (createFile(cmd.path, cmd.content, sessionTimestamp, backedUpFiles)) {
                fileCount++;
                createdFiles.push_back(cmd.path);
            } else {
                failedFiles.push_back(cmd.path);
                if (strictMode) goto summary;
            }
        }
    }
    
    std::cout << "\n--- STEP 3: Applying patches ---\n" << std::endl;
    for (const auto& p : patches) {
        std::cout << "  [PATCH] Processing: " << p.path << std::endl;
        if (applyPatch(p.path, p.patch, sessionTimestamp, backedUpFiles, strictMode, debugMode)) {
            patchCount++;
        } else {
            failedPatches.push_back(p.path);
            if (strictMode) goto summary;
        }
    }
    
summary:
    std::cout << "\n============================================================\n";
    std::cout << "                    SUMMARY REPORT                          \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "STATISTICS:\n";
    std::cout << "  Directories: " << dirCount << " created, " << failedDirs.size() << " failed\n";
    std::cout << "  Files:       " << fileCount << " created, " << failedFiles.size() << " failed\n";
    std::cout << "  Patches:     " << patchCount << " applied, " << failedPatches.size() << " failed\n";
    
    if (!backedUpFiles.empty()) {
        std::cout << "  Backups:     " << backedUpFiles.size() << " files saved to backup/" << sessionTimestamp << "/\n";
    }
    std::cout << "\n";
    
    if (!createdDirs.empty()) {
        std::cout << "CREATED DIRECTORIES (" << createdDirs.size() << "):\n";
        for (const auto& dir : createdDirs) std::cout << "  - " << dir << "\n";
        std::cout << "\n";
    }
    
    if (!createdFiles.empty()) {
        std::cout << "CREATED FILES (" << createdFiles.size() << "):\n";
        for (const auto& file : createdFiles) std::cout << "  - " << file << "\n";
        std::cout << "\n";
    }
    
    if (!failedDirs.empty()) {
        std::cout << "FAILED DIRECTORIES (" << failedDirs.size() << "):\n";
        for (const auto& dir : failedDirs) std::cout << "  - " << dir << "\n";
        std::cout << "\n";
    }
    
    if (!failedFiles.empty()) {
        std::cout << "FAILED FILES (" << failedFiles.size() << "):\n";
        for (const auto& file : failedFiles) std::cout << "  - " << file << "\n";
        std::cout << "\n";
    }
    
    if (!failedPatches.empty()) {
        std::cout << "FAILED PATCHES (" << failedPatches.size() << "):\n";
        for (const auto& patch : failedPatches) std::cout << "  - " << patch << "\n";
        std::cout << "\n";
    }
    
    if (!backedUpFiles.empty()) {
        std::cout << "BACKUP LOCATION: backup/" << sessionTimestamp << "/\n";
        std::cout << "LOG FILE: backup/" << sessionTimestamp << "/deploy.log\n";
        std::cout << "To restore: copy files from backup folder to original locations\n\n";
    }
    
    bool allSuccess = failedDirs.empty() && failedFiles.empty() && failedPatches.empty();
    if (dirCount > 0 || fileCount > 0 || patchCount > 0) {
        std::cout << "DEPLOYMENT COMPLETED: " << (allSuccess ? "SUCCESS" : "PARTIAL") << "\n";
    } else {
        std::cout << "DEPLOYMENT COMPLETED: NOTHING WAS CREATED\n";
    }
    
    return failedPatches.empty() ? 0 : 1;
}