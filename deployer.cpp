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

// Нормализация пути
std::string normalizePath(const std::string& path) {
    std::string result = path;
    std::replace(result.begin(), result.end(), '\\', '/');
    while (result.find("../") == 0) result = result.substr(3);
    if (result.find("./") == 0) result = result.substr(2);
    return result;
}

// Настройка консоли для UTF-8
void setupConsole() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#ifdef _WIN32
    if (setlocale(LC_ALL, ".UTF-8") == nullptr) setlocale(LC_ALL, "");
#else
    setlocale(LC_ALL, "ru_RU.UTF-8");
#endif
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
        std::wstring wcurrent = utf8ToWide(currentPath);
        if (!directoryExists(currentPath)) {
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

// Проверка начала строки
bool startsWith(const std::string& str, const std::string& prefix) {
    if (str.length() < prefix.length()) return false;
    return str.substr(0, prefix.length()) == prefix;
}

// Регулярное выражение для разбора команд (ОДИН РАЗ глобально)
// Форматы:
//   <@DIR@ 20260427160911 path
//   <@DIR@20260427160911 path
//   <@FILE@ 20260427160911 path
//   <@FILE@20260427160911 path
static std::regex commandRegex(
    "^<@(DIR|FILE)@\\s*(\\d{14})\\s+(.*)$",
    std::regex::ECMAScript
);

// Структура для хранения разобранной команды
struct ParsedCommand {
    std::string type;      // "DIR" или "FILE"
    std::string timestamp; // 14 цифр
    std::string path;      // путь к файлу/папке
    bool valid;            // успешно ли разобрано
};

// Разбор строки команды с помощью регулярного выражения
ParsedCommand parseCommandLine(const std::string& line) {
    ParsedCommand result;
    result.valid = false;
    
    std::smatch match;
    if (std::regex_match(line, match, commandRegex)) {
        if (match.size() >= 4) {
            result.type = match[1].str();      // "DIR" или "FILE"
            result.timestamp = match[2].str(); // 14 цифр
            result.path = match[3].str();      // путь
            result.valid = true;
            
            // Нормализуем путь (убираем лишние пробелы в конце)
            size_t end = result.path.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                result.path = result.path.substr(0, end + 1);
            }
        }
    }
    
    return result;
}

bool createFile(const std::string& path, const std::vector<std::string>& content) {
    std::string normPath = normalizePath(path);
    if (normPath.empty()) return false;
    
    std::cout << "  [FILE] Creating: " << normPath << std::endl;
    
    size_t pos = normPath.find_last_of("/\\");
    if (pos != std::string::npos) {
        std::string dir = normPath.substr(0, pos);
        if (!directoryExists(dir)) createDirectory(dir);
    }
    
    std::wstring wpath = utf8ToWide(normPath);
    HANDLE hFile = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        std::cout << "  [FILE] FAILED - CreateFile error" << std::endl;
        return false;
    }
    
    std::string fullContent;
    for (size_t i = 0; i < content.size(); i++) {
        fullContent += content[i];
        if (i < content.size() - 1) fullContent += "\n";
    }
    
    std::wstring wcontent = utf8ToWide(fullContent);
    DWORD bytesWritten;
    BOOL result = WriteFile(hFile, wcontent.c_str(), static_cast<DWORD>(wcontent.size() * sizeof(wchar_t)), &bytesWritten, NULL);
    CloseHandle(hFile);
    
    if (result && bytesWritten == wcontent.size() * sizeof(wchar_t)) {
        std::cout << "  [FILE] SUCCESS - wrote " << bytesWritten << " bytes" << std::endl;
        return true;
    }
    
    std::cout << "  [FILE] FAILED - write error" << std::endl;
    return false;
}

void showDirectoryContents(const std::string& dir, int depth = 0) {
    std::string indent(depth * 2, ' ');
    std::wstring searchPath = utf8ToWide(dir.empty() ? "*" : dir + "/*");
    
    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);
    
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::string name = wideToUtf8(findData.cFileName);
            if (name != "." && name != "..") {
                if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    std::cout << indent << "  [DIR]  " << name << "\n";
                    showDirectoryContents(dir.empty() ? name : dir + "/" + name, depth + 1);
                } else {
                    std::cout << indent << "  [FILE] " << name << " (" << findData.nFileSizeLow << " bytes)\n";
                }
            }
        } while (FindNextFileW(hFind, &findData));
        FindClose(hFind);
    }
}

int main(int argc, char* argv[]) {
    setupConsole();
    
    std::cout << "\n";
    std::cout << "============================================================\n";
    std::cout << "                 D E P L O Y E R   v4.2                      \n";
    std::cout << "             (Regex-based parsing)                          \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "Current directory: " << getCurrentDir() << "\n";
    std::cout << "Locale: " << setlocale(LC_ALL, NULL) << "\n\n";
    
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
    
    std::ifstream file(scriptFile, std::ios::binary);
    if (!file.is_open()) {
        std::cout << "ERROR: Cannot open file " << scriptFile << std::endl;
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::cin.get();
        return 1;
    }
    
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    file.close();
    
    std::cout << "Read " << lines.size() << " lines from script\n\n";
    
    // ШАГ 1: Находим метку времени из первой команды с помощью regex
    std::string sessionTimestamp;
    for (const auto& l : lines) {
        ParsedCommand cmd = parseCommandLine(l);
        if (cmd.valid) {
            sessionTimestamp = cmd.timestamp;
            if (debugMode) {
                std::cout << "Found first command: type=" << cmd.type 
                          << ", ts=" << cmd.timestamp 
                          << ", path=" << cmd.path << std::endl;
            }
            break;
        }
    }
    
    if (sessionTimestamp.empty()) {
        std::cout << "ERROR: No valid timestamp markers found in script!" << std::endl;
        std::cout << "Expected format: <@DIR@ YYYYMMDDHHMMSS path or <@FILE@ YYYYMMDDHHMMSS path" << std::endl;
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 1;
    }
    
    std::cout << "Session timestamp: " << sessionTimestamp << std::endl;
    std::cout << "Processing only commands with this timestamp\n\n";
    
    // ШАГ 2: Собираем команды только с этой меткой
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
        
        if (debugMode && !line.empty()) {
            std::cout << "\nLine " << i+1 << ": \"" << line << "\"" << std::endl;
        }
        
        if (line.empty()) {
            if (inFile) currentFileContent.push_back("");
            continue;
        }
        
        // Пробуем разобрать как команду
        ParsedCommand cmd = parseCommandLine(line);
        
        if (cmd.valid && cmd.timestamp == sessionTimestamp) {
            // Если были внутри файла - закрываем его
            if (inFile && !currentFilePath.empty()) {
                commands.push_back({"FILE", currentFilePath, currentFileContent});
                currentFileContent.clear();
                inFile = false;
                if (debugMode) std::cout << "  [FILE END] " << currentFilePath << std::endl;
                currentFilePath.clear();
            }
            
            if (cmd.type == "DIR") {
                commands.push_back({"DIR", cmd.path, {}});
                if (debugMode) std::cout << "  [DIR] " << cmd.path << std::endl;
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
                if (debugMode) std::cout << "  [FILE END] " << currentFilePath << std::endl;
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
    
    // ШАГ 3: Выполняем команды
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