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
#include <regex>

// Константы
const size_t MAX_DIRECTORY_DEPTH = 100;

// Нормализация пути с защитой от path traversal
std::string normalizePath(const std::string& path) {
    std::string result = path;
    
    if (result.find("..") != std::string::npos) {
        std::cerr << "  [ERROR] '..' not allowed in paths: " << path << std::endl;
        return "";
    }
    
    std::replace(result.begin(), result.end(), '\\', '/');
    
    while (result.find("./") == 0) result = result.substr(2);
    while (result.find("../") == 0) result = result.substr(3);
    
    size_t pos;
    while ((pos = result.find("//")) != std::string::npos) {
        result.erase(pos, 1);
    }
    
    return result;
}

// Настройка консоли для UTF-8
void setupConsole() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    setlocale(LC_ALL, "Russian_Russia.65001");
}

// Конвертация UTF-8 ↔ wchar_t
std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, NULL, 0);
    if (len <= 0) return L"";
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
    while ((pos = normPath.find_first_of("/\\", pos + 1)) != std::string::npos) {
        currentPath = normPath.substr(0, pos);
        if (!directoryExists(currentPath)) {
            std::wstring wcurrent = utf8ToWide(currentPath);
            CreateDirectoryW(wcurrent.c_str(), NULL);
        }
    }
    
    std::wstring wpath = utf8ToWide(normPath);
    if (CreateDirectoryW(wpath.c_str(), NULL)) {
        std::cout << "  [DIR] OK - created" << std::endl;
        return true;
    }
    
    DWORD error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS) {
        std::cout << "  [DIR] OK - already exists" << std::endl;
        return true;
    }
    
    std::cout << "  [DIR] FAILED - error: " << error << std::endl;
    return false;
}

bool startsWith(const std::string& str, const std::string& prefix) {
    if (str.length() < prefix.length()) return false;
    return str.substr(0, prefix.length()) == prefix;
}

static const std::regex commandRegex(
    "^<@(DIR|FILE)@\\s*(\\d{14})\\s+(.*)$",
    std::regex::ECMAScript
);

struct ParsedCommand {
    std::string type;
    std::string timestamp;
    std::string path;
    bool valid;
};

ParsedCommand parseCommandLine(const std::string& line) {
    ParsedCommand result;
    result.valid = false;
    
    std::string trimmed = line;
    size_t start = trimmed.find_first_not_of(" \t\r\n");
    if (start != std::string::npos) {
        trimmed = trimmed.substr(start);
    } else {
        return result;
    }
    
    std::smatch match;
    if (std::regex_match(trimmed, match, commandRegex)) {
        if (match.size() >= 4) {
            result.type = match[1].str();
            result.timestamp = match[2].str();
            result.path = match[3].str();
            result.valid = true;
            
            size_t end = result.path.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                result.path = result.path.substr(0, end + 1);
            }
        }
    }
    
    return result;
}

// Определение кодировки файла
enum class FileEncoding {
    UTF8,
    UTF16LE,
    UTF16BE,
    ASCII
};

