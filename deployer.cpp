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

// Константы
const size_t MAX_DIRECTORY_DEPTH = 1000;
const std::string FORBIDDEN_PATH_CHARS = "<>:\"|?*";

// Определение кодировки
enum class FileEncoding {
    UTF8,
    UTF16LE,
    UTF16BE,
    ASCII
};

// Настройка консоли
void setupConsole() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    // Не используем setlocale, чтобы не конфликтовать с C++ streams
}

// Конвертация UTF-8 ↔ wchar_t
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

// Определение кодировки по BOM
FileEncoding detectEncoding(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return FileEncoding::ASCII;
    
    unsigned char bom[3] = {0};
    file.read(reinterpret_cast<char*>(bom), 3);
    file.close();
    
    if (bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF) {
        return FileEncoding::UTF8;
    } else if (bom[0] == 0xFF && bom[1] == 0xFE) {
        return FileEncoding::UTF16LE;
    } else if (bom[0] == 0xFE && bom[1] == 0xFF) {
        return FileEncoding::UTF16BE;
    }
    
    return FileEncoding::ASCII;
}

// Чтение UTF-16LE файла
std::vector<std::string> readUtf16LeFile(const std::string& filename, bool debug = false) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return {};
    
    // Пропускаем BOM (FF FE)
    file.seekg(2);
    
    // Читаем весь файл
    std::vector<char> buffer((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    
    // Проверяем, что размер кратен 2 (UTF-16 символы)
    if (buffer.size() % sizeof(wchar_t) != 0) {
        if (debug) std::cout << "Warning: UTF-16 file has odd size, truncating" << std::endl;
        buffer.resize(buffer.size() - (buffer.size() % sizeof(wchar_t)));
    }
    
    if (buffer.empty()) return {};
    
    // Конвертируем в wstring
    size_t wcharCount = buffer.size() / sizeof(wchar_t);
    std::wstring wstr(wcharCount, L'\0');
    memcpy(&wstr[0], buffer.data(), buffer.size());
    
    // Разбиваем на строки и конвертируем в UTF-8
    std::vector<std::string> lines;
    std::wstring currentLine;
    
    for (wchar_t ch : wstr) {
        if (ch == L'\n') {
            std::string utf8Line = wideToUtf8(currentLine);
            if (!utf8Line.empty() && utf8Line.back() == '\r') {
                utf8Line.pop_back();
            }
            lines.push_back(utf8Line);
            currentLine.clear();
        } else if (ch != L'\r') {
            currentLine += ch;
        }
    }
    
    if (!currentLine.empty()) {
        std::string utf8Line = wideToUtf8(currentLine);
        if (!utf8Line.empty() && utf8Line.back() == '\r') {
            utf8Line.pop_back();
        }
        lines.push_back(utf8Line);
    }
    
    if (debug) std::cout << "Read UTF-16LE file, " << lines.size() << " lines" << std::endl;
    return lines;
}

// Чтение UTF-8 файла с автоматическим пропуском BOM
std::vector<std::string> readUtf8File(const std::string& filename, bool debug = false) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) return {};
    
    // Проверка BOM
    unsigned char bom[3] = {0};
    file.read(reinterpret_cast<char*>(bom), 3);
    bool hasBOM = (file.gcount() == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF);
    
    if (!hasBOM) {
        file.clear();
        file.seekg(0);
    } else if (debug) {
        std::cout << "UTF-8 BOM detected and skipped" << std::endl;
    }
    
    // Чтение строк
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

// Универсальное чтение файла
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
        case FileEncoding::UTF16LE:
            return readUtf16LeFile(filename, debug);
        case FileEncoding::UTF16BE:
            std::cout << "ERROR: UTF-16BE not supported, please convert to UTF-8" << std::endl;
            return {};
        case FileEncoding::UTF8:
        case FileEncoding::ASCII:
        default:
            return readUtf8File(filename, debug);
    }
}

