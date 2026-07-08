#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <set>
#include <ctime>
#include <sstream>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <locale>

#ifdef _WIN32
#include <windows.h>
#include <libloaderapi.h>
#else
#include <unistd.h>
#endif

#include <nlohmann/json.hpp>
#include "filescanner.hpp"

#define DPL_CREATOR_VERSION "5.1"

namespace fs = std::filesystem;
using json = nlohmann::json;

struct FileEntry {
    fs::path path;
    bool isDirectory;
};

// Функция получения временной метки
std::string getTimestamp() {
    time_t now = time(nullptr);
    struct tm* tm = localtime(&now);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y%m%d%H%M%S", tm);
    return std::string(buffer);
}

// Функция нормализации пути: \ -> /
std::string normalizePath(const std::string& path) {
    std::string result = path;
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

// Для сравнения путей без учёта регистра (только для поиска)
std::string normalizePathLower(const std::string& path) {
    std::string result = normalizePath(path);
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

class DPLCreator {
private:
    std::string executableName;
    fs::path outputPath;
    std::vector<FileEntry> entries;
    
    std::string outputFileName = "project.dpl";
    bool includeHidden = false;
    bool debugMode = false;
    
    std::vector<std::string> patterns = {"**/*"};  // массив паттернов
    
    std::set<std::string> excludeFiles = {
        "*.log", "*.tmp", "*.bak", "*.swp", "*.swo", "*.obj", "*.o", "*.exe", "*.dll"
    };
    
    std::set<std::string> excludeDirs = {
        ".git", ".svn", ".vs", ".vscode", "node_modules",
        "build", "debug", "release", "x64", "x86", "bin", "obj", "packages",
        "__pycache__", ".cache", "dist", "out"
    };
    
    fs::path rootPath;
    
    void parseConfig(const std::string& configPath) {
        std::cout << "\n========================================" << std::endl;
        std::cout << "ЗАГРУЗКА КОНФИГУРАЦИИ (JSON)" << std::endl;
        std::cout << "========================================" << std::endl;
        std::cout << "Переданный путь: \"" << configPath << "\"" << std::endl;
        
        fs::path cfgAbsolute;
        if (fs::path(configPath).is_absolute()) {
            cfgAbsolute = fs::path(configPath);
        } else {
            cfgAbsolute = fs::current_path() / configPath;
        }
        
        std::cout << "Абсолютный путь: \"" << cfgAbsolute.u8string() << "\"" << std::endl;
        std::cout << "----------------------------------------" << std::endl;
        
        if (!fs::exists(cfgAbsolute)) {
            std::cout << "❌ Файл НЕ СУЩЕСТВУЕТ!" << std::endl;
            std::cout << "Использую настройки по умолчанию" << std::endl;
            std::cout << "========================================" << std::endl;
            return;
        }
        
        std::cout << "✅ Файл существует (" << fs::file_size(cfgAbsolute) << " байт)" << std::endl;
        
        // Читаем JSON-файл
        std::ifstream file(cfgAbsolute);
        if (!file.is_open()) {
            std::cout << "❌ Ошибка открытия файла!" << std::endl;
            std::cout << "========================================" << std::endl;
            return;
        }
        
        json config;
        try {
            file >> config;
        } catch (const json::parse_error& e) {
            std::cout << "❌ Ошибка парсинга JSON: " << e.what() << std::endl;
            std::cout << "========================================" << std::endl;
            return;
        }
        
        // Читаем секцию general
        if (config.contains("general")) {
            auto& general = config["general"];
            
            if (general.contains("output") && general["output"].is_string()) {
                outputFileName = general["output"].get<std::string>();
                std::cout << "  output = " << outputFileName << std::endl;
            }
            
            if (general.contains("include_hidden") && general["include_hidden"].is_boolean()) {
                includeHidden = general["include_hidden"].get<bool>();
                std::cout << "  include_hidden = " << includeHidden << std::endl;
            }
            
            if (general.contains("debug") && general["debug"].is_boolean()) {
                debugMode = general["debug"].get<bool>();
                std::cout << "  debug = " << debugMode << std::endl;
            }
        }
        
        // Читаем секцию include
        if (config.contains("include")) {
            auto& include = config["include"];
            
            // Поддержка массива patterns
            if (include.contains("patterns") && include["patterns"].is_array()) {
                patterns.clear();
                for (const auto& item : include["patterns"]) {
                    if (item.is_string()) {
                        patterns.push_back(item.get<std::string>());
                    }
                }
                std::cout << "  patterns: " << patterns.size() << " паттернов" << std::endl;
                for (const auto& p : patterns) {
                    std::cout << "    - " << p << std::endl;
                }
            }
            // Старый формат с одним pattern
            else if (include.contains("pattern") && include["pattern"].is_string()) {
                patterns.clear();
                patterns.push_back(include["pattern"].get<std::string>());
                std::cout << "  pattern = " << patterns[0] << std::endl;
            }
        }
        
        // Читаем секцию exclude
        if (config.contains("exclude")) {
            auto& exclude = config["exclude"];
            
            if (exclude.contains("files") && exclude["files"].is_array()) {
                excludeFiles.clear();
                for (const auto& item : exclude["files"]) {
                    if (item.is_string()) {
                        std::string filePattern = item.get<std::string>();
                        excludeFiles.insert(filePattern);
                        std::cout << "  exclude_file += " << filePattern << std::endl;
                    }
                }
            }
            
            if (exclude.contains("dirs") && exclude["dirs"].is_array()) {
                excludeDirs.clear();
                for (const auto& item : exclude["dirs"]) {
                    if (item.is_string()) {
                        std::string dirPattern = item.get<std::string>();
                        excludeDirs.insert(dirPattern);
                        std::cout << "  exclude_dir += " << dirPattern << std::endl;
                    }
                }
            }
        }
        
        std::cout << "----------------------------------------" << std::endl;
        std::cout << "ИТОГОВЫЕ НАСТРОЙКИ:" << std::endl;
        std::cout << "  output:          " << outputFileName << std::endl;
        std::cout << "  include_hidden:  " << includeHidden << std::endl;
        std::cout << "  debug:           " << debugMode << std::endl;
        if (patterns.size() == 1) {
            std::cout << "  pattern:         " << patterns[0] << std::endl;
        } else {
            std::cout << "  patterns:        " << patterns.size() << " паттернов" << std::endl;
            for (const auto& p : patterns) {
                std::cout << "    - " << p << std::endl;
            }
        }
        std::cout << "  exclude_files:   ";
        for (const auto& f : excludeFiles) std::cout << f << " ";
        std::cout << std::endl;
        std::cout << "  exclude_dirs:    ";
        for (const auto& d : excludeDirs) std::cout << d << " ";
        std::cout << std::endl;
        std::cout << "========================================" << std::endl;
    }
    
    void scanWithFileScanner(const fs::path& rootPath) {
        std::cout << "\n========================================" << std::endl;
        std::cout << "СКАНИРОВАНИЕ ФАЙЛОВ (FileScanner)" << std::endl;
        std::cout << "========================================" << std::endl;
        std::cout << "Корень: " << rootPath.u8string() << std::endl;
        if (patterns.size() == 1) {
            std::cout << "Шаблон: " << patterns[0] << std::endl;
        } else {
            std::cout << "Шаблонов: " << patterns.size() << std::endl;
            for (const auto& p : patterns) {
                std::cout << "  - " << p << std::endl;
            }
        }
        std::cout << "----------------------------------------" << std::endl;
        
        // Настраиваем фильтр исключений
        ExcludeFilter filter;
        for (const auto& filePattern : excludeFiles) {
            filter.add_file_pattern(filePattern);
        }
        for (const auto& dirPattern : excludeDirs) {
            filter.add_directory_pattern(dirPattern);
        }
        
        std::set<fs::path> uniqueFiles;
        
        // Проходим по всем паттернам
        for (const auto& p : patterns) {
            if (debugMode) {
                std::cout << "  Сканирую паттерн: " << p << std::endl;
            }
            
            ScanOptions options;
            options.pattern = p;
            options.root_path = rootPath;
            options.exclude_filter = filter;
            options.debug = debugMode;
            
            auto result = FileScanner::scan(options);
            
            for (const auto& path : result.files) {
                uniqueFiles.insert(path);
            }
        }
        
        // Конвертируем результат в наши FileEntry
        for (const auto& path : uniqueFiles) {
            std::string filename = path.filename().u8string();
            if (!includeHidden && !filename.empty() && filename[0] == '.') {
                if (debugMode) std::cout << "  [SKIP] Hidden: " << path.u8string() << std::endl;
                continue;
            }
            entries.push_back({path, false});
            if (debugMode) std::cout << "  [ADD] " << path.u8string() << std::endl;
        }
        
        std::cout << "----------------------------------------" << std::endl;
        std::cout << "Найдено файлов: " << entries.size() << std::endl;
        std::cout << "========================================" << std::endl;
    }
    
    std::string readTextFile(const fs::path& fullPath) {
        std::ifstream file(fullPath, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Ошибка: не удалось открыть " << fullPath.u8string() << std::endl;
            return "";
        }
        
        // Простая проверка на бинарный файл
        char buffer[1024];
        file.read(buffer, sizeof(buffer));
        std::streamsize bytesRead = file.gcount();
        bool isBinary = false;
        for (std::streamsize i = 0; i < bytesRead; ++i) {
            if (buffer[i] == '\0') { isBinary = true; break; }
        }
        
        if (isBinary) {
            std::cerr << "Предупреждение: пропущен бинарный файл " << fullPath.u8string() << std::endl;
            return "";
        }
        
        file.clear();
        file.seekg(0);
        
        std::string content;
        std::string line;
        bool firstLine = true;
        while (std::getline(file, line)) {
            if (!firstLine) content += "\n";
            content += line;
            firstLine = false;
        }
        
        file.clear();
        file.seekg(-1, std::ios::end);
        char lastChar;
        if (file.get(lastChar) && lastChar == '\n') content += "\n";
        
        return content;
    }
    
    void writeDPLFile(const fs::path& rootPath, const std::string& outputFile) {
        fs::path outputPathFile(outputFile);
        std::ofstream dplFile(outputPathFile);
        if (!dplFile.is_open()) {
            std::cerr << "Ошибка: не удалось создать " << outputPathFile.u8string() << std::endl;
            return;
        }
        
        time_t now = time(nullptr);
        char timestamp[64];
        strftime(timestamp, sizeof(timestamp), "%b %d %Y %H:%M:%S", localtime(&now));
        std::string sessionTimestamp = getTimestamp();
        
        dplFile << "<@ DPL script generated by DPLCreator v" << DPL_CREATOR_VERSION << " @>\n";
        dplFile << "<@ Session timestamp: " << sessionTimestamp << " @>\n";
        dplFile << "<@ " << timestamp << " @>\n\n";
        
        std::cout << "\nSession timestamp: " << sessionTimestamp << std::endl;
        std::cout << "Запись DPL-файла..." << std::endl;
        
        for (const auto& entry : entries) {
            // Получаем относительный путь от корня проекта
            std::string pathStr = fs::relative(entry.path, rootPath).u8string();
            std::replace(pathStr.begin(), pathStr.end(), '\\', '/');
            
            if (entry.isDirectory) {
                dplFile << "<@DIR@ " << sessionTimestamp << " " << pathStr << ">\n";
                std::cout << "  DIR: " << pathStr << std::endl;
            } else {
                dplFile << "<@FILE@ " << sessionTimestamp << " " << pathStr << ">\n";
                std::string content = readTextFile(entry.path);
                if (!content.empty()) {
                    dplFile << content;
                    if (content.back() != '\n') dplFile << "\n";
                }
                dplFile << "<@ENDFILE@ " << sessionTimestamp << ">\n\n";
                std::cout << "  FILE: " << pathStr << std::endl;
            }
        }
        
        dplFile.close();
        
        std::cout << "\n========================================" << std::endl;
        std::cout << "✓ DPL создан: " << outputPathFile.u8string() << std::endl;
        std::cout << "  Элементов: " << entries.size() << std::endl;
        std::cout << "    - Папок: " << std::count_if(entries.begin(), entries.end(),
            [](const FileEntry& e) { return e.isDirectory; }) << std::endl;
        std::cout << "    - Файлов: " << std::count_if(entries.begin(), entries.end(),
            [](const FileEntry& e) { return !e.isDirectory; }) << std::endl;
        std::cout << "========================================" << std::endl;
    }
    
    std::string getExecutableName() {
#ifdef _WIN32
        wchar_t buffer[MAX_PATH];
        DWORD len = GetModuleFileNameW(NULL, buffer, MAX_PATH);
        if (len == 0) return "dpl_creator";
        return fs::path(buffer).filename().u8string();
#else
        char buffer[1024];
        ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer)-1);
        if (len != -1) {
            buffer[len] = '\0';
            return fs::path(buffer).filename().u8string();
        }
        return "dpl_creator";
#endif
    }
    
public:
    DPLCreator() {
        executableName = getExecutableName();
    }
    
    void generate(const std::string& projectPath, const std::string& configFile) {
        // Сохраняем корневой путь
        rootPath = fs::absolute(projectPath);
        
        // Устанавливаем outputPath ДО вызова parseConfig
        outputPath = fs::absolute(outputFileName);
        
        parseConfig(configFile);
        
        if (!fs::exists(rootPath) || !fs::is_directory(rootPath)) {
            std::cerr << "Ошибка: путь " << rootPath.u8string() << " не существует" << std::endl;
            return;
        }
        
        std::cout << "\n========================================" << std::endl;
        std::cout << "ГЕНЕРАЦИЯ DPL" << std::endl;
        std::cout << "========================================" << std::endl;
        std::cout << "Корень проекта: " << rootPath.u8string() << std::endl;
        std::cout << "Выходной файл: " << outputPath.u8string() << std::endl;
        std::cout << "Имя генератора: " << executableName << std::endl;
        std::cout << "----------------------------------------" << std::endl;
        
        entries.clear();
        
        // Используем FileScanner вместо ручного обхода
        scanWithFileScanner(rootPath);
        
        // Генерируем DPL-файл
        writeDPLFile(rootPath, outputFileName);
    }
};

