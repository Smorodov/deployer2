#ifndef DEPLOYER_CONFIG_JSON_HPP
#define DEPLOYER_CONFIG_JSON_HPP

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace deployer_json {

// JSON RFC 8259 parser. The input is UTF-8 and is never silently repaired.
class Value {
public:
    enum class Type { Null, Boolean, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    std::string string;
    std::vector<Value> array;
    std::map<std::string, Value> object;

    bool contains(const std::string& key) const {
        return type == Type::Object && object.find(key) != object.end();
    }

    const Value& operator[](const std::string& key) const {
        static const Value nullValue;
        const auto it = object.find(key);
        return it == object.end() ? nullValue : it->second;
    }

    bool is_string() const { return type == Type::String; }
    bool is_boolean() const { return type == Type::Boolean; }
    bool is_array() const { return type == Type::Array; }

    template<class T> T get() const;

    std::vector<Value>::const_iterator begin() const { return array.begin(); }
    std::vector<Value>::const_iterator end() const { return array.end(); }
};

template<> inline std::string Value::get<std::string>() const { return string; }
template<> inline bool Value::get<bool>() const { return boolean; }

class Parser {
public:
    static constexpr std::size_t DefaultMaxDepth = 128;

    explicit Parser(const std::string& input, std::size_t maxDepth = DefaultMaxDepth)
        : input_(input), maxDepth_(maxDepth) {
        validateUtf8();
    }

    Value parse() {
        skipWhitespace();
        Value result = parseValue(0);
        skipWhitespace();
        if (position_ != input_.size()) fail("unexpected trailing data");
        return result;
    }

private:
    const std::string& input_;
    std::size_t position_ = 0;
    std::size_t maxDepth_;

    [[noreturn]] void fail(const char* message) const {
        throw std::runtime_error("JSON parse error at byte " +
                                 std::to_string(position_) + ": " + message);
    }

    static bool isContinuation(unsigned char c) {
        return (c & 0xC0u) == 0x80u;
    }

    void validateUtf8() const {
        std::size_t i = 0;
        while (i < input_.size()) {
            const auto c0 = static_cast<unsigned char>(input_[i]);
            if (c0 <= 0x7F) {
                ++i;
                continue;
            }

            std::size_t length = 0;
            unsigned char secondMin = 0x80;
            unsigned char secondMax = 0xBF;
            if (c0 >= 0xC2 && c0 <= 0xDF) {
                length = 2;
            } else if (c0 == 0xE0) {
                length = 3;
                secondMin = 0xA0; // no overlong encodings
            } else if ((c0 >= 0xE1 && c0 <= 0xEC) || (c0 >= 0xEE && c0 <= 0xEF)) {
                length = 3;
            } else if (c0 == 0xED) {
                length = 3;
                secondMax = 0x9F; // UTF-16 surrogate range is not Unicode scalar data
            } else if (c0 == 0xF0) {
                length = 4;
                secondMin = 0x90; // no overlong encodings
            } else if (c0 >= 0xF1 && c0 <= 0xF3) {
                length = 4;
            } else if (c0 == 0xF4) {
                length = 4;
                secondMax = 0x8F; // maximum U+10FFFF
            } else {
                throw std::runtime_error("JSON parse error at byte " +
                                         std::to_string(i) + ": invalid UTF-8 leading byte");
            }

            if (i + length > input_.size()) {
                throw std::runtime_error("JSON parse error at byte " +
                                         std::to_string(i) + ": truncated UTF-8 sequence");
            }
            const auto second = static_cast<unsigned char>(input_[i + 1]);
            if (second < secondMin || second > secondMax) {
                throw std::runtime_error("JSON parse error at byte " +
                                         std::to_string(i) + ": invalid UTF-8 sequence");
            }
            for (std::size_t j = 2; j < length; ++j) {
                if (!isContinuation(static_cast<unsigned char>(input_[i + j]))) {
                    throw std::runtime_error("JSON parse error at byte " +
                                             std::to_string(i + j) + ": invalid UTF-8 continuation byte");
                }
            }
            i += length;
        }
    }

    void skipWhitespace() {
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++position_;
            else break;
        }
    }

    bool take(char expected) {
        skipWhitespace();
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    unsigned parseHex4() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            if (position_ >= input_.size()) fail("short unicode escape");
            const char c = input_[position_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<unsigned>(c - 'A' + 10);
            else fail("invalid unicode escape");
        }
        return value;
    }

    static void appendUtf8(std::string& output, unsigned cp) {
        if (cp <= 0x7F) {
            output.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            output.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            output.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            output.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            output.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            output.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::string parseString() {
        if (!take('"')) fail("expected string");
        std::string output;
        while (position_ < input_.size()) {
            const auto c = static_cast<unsigned char>(input_[position_++]);
            if (c == '"') return output;
            if (c < 0x20) fail("control character in string");
            if (c != '\\') {
                output.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= input_.size()) fail("unfinished escape");
            const char escaped = input_[position_++];
            switch (escaped) {
                case '"': output.push_back('"'); break;
                case '\\': output.push_back('\\'); break;
                case '/': output.push_back('/'); break;
                case 'b': output.push_back('\b'); break;
                case 'f': output.push_back('\f'); break;
                case 'n': output.push_back('\n'); break;
                case 'r': output.push_back('\r'); break;
                case 't': output.push_back('\t'); break;
                case 'u': {
                    unsigned cp = parseHex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (position_ + 2 > input_.size() || input_[position_] != '\\' ||
                            input_[position_ + 1] != 'u') fail("missing low surrogate");
                        position_ += 2;
                        const unsigned low = parseHex4();
                        if (low < 0xDC00 || low > 0xDFFF) fail("invalid low surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        fail("unexpected low surrogate");
                    }
                    appendUtf8(output, cp);
                    break;
                }
                default: fail("invalid escape");
            }
        }
        fail("unterminated string");
    }

    Value parseValue(std::size_t depth) {
        skipWhitespace();
        if (position_ >= input_.size()) fail("expected value");
        const char c = input_[position_];

        if (c == '{' || c == '[') {
            if (depth >= maxDepth_) fail("maximum nesting depth exceeded");
            ++position_;
            const std::size_t childDepth = depth + 1;
            Value result;
            if (c == '{') {
                result.type = Value::Type::Object;
                skipWhitespace();
                if (take('}')) return result;
                while (true) {
                    skipWhitespace();
                    if (position_ >= input_.size() || input_[position_] != '"')
                        fail("expected object key");
                    std::string key = parseString();
                    if (!take(':')) fail("expected colon");
                    Value member = parseValue(childDepth);
                    const auto inserted = result.object.emplace(std::move(key), std::move(member));
                    if (!inserted.second) fail("duplicate object key");
                    if (take('}')) return result;
                    if (!take(',')) fail("expected comma or closing brace");
                }
            }

            result.type = Value::Type::Array;
            skipWhitespace();
            if (take(']')) return result;
            while (true) {
                result.array.push_back(parseValue(childDepth));
                if (take(']')) return result;
                if (!take(',')) fail("expected comma or closing bracket");
            }
        }

        if (c == '"') {
            Value result;
            result.type = Value::Type::String;
            result.string = parseString();
            return result;
        }
        if (input_.compare(position_, 4, "true") == 0) {
            position_ += 4;
            Value result; result.type = Value::Type::Boolean; result.boolean = true;
            return result;
        }
        if (input_.compare(position_, 5, "false") == 0) {
            position_ += 5;
            Value result; result.type = Value::Type::Boolean; result.boolean = false;
            return result;
        }
        if (input_.compare(position_, 4, "null") == 0) {
            position_ += 4;
            return Value{};
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();
        fail("invalid value");
    }

    Value parseNumber() {
        Value result;
        result.type = Value::Type::Number;
        const std::size_t start = position_;
        if (input_[position_] == '-') ++position_;
        if (position_ >= input_.size()) fail("incomplete number");
        if (input_[position_] == '0') {
            ++position_;
        } else if (input_[position_] >= '1' && input_[position_] <= '9') {
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9') ++position_;
        } else {
            fail("invalid integer part");
        }
        if (position_ < input_.size() && input_[position_] == '.') {
            ++position_;
            const std::size_t fractionStart = position_;
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9') ++position_;
            if (position_ == fractionStart) fail("empty fraction");
        }
        if (position_ < input_.size() && (input_[position_] == 'e' || input_[position_] == 'E')) {
            ++position_;
            if (position_ < input_.size() && (input_[position_] == '+' || input_[position_] == '-')) ++position_;
            const std::size_t exponentStart = position_;
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9') ++position_;
            if (position_ == exponentStart) fail("empty exponent");
        }
        result.string = input_.substr(start, position_ - start);
        return result;
    }
};

inline Value parse(const std::string& text, std::size_t maxDepth = Parser::DefaultMaxDepth) {
    return Parser(text, maxDepth).parse();
}

} // namespace deployer_json

#endif // DEPLOYER_CONFIG_JSON_HPP
