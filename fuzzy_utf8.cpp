#include "deployer_core.hpp"

// UTF-8 decoder used by the built-in fuzzy matcher. Invalid sequences are
// treated as individual bytes so malformed input cannot stall the scan.
std::vector<Utf8Unit> decodeUtf8Units(const std::string& text) {
    std::vector<Utf8Unit> out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        unsigned value = c; size_t length = 1;
        if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) { value = c & 0x1F; length = 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < text.size()) { value = c & 0x0F; length = 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < text.size()) { value = c & 0x07; length = 4; }
        bool valid = true;
        for (size_t j = 1; j < length; ++j) {
            unsigned char continuation = static_cast<unsigned char>(text[i + j]);
            if ((continuation & 0xC0) != 0x80) { valid = false; break; }
            value = (value << 6) | (continuation & 0x3F);
        }
        if (!valid || (length == 2 && value < 0x80) || (length == 3 && value < 0x800) ||
            (length == 4 && value < 0x10000) || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
            value = c; length = 1;
        }
        out.push_back({value, i, length}); i += length;
    }
    return out;
}