void printVersion() {
    std::cout << "========================================" << std::endl;
    std::cout << "DPL CREATOR v" << DPL_CREATOR_VERSION << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Назначение: генерация DPL-скриптов" << std::endl;
    std::cout << "  - JSON конфигурация" << std::endl;
    std::cout << "  - FileScanner для поиска" << std::endl;
    std::cout << "  - Wildcards поддержка" << std::endl;
    std::cout << "  - Множественные паттерны через массив patterns" << std::endl;
    std::cout << "========================================" << std::endl;
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    if (setlocale(LC_ALL, ".UTF-8") == nullptr) setlocale(LC_ALL, "");
#else
    std::locale::global(std::locale("ru_RU.UTF-8"));
#endif
    
    printVersion();
    
    std::cout << "Аргументы (" << argc << "):" << std::endl;
    for (int i = 0; i < argc; i++) {
        std::cout << "  argv[" << i << "] = \"" << argv[i] << "\"" << std::endl;
    }
    std::cout << "Рабочая директория: " << fs::current_path().u8string() << std::endl;
    std::cout << "========================================\n" << std::endl;
    
    DPLCreator creator;
    std::string projectPath = ".";
    std::string configFile = "dplcreator.json";
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-p" && i + 1 < argc) {
            projectPath = argv[++i];
            std::cout << "-p: projectPath = \"" << projectPath << "\"" << std::endl;
        } else if (arg == "-c" && i + 1 < argc) {
            configFile = argv[++i];
            std::cout << "-c: configFile = \"" << configFile << "\"" << std::endl;
        } else if (arg == "-v" || arg == "--version") {
            return 0;
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: dpl_creator [-p path] [-c config.json] [-v] [-h]\n";
            std::cout << "  -p : project path (default: current directory)\n";
            std::cout << "  -c : config file (default: dplcreator.json)\n";
            std::cout << "  -v : show version\n";
            std::cout << "  -h : show help\n";
            return 0;
        }
    }
    
    std::cout << "\nФинальные параметры:" << std::endl;
    std::cout << "  projectPath = \"" << projectPath << "\"" << std::endl;
    std::cout << "  configFile  = \"" << configFile << "\"" << std::endl;
    std::cout << "========================================\n" << std::endl;
    
    creator.generate(projectPath, configFile);
    return 0;
}