// Определение кодировки по BOM
FileEncoding detectEncoding(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        return FileEncoding::ASCII;
    }
    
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
    if (!file.is_open()) {
        return {};
    }
    
    // Пропускаем BOM
    file.seekg(2); // Пропускаем FF FE
    
    // Читаем весь файл как wchar_t
    std::vector<char> buffer((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    
    size_t wcharCount = buffer.size() / sizeof(wchar_t);
    std::wstring wstr(wcharCount, L'\0');
    memcpy(&wstr[0], buffer.data(), buffer.size());
    
    // Конвертируем в UTF-8 строки
    std::vector<std::string> lines;
    std::wstring currentLine;
    
    for (wchar_t ch : wstr) {
        if (ch == L'\n') {
            // Конвертируем wide line в UTF-8
            std::string utf8Line = wideToUtf8(currentLine);
            // Удаляем \r если есть
            if (!utf8Line.empty() && utf8Line.back() == '\r') {
                utf8Line.pop_back();
            }
            lines.push_back(utf8Line);
            currentLine.clear();
        } else if (ch != L'\r') {
            currentLine += ch;
        }
    }
    
    // Добавляем последнюю строку если есть
    if (!currentLine.empty()) {
        std::string utf8Line = wideToUtf8(currentLine);
        if (!utf8Line.empty() && utf8Line.back() == '\r') {
            utf8Line.pop_back();
        }
        lines.push_back(utf8Line);
    }
    
    if (debug) {
        std::cout << "Read UTF-16LE file, " << lines.size() << " lines" << std::endl;
        std::cout << "First 5 lines:\n";
        for (size_t i = 0; i < std::min((size_t)5, lines.size()); i++) {
            std::string preview = lines[i];
            if (preview.length() > 80) preview = preview.substr(0, 80) + "...";
            std::cout << "  Line " << (i+1) << ": \"" << preview << "\"" << std::endl;
        }
    }
    
    return lines;
}

// Чтение UTF-8 файла
std::vector<std::string> readUtf8File(const std::string& filename, bool debug = false) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        return {};
    }
    
    // Проверка BOM
    char bom[3];
    file.read(bom, 3);
    bool hasBOM = (file.gcount() == 3 && 
                   (unsigned char)bom[0] == 0xEF &&
                   (unsigned char)bom[1] == 0xBB &&
                   (unsigned char)bom[2] == 0xBF);
    
    if (!hasBOM) {
        file.seekg(0);
    } else if (debug) {
        std::cout << "UTF-8 BOM detected and skipped" << std::endl;
    }
    
    // Чтение строк
    std::vector<std::string> lines;
    std::string line;
    bool isFirstLine = true;
    
    while (std::getline(file, line)) {
        if (isFirstLine && hasBOM && line.length() >= 3) {
            if ((unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB &&
                (unsigned char)line[2] == 0xBF) {
                line = line.substr(3);
                if (debug) std::cout << "Removed BOM from first line" << std::endl;
            }
        }
        isFirstLine = false;
        
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        
        lines.push_back(line);
    }
    
    file.close();
    
    if (debug) {
        std::cout << "Read UTF-8 file, " << lines.size() << " lines" << std::endl;
        std::cout << "First 5 lines:\n";
        for (size_t i = 0; i < std::min((size_t)5, lines.size()); i++) {
            std::string preview = lines[i];
            if (preview.length() > 80) preview = preview.substr(0, 80) + "...";
            std::cout << "  Line " << (i+1) << ": \"" << preview << "\"" << std::endl;
        }
    }
    
    return lines;
}

// Универсальное чтение файла с автоматическим определением кодировки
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
            // UTF-16BE пока не поддерживаем, но можно добавить при необходимости
            std::cout << "ERROR: UTF-16BE encoding is not supported yet" << std::endl;
            return {};
        case FileEncoding::UTF8:
        case FileEncoding::ASCII:
        default:
            return readUtf8File(filename, debug);
    }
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
    
    std::wstring wpath = utf8ToWide(normPath);
    HANDLE hFile = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        std::cout << "  [FILE] FAILED - CreateFile error: " << GetLastError() << std::endl;
        return false;
    }
    
    std::string fullContent;
    for (size_t i = 0; i < content.size(); i++) {
        fullContent += content[i];
        if (i < content.size() - 1) {
            fullContent += "\n";
        }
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

void showDirectoryContents(const std::string& rootDir, int maxDepth = MAX_DIRECTORY_DEPTH) {
    struct DirEntry {
        std::string path;
        int depth;
    };
    
    std::vector<DirEntry> stack;
    stack.push_back({rootDir, 0});
    
    while (!stack.empty()) {
        DirEntry current = stack.back();
        stack.pop_back();
        
        if (current.depth > maxDepth) {
            std::cout << std::string(current.depth * 2, ' ') << "  [MAX DEPTH REACHED]\n";
            continue;
        }
        
        std::string indent(current.depth * 2, ' ');
        std::string searchPath = current.path.empty() ? "*" : current.path + "/*";
        std::wstring wsearchPath = utf8ToWide(searchPath);
        
        WIN32_FIND_DATAW findData;
        HANDLE hFind = FindFirstFileW(wsearchPath.c_str(), &findData);
        
        if (hFind != INVALID_HANDLE_VALUE) {
            std::vector<std::pair<std::string, std::string>> directories;
            
            do {
                std::string name = wideToUtf8(findData.cFileName);
                if (name != "." && name != "..") {
                    if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        std::cout << indent << "  [DIR]  " << name << "\n";
                        std::string fullPath = current.path.empty() ? name : current.path + "/" + name;
                        directories.push_back({name, fullPath});
                    } else {
                        std::cout << indent << "  [FILE] " << name 
                                 << " (" << findData.nFileSizeLow << " bytes)\n";
                    }
                }
            } while (FindNextFileW(hFind, &findData));
            FindClose(hFind);
            
            for (auto it = directories.rbegin(); it != directories.rend(); ++it) {
                stack.push_back({it->second, current.depth + 1});
            }
        }
    }
}

