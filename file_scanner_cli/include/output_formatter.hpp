#ifndef OUTPUT_FORMATTER_HPP
#define OUTPUT_FORMATTER_HPP

#include <string>
#include <vector>
#include <ostream>
#include "filescanner.hpp"

enum class OutputFormat {
    PLAIN,
    DPL
};

class OutputFormatter {
public:
    OutputFormatter(OutputFormat format = OutputFormat::PLAIN, 
                    const fs::path& base_path = fs::current_path());
    
    std::string format(const std::vector<fs::path>& results) const;
    void print(const std::vector<fs::path>& results, std::ostream& os) const;
    std::string format_as_dpl(const std::vector<fs::path>& results, 
                              const std::string& timestamp = "") const;
    
    void set_format(OutputFormat format) { format_ = format; }
    void set_base_path(const fs::path& base_path) { base_path_ = base_path; }

private:
    std::string get_relative_path(const fs::path& path) const;
    OutputFormat format_;
    fs::path base_path_;
};

#endif // OUTPUT_FORMATTER_HPP