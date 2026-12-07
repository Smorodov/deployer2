#include "cli_parser.hpp"
#include <iostream>
#include <stdexcept>
#include <sstream>

CLIParser::CLIParser(int argc, char* argv[])
    : argc_(argc)
    , argv_(argv)
{
    if (argc > 0) program_name_ = argv[0];
    for (int i = 1; i < argc; ++i) args_.push_back(argv[i]);
}

CLIParams CLIParser::parse() {
    CLIParams params;
    size_t pos = 0;
    
    while (pos < args_.size()) {
        const std::string& arg = args_[pos];
        if (is_option(arg)) {
            if (!parse_option(arg, params, pos)) {
                throw std::runtime_error("Unknown option: " + arg);
            }
        } else {
            if (params.pattern.empty()) {
                params.pattern = arg;
            } else if (params.search_path == fs::current_path()) {
                params.search_path = arg;
            } else {
                throw std::runtime_error("Unexpected argument: " + arg);
            }
            pos++;
        }
    }
    return params;
}

bool CLIParser::parse_option(const std::string& opt, CLIParams& params, size_t& pos) {
    if (opt == "--help" || opt == "-h") {
        params.show_help = true; pos++; return true;
    }
    if (opt == "--version" || opt == "-v") {
        params.show_version = true; pos++; return true;
    }
    if (opt == "--debug" || opt == "-d") {
        params.debug = true; pos++; return true;
    }
    if (opt == "--exclude" || opt == "-e") {
        if (pos + 1 >= args_.size()) throw std::runtime_error("Missing pattern for --exclude");
        params.exclude_filter.add_file_pattern(args_[pos + 1]);
        pos += 2; return true;
    }
    if (opt == "--exclude-dir" || opt == "-E") {
        if (pos + 1 >= args_.size()) throw std::runtime_error("Missing pattern for --exclude-dir");
        params.exclude_filter.add_directory_pattern(args_[pos + 1]);
        pos += 2; return true;
    }
    if (opt == "--output" || opt == "-o") {
        if (pos + 1 >= args_.size()) throw std::runtime_error("Missing filename for --output");
        params.output_file = args_[pos + 1];
        pos += 2; return true;
    }
    if (opt == "--format" || opt == "-f") {
        if (pos + 1 >= args_.size()) throw std::runtime_error("Missing format for --format");
        std::string format = args_[pos + 1];
        if (format == "plain") params.output_format = OutputFormat::PLAIN;
        else if (format == "dpl") params.output_format = OutputFormat::DPL;
        else throw std::runtime_error("Unknown format: " + format + ". Supported: plain, dpl");
        pos += 2; return true;
    }
    return false;
}

bool CLIParser::is_option(const std::string& arg) {
    return arg.size() > 1 && (arg[0] == '-');
}

std::string CLIParser::get_help() {
    std::ostringstream oss;
    oss << "File Scanner CLI - Search files with wildcard patterns\n\n";
    oss << "Usage:\n";
    oss << "  filescanner [OPTIONS] PATTERN [SEARCH_PATH]\n\n";
    oss << "Arguments:\n";
    oss << "  PATTERN       Search pattern with wildcards\n";
    oss << "  SEARCH_PATH   Directory to search (default: current directory)\n\n";
    oss << "Options:\n";
    oss << "  -h, --help                 Show this help\n";
    oss << "  -v, --version              Show version\n";
    oss << "  -d, --debug                Enable debug output\n";
    oss << "  -e, --exclude PATTERN      Exclude files matching pattern\n";
    oss << "  -E, --exclude-dir PATTERN  Exclude directories matching pattern\n";
    oss << "  -o, --output FILE          Save results to file\n";
    oss << "  -f, --format FORMAT        Output format: plain, dpl\n\n";
    oss << "Examples:\n";
    oss << "  filescanner \"*.log\" /var/log\n";
    oss << "  filescanner \"/var/*/app/*.log\"\n";
    oss << "  filescanner \"*.txt\" --exclude \"*.tmp\" --exclude-dir \"cache\"\n";
    oss << "  filescanner \"*.cpp\" --output sources.txt --format plain\n";
    return oss.str();
}

std::string CLIParser::get_version() {
    return "File Scanner CLI v1.0.0\n"
           "Build: 2026-07-07\n"
           "C++17, no third-party dependencies\n";
}