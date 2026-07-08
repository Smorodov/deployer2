#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cassert>
#include "filescanner.hpp"
#include "output_formatter.hpp"

void create_test_structure() {
    fs::path test_dir = fs::current_path() / "test_data";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);
    fs::create_directories(test_dir / "dir1");
    fs::create_directories(test_dir / "dir1/subdir");
    fs::create_directories(test_dir / "dir2");
    fs::create_directories(test_dir / "dir3");
    fs::create_directories(test_dir / "dir3/subdir1");
    fs::create_directories(test_dir / "dir3/subdir2");
    fs::create_directories(test_dir / "dir4");
    
    std::ofstream(test_dir / "dir1/file1.txt") << "Hello";
    std::ofstream(test_dir / "dir1/file2.log") << "World";
    std::ofstream(test_dir / "dir1/subdir/file3.txt") << "Test";
    std::ofstream(test_dir / "dir2/file4.txt") << "Another";
    std::ofstream(test_dir / "dir2/file5.log") << "Log file";
    std::ofstream(test_dir / "dir3/file6.cpp") << "Code";
    std::ofstream(test_dir / "dir3/subdir1/file7.hpp") << "Header";
    std::ofstream(test_dir / "dir3/subdir2/file8.txt") << "Text";
}

void create_russian_test_structure() {
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);
    fs::create_directories(test_dir / "Подпапка1");
    fs::create_directories(test_dir / "Подпапка2");
    fs::create_directories(test_dir / "Подпапка2/Вложенная_папка");
    
    std::ofstream(test_dir / "файл1.txt") << "Привет";
    std::ofstream(test_dir / "файл2.log") << "Мир";
    std::ofstream(test_dir / "Подпапка1/документ.txt") << "Тест";
    std::ofstream(test_dir / "Подпапка2/файл3.txt") << "Еще";
    std::ofstream(test_dir / "Подпапка2/Вложенная_папка/программа.cpp") << "Код";
    std::ofstream(test_dir / "Подпапка2/Вложенная_папка/заголовок.hpp") << "Заголовок";
    std::ofstream(test_dir / "Подпапка2/Вложенная_папка/текст.txt") << "Текст";
}

void test_simple_search() {
    std::cout << "Testing simple search..." << std::endl;
    fs::path test_dir = fs::current_path() / "test_data";
    
    ScanOptions options;
    options.pattern = "**/*.txt";
    options.root_path = test_dir;
    options.debug = true;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 4);
    std::cout << "  PASSED" << std::endl;
}

void test_russian_search() {
    std::cout << "Testing Russian search..." << std::endl;
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    
    ScanOptions options;
    options.pattern = "**/*.txt";
    options.root_path = test_dir;
    options.debug = true;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 4);
    std::cout << "  PASSED" << std::endl;
}

void test_russian_pattern_search() {
    std::cout << "Testing Russian pattern search..." << std::endl;
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    
    ScanOptions options;
    options.pattern = "**/файл*.txt";
    options.root_path = test_dir;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 2);
    std::cout << "  PASSED" << std::endl;
}

void test_russian_exclude_file() {
    std::cout << "Testing Russian exclude file..." << std::endl;
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    
    ExcludeFilter filter;
    filter.add_file_pattern("файл1.txt");
    
    ScanOptions options;
    options.pattern = "**/*.txt";
    options.root_path = test_dir;
    options.exclude_filter = filter;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 3);
    std::cout << "  PASSED" << std::endl;
}

void test_russian_exclude_dir() {
    std::cout << "Testing Russian exclude directory..." << std::endl;
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    
    ExcludeFilter filter;
    filter.add_directory_pattern("Подпапка2");
    
    ScanOptions options;
    options.pattern = "**/*.txt";
    options.root_path = test_dir;
    options.exclude_filter = filter;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 2);
    std::cout << "  PASSED" << std::endl;
}

