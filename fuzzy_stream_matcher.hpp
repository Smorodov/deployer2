#pragma once
#include "fuzzy_candidate_sorter.hpp"
#include <istream>

// Generates one legacy-compatible local-best candidate per UTF-8 codepoint
// start while reading the source incrementally. Candidate ordering is delegated
// to FuzzyCandidateSorter; memory use is bounded by the search window and sorter.
bool streamFuzzyCandidates(std::istream& input, const std::string& search,
                           float threshold, FuzzyCandidateSorter& sorter,
                           std::string& error);
