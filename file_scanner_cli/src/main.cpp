#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <locale>
#include <clocale>
#include "filescanner.hpp"
#include "cli_parser.hpp"
#include "output_formatter.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char* argv[]) {
    std::setlocale(LC_ALL, "");
    
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    
    try {
        CLIParser parser(argc, argv);
        auto params = parser.parse();
        
        if (params.show_help) {
            std::cout << CLIParser::get_help() << std::endl;
            return 0;
        }
        
        if (params.show_version) {
            std::cout << CLIParser::get_version() << std::endl;
            return 0;
        }
        
        if (params.pattern.empty()) {
            std::cerr << "Error: Pattern is required" << std::endl;
            std::cerr << "Use --help for usage information" << std::endl;
            return 2;
        }
        
        if (!fs::exists(params.search_path)) {
            std::cerr << "Error: Path does not exist: " 
                      << params.search_path.string() << std::endl;
            return 1;
        }
        
        if (!fs::is_directory(params.search_path)) {
            std::cerr << "Error: Path is not a directory: " 
                      << params.search_path.string() << std::endl;
            return 1;
        }
        
        // Используем новый API
        ScanOptions options;
        options.pattern = params.pattern;
        options.root_path = params.search_path;
        options.exclude_filter = params.exclude_filter;
        options.debug = params.debug;
        
        auto result = FileScanner::scan(options);
        if (!result.complete) {
            std::cerr << "Error: Scan incomplete; refusing to report partial results.\n";
            for (const auto& error : result.errors) std::cerr << "  " << error << '\n';
            return 4;
        }
        
        OutputFormatter formatter(params.output_format, params.search_path);
        
        if (!params.output_file.empty()) {
            fs::path output_path(params.output_file);
            std::ofstream file(output_path);
            if (!file.is_open()) {
                std::cerr << "Error: Cannot open output file: " 
                          << output_path.string() << std::endl;
                return 1;
            }
            formatter.print(result.files, file);
            file.close();
            
            if (params.debug) {
                std::cerr << "DEBUG: Results saved to: " 
                          << output_path.string() << std::endl;
            }
        } else {
            formatter.print(result.files, std::cout);
        }
        
        if (params.debug) {
            std::cerr << "DEBUG: Total files found: " << result.count() << std::endl;
        }
        
        return 0;
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 3;
    }
}