#ifndef CLI_PARSER_HPP
#define CLI_PARSER_HPP

#include <string>
#include <vector>
#include "filescanner.hpp"
#include "output_formatter.hpp"

struct CLIParams {
    std::string pattern;
    fs::path search_path = fs::current_path();
    ExcludeFilter exclude_filter;
    std::string output_file;
    OutputFormat output_format = OutputFormat::PLAIN;
    bool debug = false;
    bool show_help = false;
    bool show_version = false;
};

class CLIParser {
public:
    CLIParser(int argc, char* argv[]);
    CLIParams parse();
    const std::string& get_program_name() const { return program_name_; }
    static std::string get_help();
    static std::string get_version();

private:
    bool parse_option(const std::string& opt, CLIParams& params, size_t& pos);
    static bool is_option(const std::string& arg);
    
    int argc_;
    char** argv_;
    std::string program_name_;
    std::vector<std::string> args_;
};

#endif // CLI_PARSER_HPP