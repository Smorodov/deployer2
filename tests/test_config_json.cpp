#include "../config_json.hpp"

#include <cassert>
#include <string>

namespace {
void expectFailure(const std::string& input, const char* messagePart = nullptr) {
    bool failed = false;
    try {
        (void)deployer_json::parse(input);
    } catch (const std::exception& error) {
        failed = true;
        if (messagePart) assert(std::string(error.what()).find(messagePart) != std::string::npos);
    }
    assert(failed);
}
}

int main() {
    const auto value = deployer_json::parse(
        R"({"general":{"output":"файл.dpl","debug":true},"items":["a","b\nline","\u4E2D\u6587","\uD83D\uDE00"],"nothing":null})");
    assert(value.contains("general"));
    assert(value["general"]["output"].get<std::string>() == "файл.dpl");
    assert(value["general"]["debug"].get<bool>());
    assert(value["items"].is_array());
    assert(value["items"].array.size() == 4);
    assert(value["items"].array[1].get<std::string>() == "b\nline");
    assert(value["items"].array[2].get<std::string>() == "中文");
    assert(value["items"].array[3].get<std::string>() == "😀");
    assert(value.contains("nothing"));

    // Duplicate keys are rejected, including keys that become equal after escape decoding.
    expectFailure(R"({"key":1,"key":2})", "duplicate object key");
    expectFailure(R"({"a":1,"\u0061":2})", "duplicate object key");
    expectFailure(R"({"outer":{"x":1,"x":2}})", "duplicate object key");

    // JSON permits exactly four whitespace characters, not arbitrary C locale whitespace.
    expectFailure(std::string("\vnull"));
    expectFailure(std::string("\fnull"));

    // Raw UTF-8 must be well-formed Unicode scalar encoding.
    expectFailure(std::string("\"\xC0\xAF\""), "UTF-8"); // overlong
    expectFailure(std::string("\"\xE2\x82", 3), "truncated UTF-8");
    expectFailure(std::string("\"\xED\xA0\x80\""), "UTF-8"); // encoded surrogate
    expectFailure(std::string("\"\xF4\x90\x80\x80\""), "UTF-8"); // above U+10FFFF
    expectFailure(std::string("\"\xE2\x28\xA1\""), "UTF-8"); // bad continuation

    // The default maximum is 128 nested containers; caller can choose a smaller limit.
    std::string atLimit(128, '[');
    atLimit += '0';
    atLimit.append(128, ']');
    (void)deployer_json::parse(atLimit);
    std::string tooDeep(129, '[');
    tooDeep += '0';
    tooDeep.append(129, ']');
    expectFailure(tooDeep, "maximum nesting depth");
    bool customLimitRejected = false;
    try {
        (void)deployer_json::parse("[[0]]", 1);
    } catch (const std::exception&) {
        customLimitRejected = true;
    }
    assert(customLimitRejected);

    // Common malformed number and structure cases remain rejected.
    expectFailure("01");
    expectFailure("1.");
    expectFailure("1e+");
    expectFailure("[1,]");
    expectFailure("{\"a\":1,}");
    return 0;
}
