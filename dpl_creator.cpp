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

#define DPL_CREATOR_VERSION "4.1"

namespace fs = std::filesystem;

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

// Функция нормализации пути: \ -> / и tolower
std::string normalizePath(const std::string& path) {
    std::string result = path;
    std::replace(result.begin(), result.end(), '\\', '/');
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
    bool includeAllFiles = true;
    
    std::set<std::string> includeExtensions;
    std::set<std::string> excludeExtensions = {
        ".log", ".tmp", ".bak", ".swp", ".swo"
    };
    
    std::set<std::string> ignoreDirs = {
        ".git", ".svn", ".vs", ".vscode", "node_modules",
        "build", "debug", "release", "x64", "x86", "bin", "obj", "packages"
    };
    
    std::set<std::string> ignoreFiles = {
        "thumbs.db", ".ds_store", "desktop.ini"
    };
    
    bool isBinaryFile(const fs::path& filePath) {
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        
        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open()) return true;
        
        char buffer[1024];
        file.read(buffer, sizeof(buffer));
        std::streamsize bytesRead = file.gcount();
        
        for (std::streamsize i = 0; i < bytesRead; ++i) {
            if (buffer[i] == '\0') return true;
        }
        return false;
    }
    
    // Проверяет, находится ли путь в игнорируемой папке
    bool hasIgnoredDirectory(const std::string& pathStr) {
        std::string path = normalizePath(pathStr);
        
        // Разбиваем путь на компоненты
        std::stringstream ss(path);
        std::string segment;
        
        while (std::getline(ss, segment, '/')) {
            for (const auto& ignoreDir : ignoreDirs) {
                if (segment == ignoreDir) {
                    return true;
                }
            }
        }
        return false;
    }
    
    // Проверка, является ли имя папки игнорируемым
    bool isIgnoredDirectoryName(const std::string& name) {
        std::string lowerName = name;
        std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
        return ignoreDirs.find(lowerName) != ignoreDirs.end();
    }
    
    bool shouldIncludeFile(const fs::path& relativePath) {
        std::string ext = relativePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        
        if (includeAllFiles) {
            if (excludeExtensions.find(ext) != excludeExtensions.end()) return false;
            return true;
        }
        
        if (includeExtensions.find(ext) != includeExtensions.end()) return true;
        return false;
    }
    
    bool shouldExclude(const fs::path& relativePath, const fs::path& rootPath) {
        fs::path fullPath = rootPath / relativePath;
        
        // Исключаем сам генератор
        if (fullPath.filename().u8string() == executableName) return true;
        
        // Исключаем выходной DPL-файл
        std::string outName = outputPath.filename().u8string();
        if (fullPath.filename().u8string() == outName) return true;
        
        // Исключаем по части имени выходного файла
        std::string relStr = relativePath.u8string();
        if (relStr.find(outputFileName) != std::string::npos) return true;
        
        // Проверяем наличие игнорируемой папки в пути
        if (hasIgnoredDirectory(relStr)) return true;
        
        // Проверяем имя файла
        std::string filename = relativePath.filename().u8string();
        std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);
        if (ignoreFiles.find(filename) != ignoreFiles.end()) return true;
        
        if (!fs::is_directory(fullPath)) {
            if (!shouldIncludeFile(relativePath)) return true;
        }
        return false;
    }
    
    void scanDirectory(const fs::path& dirPath, const fs::path& rootPath) {
        for (const auto& entry : fs::directory_iterator(dirPath)) {
            std::string filename = entry.path().filename().u8string();
            if (!includeHidden && !filename.empty() && filename[0] == '.') continue;
            
            // Если это папка и она в списке игнорируемых — пропускаем полностью
            if (entry.is_directory() && isIgnoredDirectoryName(entry.path().filename().string())) {
                std::cout << "Игнорируем папку: " << entry.path().filename().string() << std::endl;
                continue;
            }
            
            fs::path relativePath = fs::relative(entry.path(), rootPath);
            if (shouldExclude(relativePath, rootPath)) {
                std::cout << "Исключён: " << relativePath.u8string() << std::endl;
                continue;
            }
            
            if (entry.is_directory()) {
                entries.push_back({relativePath, true});
                scanDirectory(entry.path(), rootPath);
            } else if (entry.is_regular_file()) {
                entries.push_back({relativePath, false});
                std::cout << "Добавлен: " << relativePath.u8string() << std::endl;
            }
        }
    }
    
    std::string readTextFile(const fs::path& fullPath) {
        std::ifstream file(fullPath, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Ошибка: не удалось открыть " << fullPath.u8string() << std::endl;
            return "";
        }
        
        std::string content;
        std::string line;
        bool firstLine = true;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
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
            std::string pathStr = entry.path.u8string();
            std::replace(pathStr.begin(), pathStr.end(), '\\', '/');
            
            if (entry.isDirectory) {
                dplFile << "<@DIR@ " << sessionTimestamp << " " << pathStr << ">\n";
                std::cout << "  DIR: " << pathStr << std::endl;
            } else {
                // Используем новый синтаксис с <@FILE@> и <@ENDFILE@>
                dplFile << "<@FILE@ " << sessionTimestamp << " " << pathStr << ">\n";
                std::string content = readTextFile(rootPath / entry.path);
                dplFile << content;
                if (!content.empty() && content.back() != '\n') dplFile << "\n";
                // Закрывающий тег с TIMESTAMP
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
    
    void parseConfig(const std::string& configPath) {
        std::cout << "\n========================================" << std::endl;
        std::cout << "ЗАГРУЗКА КОНФИГУРАЦИИ" << std::endl;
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
            std::cout << "========================================" << std::endl;
            return;
        }
        
        std::cout << "✅ Файл существует (" << fs::file_size(cfgAbsolute) << " байт)" << std::endl;
        
        std::ifstream config(cfgAbsolute);
        if (!config.is_open()) {
            std::cout << "❌ Ошибка открытия! errno=" << errno << std::endl;
            std::cout << "========================================" << std::endl;
            return;
        }
        
        std::cout << "----------------------------------------" << std::endl;
        std::cout << "Содержимое конфига:" << std::endl;
        std::cout << "----------------------------------------" << std::endl;
        
        std::string line;
        while (std::getline(config, line)) {
            size_t start = line.find_first_not_of(" \t");
            if (start == std::string::npos) continue;
            if (line[start] == '#') continue;
            
            std::cout << line << std::endl;
            
            line = line.substr(start);
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            
            std::string key = line.substr(0, eq);
            std::string value = line.substr(eq + 1);
            
            start = value.find_first_not_of(" \t");
            size_t end = value.find_last_not_of(" \t");
            if (start != std::string::npos && end != std::string::npos) {
                value = value.substr(start, end - start + 1);
            } else {
                value = "";
            }
            
            if (key == "output") {
                outputFileName = value;
                std::cout << "  --> output = " << outputFileName << std::endl;
            } else if (key == "include_hidden") {
                includeHidden = (value == "true" || value == "1");
                std::cout << "  --> include_hidden = " << includeHidden << std::endl;
            } else if (key == "include_ext") {
                if (value == "*") {
                    includeAllFiles = true;
                    std::cout << "  --> include_ext = * (все файлы)" << std::endl;
                } else {
                    includeAllFiles = false;
                    includeExtensions.clear();
                    std::stringstream ss(value);
                    std::string ext;
                    while (std::getline(ss, ext, ',')) {
                        if (!ext.empty()) {
                            ext = normalizePath(ext);
                            includeExtensions.insert(ext);
                            std::cout << "  --> include_ext += " << ext << std::endl;
                        }
                    }
                }
            } else if (key == "exclude_ext") {
                std::stringstream ss(value);
                std::string ext;
                while (std::getline(ss, ext, ',')) {
                    if (!ext.empty()) {
                        ext = normalizePath(ext);
                        excludeExtensions.insert(ext);
                        std::cout << "  --> exclude_ext += " << ext << std::endl;
                    }
                }
            } else if (key == "ignore_dir") {
                std::string dir = normalizePath(value);
                ignoreDirs.insert(dir);
                std::cout << "  --> ignore_dir += " << dir << std::endl;
            } else if (key == "ignore_file") {
                std::string file = normalizePath(value);
                ignoreFiles.insert(file);
                std::cout << "  --> ignore_file += " << file << std::endl;
            }
        }
        config.close();
        
        std::cout << "----------------------------------------" << std::endl;
        std::cout << "ИТОГОВЫЕ НАСТРОЙКИ:" << std::endl;
        std::cout << "  output:          " << outputFileName << std::endl;
        std::cout << "  include_hidden:  " << includeHidden << std::endl;
        std::cout << "  include_all:     " << (includeAllFiles ? "ДА (все файлы)" : "НЕТ (белый список)") << std::endl;
        if (!includeAllFiles) {
            std::cout << "  include_ext:     ";
            for (const auto& e : includeExtensions) std::cout << e << " ";
            std::cout << std::endl;
        }
        std::cout << "  exclude_ext:     ";
        for (const auto& e : excludeExtensions) std::cout << e << " ";
        std::cout << std::endl;
        std::cout << "  ignore_dirs:     ";
        for (const auto& d : ignoreDirs) std::cout << d << " ";
        std::cout << std::endl;
        std::cout << "  ignore_files:    ";
        for (const auto& f : ignoreFiles) std::cout << f << " ";
        std::cout << std::endl;
        std::cout << "========================================" << std::endl;
    }
    
public:
    DPLCreator() {
        executableName = getExecutableName();
    }
    
    void generate(const std::string& projectPath, const std::string& configFile) {
        parseConfig(configFile);
        
        fs::path rootPath = fs::absolute(projectPath);
        outputPath = fs::absolute(outputFileName);
        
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
        
        for (const auto& entry : fs::directory_iterator(rootPath)) {
            std::string filename = entry.path().filename().u8string();
            if (!includeHidden && !filename.empty() && filename[0] == '.') continue;
            
            // Если это папка и она в списке игнорируемых — пропускаем полностью
            if (entry.is_directory() && isIgnoredDirectoryName(entry.path().filename().string())) {
                std::cout << "Игнорируем папку: " << entry.path().filename().string() << std::endl;
                continue;
            }
            
            fs::path relativePath = fs::relative(entry.path(), rootPath);
            if (shouldExclude(relativePath, rootPath)) {
                std::cout << "Исключён: " << relativePath.u8string() << std::endl;
                continue;
            }
            
            if (entry.is_directory()) {
                entries.push_back({relativePath, true});
                scanDirectory(entry.path(), rootPath);
            } else if (entry.is_regular_file()) {
                entries.push_back({relativePath, false});
                std::cout << "Добавлен: " << relativePath.u8string() << std::endl;
            }
        }
        
        std::cout << "\nСканирование завершено. Найдено элементов: " << entries.size() << std::endl;
        writeDPLFile(rootPath, outputFileName);
    }
};

void printVersion() {
    std::cout << "========================================" << std::endl;
    std::cout << "DPL CREATOR v" << DPL_CREATOR_VERSION << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Назначение: генерация DPL-скриптов" << std::endl;
    std::cout << "========================================" << std::endl;
}

int main(int argc, char* argv[]) {
    // Устанавливаем UTF-8 локаль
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
    std::string configFile = "dplcreator.cfg";
    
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
            std::cout << "Usage: dpl_creator [-p path] [-c config.cfg] [-v] [-h]\n";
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