int main(int argc, char* argv[]) {
    // Настройка консоли
    setupConsole();
    
    std::cout << "\n";
    std::cout << "============================================================\n";
    std::cout << "                 D E P L O Y E R   v4.7                      \n";
    std::cout << "           (Added UTF-16 support)                           \n";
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
    int firstCommandLine = -1;
    
    for (size_t i = 0; i < lines.size(); i++) {
        const std::string& l = lines[i];
        if (l.empty()) continue;
        
        ParsedCommand cmd = parseCommandLine(l);
        if (cmd.valid) {
            sessionTimestamp = cmd.timestamp;
            firstCommandLine = i + 1;
            if (debugMode) {
                std::cout << "Found first command at line " << firstCommandLine 
                          << ": type=" << cmd.type 
                          << ", ts=" << cmd.timestamp 
                          << ", path=" << cmd.path << std::endl;
            }
            break;
        }
    }
    
    if (sessionTimestamp.empty()) {
        std::cout << "ERROR: No valid timestamp markers found in script!" << std::endl;
        std::cout << "Expected format: <@DIR@ YYYYMMDDHHMMSS path or <@FILE@ YYYYMMDDHHMMSS path" << std::endl;
        
        // Вывод первой непустой строки для диагностики
        std::cout << "\nDiagnostic info:" << std::endl;
        for (const auto& l : lines) {
            if (!l.empty()) {
                std::cout << "First non-empty line: \"" << l << "\"" << std::endl;
                break;
            }
        }
        
        std::cout << "\nPress Enter to exit...";
        std::cin.get();
        return 1;
    }
    
    std::cout << "Session timestamp: " << sessionTimestamp << std::endl;
    std::cout << "Processing only commands with this timestamp\n\n";
    
    struct Command {
        std::string type;
        std::string path;
        std::vector<std::string> content;
    };
    std::vector<Command> commands;
    
    bool inFile = false;
    std::string currentFilePath;
    std::vector<std::string> currentFileContent;
    
    for (size_t i = 0; i < lines.size(); i++) {
        std::string line = lines[i];
        
        if (line.empty() && !inFile) {
            continue;
        }
        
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
        }
        else if (startsWith(line, "<@END@>")) {
            if (inFile && !currentFilePath.empty()) {
                commands.push_back({"FILE", currentFilePath, currentFileContent});
                if (debugMode) std::cout << "  [FILE END via END tag] " << currentFilePath << std::endl;
                currentFileContent.clear();
                inFile = false;
                currentFilePath.clear();
            }
        }
        else if (inFile) {
            currentFileContent.push_back(line);
        }
    }
    
    if (inFile && !currentFilePath.empty()) {
        commands.push_back({"FILE", currentFilePath, currentFileContent});
    }
    
    std::cout << "Commands found: " << commands.size() << std::endl;
    
    int dirCount = 0, fileCount = 0;
    for (const auto& cmd : commands) {
        if (cmd.type == "DIR") {
            if (createDirectory(cmd.path)) dirCount++;
        } else if (cmd.type == "FILE") {
            if (createFile(cmd.path, cmd.content)) fileCount++;
        }
    }
    
    std::cout << "\n----------------------------------------\n";
    std::cout << "\nFINAL RESULTS:\n";
    std::cout << "  Directories created: " << dirCount << "\n";
    std::cout << "  Files created: " << fileCount << "\n";
    
    std::cout << "\nComplete directory structure:\n";
    std::cout << "----------------------------------------\n";
    showDirectoryContents("");
    std::cout << "----------------------------------------\n";
    
    std::cout << "\nPress Enter to exit...";
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::cin.get();
    
    return 0;
}