void test_path_pattern_search() {
    std::cout << "\n========================================" << std::endl;
    std::cout << "Testing path pattern search with DETAILED DEBUG" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Pattern: dir*/subdir*/*.txt" << std::endl;
    std::cout << "Expected: 2 files (file3.txt in dir1/subdir/ and file8.txt in dir3/subdir2/)" << std::endl;
    std::cout << "========================================\n" << std::endl;
    
    fs::path test_dir = fs::current_path() / "test_data";
    
    std::cout << "Test directory: " << test_dir.string() << std::endl;
    std::cout << "\nDirectory structure:" << std::endl;
    std::cout << "  test_data/" << std::endl;
    std::cout << "    dir1/" << std::endl;
    std::cout << "      file1.txt" << std::endl;
    std::cout << "      file2.log" << std::endl;
    std::cout << "      subdir/" << std::endl;
    std::cout << "        file3.txt  <- should be found" << std::endl;
    std::cout << "    dir2/" << std::endl;
    std::cout << "      file4.txt" << std::endl;
    std::cout << "      file5.log" << std::endl;
    std::cout << "    dir3/" << std::endl;
    std::cout << "      file6.cpp" << std::endl;
    std::cout << "      subdir1/" << std::endl;
    std::cout << "        file7.hpp" << std::endl;
    std::cout << "      subdir2/" << std::endl;
    std::cout << "        file8.txt  <- should be found" << std::endl;
    std::cout << "    dir4/" << std::endl;
    std::cout << "\n========================================\n" << std::endl;
    
    ScanOptions options;
    options.pattern = "dir*/subdir*/*.txt";
    options.root_path = test_dir;
    options.debug = true;
    
    auto result = FileScanner::scan(options);
    
    std::cout << "\n========================================" << std::endl;
    std::cout << "SCAN RESULTS:" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Total files found: " << result.count() << std::endl;
    
    if (result.files.empty()) {
        std::cout << "  No files found!" << std::endl;
    } else {
        std::cout << "Found files:" << std::endl;
        for (const auto& p : result.files) {
            std::cout << "  " << fs::relative(p, test_dir).string() << std::endl;
        }
    }
    
    std::cout << "\nExpected: 2 files" << std::endl;
    std::cout << "========================================" << std::endl;
    
    assert(result.count() == 2);
    std::cout << "  PASSED" << std::endl;
}

void test_exclusions() {
    std::cout << "Testing exclusions..." << std::endl;
    fs::path test_dir = fs::current_path() / "test_data";
    
    ExcludeFilter filter;
    filter.add_file_pattern("*.log");
    filter.add_directory_pattern("dir1");
    
    ScanOptions options;
    options.pattern = "**/*.txt";
    options.root_path = test_dir;
    options.exclude_filter = filter;
    
    auto result = FileScanner::scan(options);
    assert(result.count() == 2);
    std::cout << "  PASSED" << std::endl;
}

void test_static_api() {
    std::cout << "Testing static API..." << std::endl;
    fs::path test_dir = fs::current_path() / "test_data";
    
    auto result = FileScanner::scan("**/*.txt", test_dir);
    assert(result.count() == 4);
    std::cout << "  PASSED" << std::endl;
}

void test_russian_dpl_output() {
    std::cout << "Testing Russian DPL output..." << std::endl;
    fs::path test_dir = fs::current_path() / "Папка_с_русским_названием";
    
    auto result = FileScanner::scan("**/*.txt", test_dir);
    
    OutputFormatter formatter(OutputFormat::DPL, test_dir);
    std::cout << "  DPL output (first 3 lines):" << std::endl;
    auto out = formatter.format(result.files);
    size_t pos = 0;
    for (int i = 0; i < 3 && pos < out.size(); ++i) {
        size_t end = out.find('\n', pos);
        if (end == std::string::npos) break;
        std::cout << "    " << out.substr(pos, end - pos) << std::endl;
        pos = end + 1;
    }
    std::cout << "  PASSED" << std::endl;
}

int main() {
    std::cout << "=== File Scanner Tests ===" << std::endl;
    
    try {
        create_test_structure();
        std::cout << "Test structure created in ./test_data" << std::endl;
        create_russian_test_structure();
        std::cout << "Russian test structure created in ./Папка_с_русским_названием" << std::endl;
        
        test_simple_search();
        test_path_pattern_search();
        test_exclusions();
        test_static_api();
        
        std::cout << "\n=== Russian Tests ===" << std::endl;
        test_russian_search();
        test_russian_pattern_search();
        test_russian_exclude_file();
        test_russian_exclude_dir();
        test_russian_dpl_output();
        
        std::cout << "\nAll tests passed!" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Test failed: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}