// Нормализация строки: убирает пробелы внутри маркеров <@ ... @>
std::string normalizeMarkers(const std::string& line) {
    std::string result;
    bool inMarker = false;
    
    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];
        
        if (c == '<') {
            inMarker = true;
            result += c;
        } else if (c == '>' && inMarker) {
            result += c;
            inMarker = false;
        } else if (inMarker && c == ' ') {
            // Пропускаем пробелы внутри маркера
            continue;
        } else {
            result += c;
        }
    }
    
    return result;
}

// Нормализация пути
std::string normalizePath(const std::string& path) {
    std::string result = path;
    
    // Удаляем ведущий слеш в начале пути
    while (!result.empty() && (result.front() == '/' || result.front() == '\\')) {
        result.erase(0, 1);
    }
    
    if (result.find_first_of(FORBIDDEN_PATH_CHARS) != std::string::npos) {
        std::cerr << "  [ERROR] Forbidden character in path: " << path << std::endl;
        return "";
    }
    
    if (result.find("..") != std::string::npos) {
        if (result.find("%2e") != std::string::npos || result.find("%2E") != std::string::npos) {
            std::cerr << "  [ERROR] Encoded path traversal: " << path << std::endl;
            return "";
        }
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
    
    // Проверка на слишком длинный путь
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
    
    // Безопасное создание иерархии директорий
    size_t pos = 0;
    std::string currentPath;
    bool success = true;
    
    while (pos < normPath.length()) {
        pos = normPath.find_first_of("/\\", pos);
        if (pos == std::string::npos) {
            currentPath = normPath;
        } else {
            currentPath = normPath.substr(0, pos);
            pos++; // Переходим к следующему символу после разделителя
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

// Парсинг командной строки (с очисткой маркеров от пробелов)
struct ParsedCommand {
    std::string type;
    std::string timestamp;
    std::string path;
    bool valid;
};

ParsedCommand parseCommandLine(const std::string& line) {
    ParsedCommand result;
    result.valid = false;
    
    // Очищаем маркеры от случайных пробелов
    std::string cleaned = normalizeMarkers(line);
    
    // Пропускаем возможный BOM
    size_t start = 0;
    if (cleaned.size() >= 3 && 
        static_cast<unsigned char>(cleaned[0]) == 0xEF &&
        static_cast<unsigned char>(cleaned[1]) == 0xBB &&
        static_cast<unsigned char>(cleaned[2]) == 0xBF) {
        start = 3;
    }
    
    // Пропускаем ведущие пробелы
    while (start < cleaned.size() && (cleaned[start] == ' ' || cleaned[start] == '\t')) {
        start++;
    }
    
    if (start >= cleaned.size() || cleaned[start] != '<') {
        return result;
    }
    
    const std::string l = cleaned.substr(start);
    
    // Определяем тип команды
    if (l.size() >= 6 && l.substr(0, 6) == "<@DIR@") {
        result.type = "DIR";
    } else if (l.size() >= 7 && l.substr(0, 7) == "<@FILE@") {
        result.type = "FILE";
    } else {
        return result;
    }
    
    size_t pos = (result.type == "DIR") ? 6 : 7;
    
    // Пропускаем пробелы после маркера
    while (pos < l.size() && (l[pos] == ' ' || l[pos] == '\t')) {
        pos++;
    }
    
    // Извлекаем timestamp
    if (pos + 14 > l.size()) return result;
    std::string ts = l.substr(pos, 14);
    for (char c : ts) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return result;
    }
    result.timestamp = ts;
    pos += 14;
    
    // Пропускаем пробелы перед путём
    while (pos < l.size() && (l[pos] == ' ' || l[pos] == '\t')) {
        pos++;
    }
    
    // Путь — всё до конца строки
    if (pos < l.size()) {
        result.path = l.substr(pos);
        while (!result.path.empty() && 
               (result.path.back() == ' ' || result.path.back() == '\t' || result.path.back() == '\r')) {
            result.path.pop_back();
        }
        result.valid = true;
    }
    
    return result;
}

bool startsWith(const std::string& str, const std::string& prefix) {
    if (str.length() < prefix.length()) return false;
    return str.substr(0, prefix.length()) == prefix;
}

bool createFile(const std::string& path, const std::vector<std::string>& content) {
    std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;
    
    std::cout << "  [FILE] Creating: " << normPath << std::endl;
    
    size_t pos = normPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string dir = normPath.substr(0, pos);
        if (!directoryExists(dir)) {
            createDirectory(dir);
        }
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

int main(int argc, char* argv[]) {
    setupConsole();
    
    std::cout << "\n";
    std::cout << "============================================================\n";
    std::cout << "                 D E P L O Y E R   v5.2                      \n";
    std::cout << "      (UTF-8/UTF-16 support, BOM-proof, smart parser)       \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "Current directory: " << getCurrentDir() << "\n";
    std::cout << "Code page: " << GetConsoleOutputCP() << "\n\n";
    
    if (argc < 2) {
        std::cout << "Usage: deployer.exe <script_file>\n";
        std::cout << "Example: deployer.exe example.dpl\n\n";
        std::cout << "Press Enter to exit...";
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::cin.get();
        return 0;
    }
    
    std::string scriptFile = argv[1];
    bool debugMode = (argc >= 3 && std::string(argv[2]) == "--debug");
    
    std::cout << "Script file: " << scriptFile << "\n";
    std::cout << "Debug mode: " << (debugMode ? "ON" : "OFF") << "\n\n";
    
    std::vector<std::string> lines = readScriptLines(scriptFile, debugMode);
    if (lines.empty()) {
        std::cout << "ERROR: Cannot open file " << scriptFile << " or file is empty" << std::endl;
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 1;
    }
    
    std::cout << "Read " << lines.size() << " lines from script\n\n";
    
    // Поиск первой команды
    std::string sessionTimestamp;
    for (const auto& l : lines) {
        if (l.empty()) continue;
        ParsedCommand cmd = parseCommandLine(l);
        if (cmd.valid) {
            sessionTimestamp = cmd.timestamp;
            break;
        }
    }
    
    if (sessionTimestamp.empty()) {
        std::cout << "ERROR: No valid timestamp markers found in script!" << std::endl;
        std::cout << "Expected format: <@DIR@ YYYYMMDDHHMMSS path or <@FILE@ YYYYMMDDHHMMSS path" << std::endl;
        std::cout << "\nDiagnostic info (first 5 non-empty lines):" << std::endl;
        int shown = 0;
        for (const auto& l : lines) {
            if (!l.empty() && shown < 5) {
                std::string preview = l;
                if (preview.size() > 80) preview = preview.substr(0, 80) + "...";
                std::cout << "  Line: \"" << preview << "\"" << std::endl;
                shown++;
            }
        }
        std::cout << "\nPress Enter to exit...";
        std::cin.get();
        return 1;
    }
    
    std::cout << "Session timestamp: " << sessionTimestamp << std::endl;
    std::cout << "Processing only commands with this timestamp\n\n";
    
    struct Command { std::string type; std::string path; std::vector<std::string> content; };
    std::vector<Command> commands;
    bool inFile = false;
    std::string currentFilePath;
    std::vector<std::string> currentFileContent;
    
    for (const auto& line : lines) {
        if (line.empty() && !inFile) continue;
        
        ParsedCommand cmd = parseCommandLine(line);
        
        if (cmd.valid && cmd.timestamp == sessionTimestamp) {
            if (inFile && !currentFilePath.empty()) {
                commands.push_back({"FILE", currentFilePath, currentFileContent});
                currentFileContent.clear();
                inFile = false;
                currentFilePath.clear();
            }
            
            if (cmd.type == "DIR") {
                commands.push_back({"DIR", cmd.path, {}});
                if (debugMode) std::cout << "  [DIR COMMAND] " << cmd.path << std::endl;
            } else if (cmd.type == "FILE") {
                currentFilePath = cmd.path;
                inFile = true;
                currentFileContent.clear();
                if (debugMode) std::cout << "  [FILE START] " << cmd.path << std::endl;
            }
        } else if (startsWith(line, "<@END@>") || startsWith(normalizeMarkers(line), "<@END@>")) {
            if (inFile && !currentFilePath.empty()) {
                commands.push_back({"FILE", currentFilePath, currentFileContent});
                if (debugMode) std::cout << "  [FILE END] " << currentFilePath << std::endl;
                currentFileContent.clear();
                inFile = false;
                currentFilePath.clear();
            }
        } else if (inFile) {
            currentFileContent.push_back(line);
        }
    }
    
    if (inFile && !currentFilePath.empty()) {
        commands.push_back({"FILE", currentFilePath, currentFileContent});
    }
    
    std::cout << "Commands found: " << commands.size() << std::endl;
    std::cout << "\n============================================================\n";
    std::cout << "                 EXECUTING COMMANDS                         \n";
    std::cout << "============================================================\n\n";
    
    int dirCount = 0, fileCount = 0;
    std::vector<std::string> createdDirs;
    std::vector<std::string> createdFiles;
    std::vector<std::string> failedDirs;
    std::vector<std::string> failedFiles;
    
    for (const auto& cmd : commands) {
        if (cmd.type == "DIR") {
            if (createDirectory(cmd.path)) {
                dirCount++;
                createdDirs.push_back(cmd.path);
            } else {
                failedDirs.push_back(cmd.path);
            }
        } else if (cmd.type == "FILE") {
            if (createFile(cmd.path, cmd.content)) {
                fileCount++;
                createdFiles.push_back(cmd.path);
            } else {
                failedFiles.push_back(cmd.path);
            }
        }
    }
    
    std::cout << "\n============================================================\n";
    std::cout << "                    SUMMARY REPORT                          \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "STATISTICS:\n";
    std::cout << "  Directories: " << dirCount << " created, " << failedDirs.size() << " failed\n";
    std::cout << "  Files:       " << fileCount << " created, " << failedFiles.size() << " failed\n\n";
    
    if (!createdDirs.empty()) {
        std::cout << "CREATED DIRECTORIES (" << createdDirs.size() << "):\n";
        for (const auto& dir : createdDirs) {
            std::cout << "  - " << dir << "\n";
        }
        std::cout << "\n";
    }
    
    if (!createdFiles.empty()) {
        std::cout << "CREATED FILES (" << createdFiles.size() << "):\n";
        for (const auto& file : createdFiles) {
            std::cout << "  - " << file << "\n";
        }
        std::cout << "\n";
    }
    
    if (!failedDirs.empty()) {
        std::cout << "FAILED DIRECTORIES (" << failedDirs.size() << "):\n";
        for (const auto& dir : failedDirs) {
            std::cout << "  - " << dir << "\n";
        }
        std::cout << "\n";
    }
    
    if (!failedFiles.empty()) {
        std::cout << "FAILED FILES (" << failedFiles.size() << "):\n";
        for (const auto& file : failedFiles) {
            std::cout << "  - " << file << "\n";
        }
        std::cout << "\n";
    }
    
    if (dirCount > 0 || fileCount > 0) {
        std::cout << "DEPLOYMENT COMPLETED: " << (failedDirs.empty() && failedFiles.empty() ? "SUCCESS" : "PARTIAL") << "\n";
    } else {
        std::cout << "DEPLOYMENT COMPLETED: NOTHING WAS CREATED\n";
    }
    
    std::cout << "\nPress Enter to exit...";
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::cin.get();
    
    return 0;
}