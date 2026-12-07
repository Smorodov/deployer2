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
#include <chrono>
#include <cstdint>
#include <limits>
#include <functional>

#ifdef _WIN32
#include <windows.h>
#include <libloaderapi.h>
#else
#include <unistd.h>
#endif

#include "config_json.hpp"
#include "filescanner.hpp"

#define DPL_CREATOR_VERSION "5.2"

namespace fs = std::filesystem;
using json = deployer_json::Value;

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
    
    bool parseConfig(const std::string& configPath) {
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
            return true;
        }
        
        std::cout << "✅ Файл существует (" << fs::file_size(cfgAbsolute) << " байт)" << std::endl;
        
        // Читаем JSON-файл
        std::ifstream file(cfgAbsolute);
        if (!file.is_open()) {
            std::cout << "❌ Ошибка открытия файла!" << std::endl;
            std::cout << "========================================" << std::endl;
            return false;
        }
        
        json config;
        try {
            constexpr std::uintmax_t MaxConfigBytes = 4u * 1024u * 1024u;
            const auto configSize = fs::file_size(cfgAbsolute);
            if (configSize > MaxConfigBytes) {
                std::cerr << "Ошибка: JSON-конфигурация превышает лимит 4 МиБ." << std::endl;
                return false;
            }
            const std::string jsonText((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (file.bad()) {
                std::cerr << "Ошибка чтения JSON-конфигурации." << std::endl;
                return false;
            }
            config = deployer_json::parse(jsonText);
            if (config.type != json::Type::Object) {
                std::cerr << "Ошибка: корень JSON-конфигурации должен быть объектом." << std::endl;
                return false;
            }
        } catch (const std::exception& e) {
            std::cout << "❌ Ошибка чтения или разбора JSON: " << e.what() << std::endl;
            std::cout << "========================================" << std::endl;
            return false;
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
        if (outputFileName.empty()) {
            std::cerr << "Ошибка: параметр general.output не может быть пустым." << std::endl;
            return false;
        }
        if (patterns.empty()) {
            std::cerr << "Ошибка: список include.patterns пуст или не содержит строковых шаблонов." << std::endl;
            return false;
        }
        return true;
    }
    
    bool scanWithFileScanner(const fs::path& rootDirectory) {
        std::cout << "\n========================================" << std::endl;
        std::cout << "СКАНИРОВАНИЕ ФАЙЛОВ (FileScanner)" << std::endl;
        std::cout << "========================================" << std::endl;
        std::cout << "Корень: " << rootDirectory.u8string() << std::endl;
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
        // При отключённых скрытых объектах не обходим скрытые каталоги вовсе.
        if (!includeHidden) filter.add_directory_pattern(".*");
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
            options.root_path = rootDirectory;
            options.exclude_filter = filter;
            options.debug = debugMode;
            
            auto result = FileScanner::scan(options);
            if (!result.complete) {
                std::cerr << "Ошибка: обход каталога завершился не полностью; DPL не будет создан.\n";
                for (const auto& error : result.errors) std::cerr << "  " << error << '\n';
                return false;
            }
            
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
        return true;
    }
    
    bool readTextFile(const fs::path& fullPath, std::string& content) {
        content.clear();
        std::ifstream file(fullPath, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Ошибка: не удалось открыть файл " << fullPath.u8string() << std::endl;
            return false;
        }

        content.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (file.bad()) {
            std::cerr << "Ошибка чтения файла: " << fullPath.u8string() << std::endl;
            content.clear();
            return false;
        }
        if (content.find('\0') != std::string::npos) {
            std::cerr << "Ошибка: бинарный файл нельзя включить в текстовый DPL: "
                      << fullPath.u8string() << std::endl;
            content.clear();
            return false;
        }
        return true;
    }

    bool publishAtomically(const fs::path& destination, const std::function<bool(std::ostream&)>& writer) {
        const fs::path parent = destination.has_parent_path() ? destination.parent_path() : fs::current_path();
        std::error_code ec;
        if (!fs::exists(parent, ec) || ec || !fs::is_directory(parent, ec) || ec) {
            std::cerr << "Ошибка: каталог назначения не существует или недоступен: " << parent.u8string() << std::endl;
            return false;
        }

        fs::path temporary;
        std::ofstream output;
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            const auto ticks = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            temporary = parent / (destination.filename().u8string() + ".tmp." + std::to_string(ticks) + "." + std::to_string(attempt));
            if (fs::exists(temporary, ec)) { ec.clear(); continue; }
            output.open(temporary, std::ios::binary | std::ios::out | std::ios::trunc);
            if (output.is_open()) break;
        }
        if (!output.is_open()) {
            std::cerr << "Ошибка: не удалось создать временный файл рядом с результатом." << std::endl;
            return false;
        }

        const bool generatedOk = writer(output);
        output.flush();
        const bool writeOk = generatedOk && output.good();
        output.close();
        if (!writeOk || output.fail()) {
            std::cerr << "Ошибка записи временного DPL-файла." << std::endl;
            fs::remove(temporary, ec);
            return false;
        }

#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const DWORD error = GetLastError();
            std::cerr << "Ошибка атомарной публикации DPL (Win32 " << error << ")." << std::endl;
            fs::remove(temporary, ec);
            return false;
        }
#else
        fs::rename(temporary, destination, ec);
        if (ec) {
            std::cerr << "Ошибка атомарной публикации DPL: " << ec.message() << std::endl;
            fs::remove(temporary, ec);
            return false;
        }
#endif
        return true;
    }
    
    bool writeDPLFile(const fs::path& rootDirectory, const std::string& outputFile) {
        const time_t now = time(nullptr);
        char timestamp[64]{};
        const tm* local = std::localtime(&now);
        if (!local || std::strftime(timestamp, sizeof(timestamp), "%b %d %Y %H:%M:%S", local) == 0) {
            std::cerr << "Ошибка формирования временной метки." << std::endl;
            return false;
        }
        const std::string sessionTimestamp = getTimestamp();
        std::cout << "\nSession timestamp: " << sessionTimestamp << std::endl;
        std::cout << "Запись DPL-файла во временный файл..." << std::endl;

        const bool published = publishAtomically(fs::path(outputFile), [&](std::ostream& dpl) {
            dpl << "<@ DPL script generated by DPLCreator v" << DPL_CREATOR_VERSION << " @>\n";
            dpl << "<@ Session timestamp: " << sessionTimestamp << " @>\n";
            dpl << "<@ " << timestamp << " @>\n\n";

            for (const auto& entry : entries) {
                std::error_code relativeError;
                const fs::path relative = fs::relative(entry.path, rootDirectory, relativeError);
                if (relativeError || relative.empty()) {
                    std::cerr << "Ошибка вычисления относительного пути: " << entry.path.u8string() << std::endl;
                    return false;
                }
                std::string pathStr = relative.u8string();
                std::replace(pathStr.begin(), pathStr.end(), '\\', '/');

                if (entry.isDirectory) {
                    dpl << "<@DIR@ " << sessionTimestamp << " " << pathStr << ">\n";
                    std::cout << "  DIR: " << pathStr << std::endl;
                } else {
                    std::string content;
                    if (!readTextFile(entry.path, content)) return false;
                    dpl << "<@FILE@ " << sessionTimestamp << " " << pathStr << ">\n";
                    dpl.write(content.data(), static_cast<std::streamsize>(content.size()));
                    if (content.empty() || content.back() != '\n') dpl << "\n";
                    dpl << "<@ENDFILE@ " << sessionTimestamp << ">\n\n";
                    std::cout << "  FILE: " << pathStr << std::endl;
                }
                if (!dpl.good()) {
                    std::cerr << "Ошибка формирования содержимого DPL." << std::endl;
                    return false;
                }
            }
            return dpl.good();
        });
        if (!published) return false;

        const fs::path outputPathFile(outputFile);
        std::cout << "\n========================================" << std::endl;
        std::cout << "✓ DPL создан: " << outputPathFile.u8string() << std::endl;
        std::cout << "  Элементов: " << entries.size() << std::endl;
        std::cout << "    - Папок: " << std::count_if(entries.begin(), entries.end(),
            [](const FileEntry& e) { return e.isDirectory; }) << std::endl;
        std::cout << "    - Файлов: " << std::count_if(entries.begin(), entries.end(),
            [](const FileEntry& e) { return !e.isDirectory; }) << std::endl;
        std::cout << "========================================" << std::endl;
        return true;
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
    
    bool generate(const std::string& projectPath, const std::string& configFile) {
        // Сохраняем корневой путь
        rootPath = fs::absolute(projectPath);
        
        if (!parseConfig(configFile)) return false;
        outputPath = fs::absolute(outputFileName);
        
        if (!fs::exists(rootPath) || !fs::is_directory(rootPath)) {
            std::cerr << "Ошибка: путь " << rootPath.u8string() << " не существует" << std::endl;
            return false;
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
        if (!scanWithFileScanner(rootPath)) return false;
        
        // Генерируем DPL-файл
        if (!writeDPLFile(rootPath, outputPath.u8string())) return false;
        return true;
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
    try {
        std::locale::global(std::locale("ru_RU.UTF-8"));
    } catch (const std::runtime_error&) {
        try {
            std::locale::global(std::locale("C.UTF-8"));
        } catch (const std::runtime_error&) {
            std::locale::global(std::locale::classic());
        }
    }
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
    
    return creator.generate(projectPath, configFile) ? 0 : 1;
}