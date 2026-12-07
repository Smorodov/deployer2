#ifndef DEPLOYER_CORE_HPP
#define DEPLOYER_CORE_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class ParserState { IDLE, IN_FILE, IN_PATCH };
enum class SearchMode { EXACT, IGNORE_WS, FUZZY };

struct PatchCommand {
    std::string path;
    std::string searchText;
    std::string occurrenceSpec;
    std::string replaceText;
    SearchMode mode = SearchMode::EXACT;
    float fuzzyThreshold = 0.5f;
};
struct Command {
    std::string type;
    std::string path;
    std::vector<std::string> content;
    std::string timestamp;
};
struct PatchInfo { std::string path; PatchCommand patch; std::string timestamp; };
struct ParsedCommand {
    std::string type; std::string timestamp; std::string path;
    bool valid = false; bool isClosing = false;
};
struct ScriptError { int lineNumber; std::string message; std::string line; };
struct FuzzyMatchResult { size_t start; size_t end; bool found; };
enum class FileEncoding { UTF8, UTF16LE, UTF16BE };
struct FileReadResult {
    bool success = false; FileEncoding encoding = FileEncoding::UTF8;
    std::vector<std::string> lines; std::string error;
};
struct Utf8Unit { unsigned value; size_t byteOffset; size_t byteLength; };
struct BuiltinFuzzyMatch {
    bool found = false; size_t byteStart = 0; size_t byteLength = 0; double score = 1.0;
};

fs::path pathFromUtf8(const std::string& value);
void setupEnvironment();
std::string getCurrentLocale();
bool isValidOccurrence(const std::string& spec);
bool hasForbiddenChars(const std::string& path);
bool fileExists(const std::string& path);
FileReadResult readScriptLines(const std::string& filename, bool debug = false);
std::string normalizePath(const std::string& path);
std::string getCurrentDir();
bool directoryExists(const std::string& path);
bool createDirectory(const std::string& path);
bool writeToLog(const std::string& sessionTimestamp, const std::string& action, const std::string& filePath);
bool writeFileAtomically(const std::string& filePath, const std::string& content,
                         const std::string& sessionTimestamp, std::string& errorMessage);
bool backupFile(const std::string& filePath, const std::string& sessionTimestamp,
                std::set<std::string>& backedUpFiles, std::string* capturedContent = nullptr);
std::vector<FuzzyMatchResult> findAllIgnoreWhitespace(const std::string& text, const std::string& pattern);
ParsedCommand parseCommandLine(const std::string& line, bool debugMode = false);
bool startsWith(const std::string& str, const std::string& prefix);
bool validateScriptSyntax(const std::vector<std::string>& lines, const std::string& sessionTimestamp,
                          bool debugMode, std::vector<ScriptError>& errors);
bool validateTagPairing(const std::vector<std::string>& lines, const std::string& sessionTimestamp, bool debugMode);
std::vector<int> parseOccurrence(const std::string& spec, int maxOccurrence, bool debug = false);
std::vector<Utf8Unit> decodeUtf8Units(const std::string& text);
bool applyPatch(const std::string& filePath, const PatchCommand& patch,
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles, bool debug = false);
bool createFile(const std::string& path, const std::vector<std::string>& content,
                const std::string& sessionTimestamp, std::set<std::string>& backedUpFiles);

#endif
