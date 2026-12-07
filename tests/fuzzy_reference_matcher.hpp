#pragma once

#include "../deployer_core.hpp"

// In-memory reference implementation used only for differential tests and benchmarks.
std::vector<BuiltinFuzzyMatch> findFuzzyMatches(const std::string& content,
                                                const std::string& search,
                                                float threshold);
