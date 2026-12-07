#include "deployer_core.hpp"

#include <iostream>
#include <cmath>
#include <set>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

// ============================================================
// MAIN
// ============================================================

int main(int argc, char* argv[]) {
    setupEnvironment();
    
    std::cout << "\n";
    std::cout << "============================================================\n";
    std::cout << "                 D E P L O Y E R   v7.0                      \n";
    std::cout << "   (DPL v5.1, PATCH support)                  \n";
    std::cout << "   (Backup system, Log protocol, Syntax validation)         \n";
    std::cout << "   (Search modes: EXACT, IGNORE_WS, FUZZY)                   \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "Current directory: " << getCurrentDir() << "\n";
#ifdef _WIN32
    std::cout << "Code page: " << GetConsoleOutputCP() << "\n";
#else
    std::cout << "Code page: UTF-8 (process locale)\n";
#endif
    std::cout << "Locale: " << getCurrentLocale() << "\n\n";
    
    if (argc < 2) {
        std::cout << "Usage: deployer.exe <script_file> [--debug] [--strict]\n";
        std::cout << "Example: deployer.exe example.dpl\n\n";
        return 0;
    }
    
    std::string scriptFile = argv[1];
    bool debugMode = false;
    bool strictMode = false;
    
    for (int i = 2; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--debug") debugMode = true;
        if (arg == "--strict") strictMode = true;
    }
    
    std::cout << "Script file: " << scriptFile << "\n";
    std::cout << "Debug mode: " << (debugMode ? "ON" : "OFF") << "\n";
    std::cout << "Strict mode: " << (strictMode ? "ON" : "OFF") << "\n\n";
    
    FileReadResult readResult = readScriptLines(scriptFile, debugMode);
    if (!readResult.success) {
        std::cout << "ERROR: Failed to read script " << scriptFile << ": "
                  << readResult.error << std::endl;
        return 1;
    }
    std::vector<std::string>& lines = readResult.lines;
    if (lines.empty()) {
        std::cout << "ERROR: Script file is empty" << std::endl;
        return 1;
    }

    std::cout << "Read " << lines.size() << " lines from script\n\n";
    
    std::string sessionTimestamp;
    for (const auto& l : lines) {
        if (l.empty()) continue;
        ParsedCommand cmd = parseCommandLine(l, debugMode);
        if (cmd.valid && !cmd.isClosing && (cmd.type == "DIR" || cmd.type == "FILE" || cmd.type == "PATCH")) {
            sessionTimestamp = cmd.timestamp;
            if (debugMode) std::cout << "  [DEBUG] Session timestamp: " << sessionTimestamp << std::endl;
            break;
        }
    }
    
    if (sessionTimestamp.empty()) {
        std::cout << "ERROR: No valid timestamp markers found!" << std::endl;
        std::cout << "Expected format: <@DIR@ YYYYMMDDHHMMSS path>, <@FILE@ YYYYMMDDHHMMSS path>, or <@PATCH@ YYYYMMDDHHMMSS path>" << std::endl;
        return 1;
    }
    
    std::cout << "Session timestamp: " << sessionTimestamp << std::endl;
    std::cout << "Processing only commands with this timestamp\n\n";
    
    if (!validateTagPairing(lines, sessionTimestamp, debugMode)) {
        std::cout << "ERROR: Script validation failed. Aborting deployment.\n";
        std::cout << "Please fix the errors above and try again.\n";
        return 1;
    }
    
    std::set<std::string> backedUpFiles;
    
    std::vector<Command> commands;
    std::vector<PatchInfo> patches;
    ParserState state = ParserState::IDLE;
    
    std::string currentFilePath, currentFileTimestamp;
    std::vector<std::string> currentFileContent;
    
    PatchCommand currentPatch;
    std::string currentPatchTimestamp;
    std::string currentSearchText, currentReplaceText, currentOccurrenceSpec;
    SearchMode currentMode = SearchMode::EXACT;
    float currentFuzzyThreshold = 0.5f;
    bool inSearch = false;
    bool inReplace = false;
    bool searchHasLine = false;
    bool replaceHasLine = false;
    bool currentPatchHasSearchDirective = false;
    bool currentPatchHasReplaceDirective = false;
    bool currentPatchHasOccurrenceDirective = false;
    bool currentPatchHasModeDirective = false;
    bool currentPatchHasThresholdDirective = false;
    bool directiveParsingValid = true;

    auto validateCurrentPatch = [&]() {
        bool valid = true;
        auto report = [&](const std::string& message) {
            std::cout << "  [ERROR] PATCH '" << currentPatch.path << "': " << message << std::endl;
            valid = false;
        };
        if (!currentPatchHasSearchDirective) report("missing SEARCH directive");
        else if (currentSearchText.empty()) report("SEARCH text must not be empty");
        if (!currentPatchHasOccurrenceDirective) report("missing OCCURRENCE directive");
        else if (!isValidOccurrence(currentOccurrenceSpec)) report("invalid OCCURRENCE spec: " + currentOccurrenceSpec);
        if (!currentPatchHasReplaceDirective) report("missing REPLACE directive");
        if (currentPatchHasThresholdDirective && currentMode != SearchMode::FUZZY)
            report("FUZZY_THRESHOLD requires MODE: FUZZY");
        directiveParsingValid = directiveParsingValid && valid;
    };

    for (const auto& line : lines) {
        ParsedCommand cmd = parseCommandLine(line, debugMode);
        
        if (debugMode && state != ParserState::IDLE) {
            std::cout << "  [DEBUG] State=" << int(state) << " | Line: " << line << std::endl;
        }
        
        switch (state) {
            case ParserState::IDLE:
                if (cmd.valid && cmd.timestamp == sessionTimestamp && !cmd.isClosing) {
                    if (cmd.type == "DIR") {
                        commands.push_back({"DIR", cmd.path, {}, cmd.timestamp});
                        if (debugMode) std::cout << "  [DIR] " << cmd.path << std::endl;
                    } else if (cmd.type == "FILE") {
                        currentFilePath = cmd.path;
                        currentFileTimestamp = cmd.timestamp;
                        currentFileContent.clear();
                        state = ParserState::IN_FILE;
                        if (debugMode) std::cout << "  [FILE START] " << cmd.path << std::endl;
                    } else if (cmd.type == "PATCH") {
                        currentPatch.path = cmd.path;
                        currentPatchTimestamp = cmd.timestamp;
                        currentSearchText.clear();
                        currentReplaceText.clear();
                        currentOccurrenceSpec.clear();
                        currentMode = SearchMode::EXACT;
                        currentFuzzyThreshold = 0.5f;
                        inSearch = false;
                        inReplace = false;
                        searchHasLine = false;
                        replaceHasLine = false;
                        currentPatchHasSearchDirective = false;
                        currentPatchHasReplaceDirective = false;
                        currentPatchHasOccurrenceDirective = false;
                        currentPatchHasModeDirective = false;
                        currentPatchHasThresholdDirective = false;
                        state = ParserState::IN_PATCH;
                        if (debugMode) std::cout << "  [PATCH START] " << cmd.path << std::endl;
                    }
                }
                break;
                
            case ParserState::IN_FILE:
                if (cmd.valid && cmd.isClosing && cmd.type == "ENDFILE" && cmd.timestamp == sessionTimestamp) {
                    if (cmd.timestamp != currentFileTimestamp) {
                        std::cout << "  [ERROR] ENDFILE timestamp mismatch! Expected: " 
                                  << currentFileTimestamp << ", got: " << cmd.timestamp << std::endl;
                        if (strictMode) return 1;
                    }
                    commands.push_back({"FILE", currentFilePath, currentFileContent, currentFileTimestamp});
                    state = ParserState::IDLE;
                    if (debugMode) std::cout << "  [FILE END] " << currentFilePath << std::endl;
                } else {
                    currentFileContent.push_back(line);
                }
                break;
                
            case ParserState::IN_PATCH:
                {
                    std::string trimmedLine = line;
                    while (!trimmedLine.empty() && (trimmedLine.front() == ' ' || trimmedLine.front() == '\t')) {
                        trimmedLine.erase(0, 1);
                    }
                    
                    if (cmd.valid && cmd.isClosing && cmd.type == "ENDPATCH" && cmd.timestamp == sessionTimestamp) {
                        if (cmd.timestamp != currentPatchTimestamp) {
                            std::cout << "  [ERROR] ENDPATCH timestamp mismatch! Expected: " 
                                      << currentPatchTimestamp << ", got: " << cmd.timestamp << std::endl;
                            if (strictMode) return 1;
                        }
                        validateCurrentPatch();
                        currentPatch.searchText = currentSearchText;
                        currentPatch.occurrenceSpec = currentOccurrenceSpec;
                        currentPatch.replaceText = currentReplaceText;
                        currentPatch.mode = currentMode;
                        currentPatch.fuzzyThreshold = currentFuzzyThreshold;
                        patches.push_back({currentPatch.path, currentPatch, currentPatchTimestamp});
                        state = ParserState::IDLE;
                        if (debugMode) std::cout << "  [PATCH END] " << currentPatch.path << std::endl;
                    } 
                    else if (startsWith(trimmedLine, "SEARCH:")) {
                        if (currentPatchHasSearchDirective) {
                            std::cout << "  [ERROR] Duplicate SEARCH directive in PATCH: " << currentPatch.path << std::endl;
                            directiveParsingValid = false;
                        }
                        currentPatchHasSearchDirective = true;
                        currentSearchText.clear();
                        searchHasLine = false;
                        inSearch = true;
                        inReplace = false;
                        if (debugMode) std::cout << "  [PATCH] SEARCH block started" << std::endl;
                    }
                    else if (startsWith(trimmedLine, "OCCURRENCE:")) {
                        if (currentPatchHasOccurrenceDirective) {
                            std::cout << "  [ERROR] Duplicate OCCURRENCE directive in PATCH: " << currentPatch.path << std::endl;
                            directiveParsingValid = false;
                        }
                        currentPatchHasOccurrenceDirective = true;
                        inSearch = false;
                        inReplace = false;
                        currentOccurrenceSpec = trimmedLine.substr(11);
                        while (!currentOccurrenceSpec.empty() && 
                               (currentOccurrenceSpec.front() == ' ' || currentOccurrenceSpec.front() == '\t')) {
                            currentOccurrenceSpec.erase(0, 1);
                        }
                        if (!isValidOccurrence(currentOccurrenceSpec)) {
                            std::cout << "  [ERROR] Invalid OCCURRENCE spec: " << currentOccurrenceSpec << std::endl;
                            directiveParsingValid = false;
                        }
                        if (debugMode) std::cout << "  [PATCH] OCCURRENCE: " << currentOccurrenceSpec << std::endl;
                    }
                    else if (startsWith(trimmedLine, "REPLACE:")) {
                        if (currentPatchHasReplaceDirective) {
                            std::cout << "  [ERROR] Duplicate REPLACE directive in PATCH: " << currentPatch.path << std::endl;
                            directiveParsingValid = false;
                        }
                        currentPatchHasReplaceDirective = true;
                        currentReplaceText.clear();
                        replaceHasLine = false;
                        inSearch = false;
                        inReplace = true;
                        if (debugMode) std::cout << "  [PATCH] REPLACE block started" << std::endl;
                    }
                    else if (startsWith(trimmedLine, "MODE:")) {
                        if (currentPatchHasModeDirective) {
                            std::cout << "  [ERROR] Duplicate MODE directive in PATCH: " << currentPatch.path << std::endl;
                            directiveParsingValid = false;
                        }
                        currentPatchHasModeDirective = true;
                        inSearch = false;
                        inReplace = false;
                        std::string value = trimmedLine.substr(5);
                        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
                            value.erase(0, 1);
                        }
                        if (value == "EXACT") currentMode = SearchMode::EXACT;
                        else if (value == "IGNORE_WS") currentMode = SearchMode::IGNORE_WS;
                        else if (value == "FUZZY") currentMode = SearchMode::FUZZY;
                        else {
                            std::cout << "  [ERROR] Invalid PATCH MODE: " << value << std::endl;
                            directiveParsingValid = false;
                        }
                        if (debugMode) std::cout << "  [PATCH] MODE: " << value << std::endl;
                    }
                    else if (startsWith(trimmedLine, "FUZZY_THRESHOLD:")) {
                        if (currentPatchHasThresholdDirective) {
                            std::cout << "  [ERROR] Duplicate FUZZY_THRESHOLD directive in PATCH: " << currentPatch.path << std::endl;
                            directiveParsingValid = false;
                        }
                        currentPatchHasThresholdDirective = true;
                        inSearch = false;
                        inReplace = false;
                        std::string value = trimmedLine.substr(16);
                        try {
                            size_t parsedLength = 0;
                            const float parsed = std::stof(value, &parsedLength);
                            while (parsedLength < value.size() &&
                                   std::isspace(static_cast<unsigned char>(value[parsedLength]))) {
                                ++parsedLength;
                            }
                            if (parsedLength != value.size() || !std::isfinite(parsed) ||
                                parsed < 0.0f || parsed > 1.0f) {
                                throw std::invalid_argument("threshold must be a finite number from 0.0 to 1.0");
                            }
                            currentFuzzyThreshold = parsed;
                            if (debugMode) std::cout << "  [PATCH] FUZZY_THRESHOLD: " << currentFuzzyThreshold << std::endl;
                        } catch (const std::exception& e) {
                            std::cout << "  [ERROR] Invalid FUZZY_THRESHOLD '" << value
                                      << "': " << e.what() << std::endl;
                            directiveParsingValid = false;
                        }
                    }
                    else if (inSearch) {
                        if (searchHasLine) currentSearchText += "\n";
                        currentSearchText += line;
                        searchHasLine = true;
                    }
                    else if (inReplace) {
                        if (replaceHasLine) currentReplaceText += "\n";
                        currentReplaceText += line;
                        replaceHasLine = true;
                    }
                }
                break;
        }
    }
    
    if (state == ParserState::IN_FILE) {
        std::cout << "  [WARNING] Unclosed FILE block: " << currentFilePath << std::endl;
        commands.push_back({"FILE", currentFilePath, currentFileContent, currentFileTimestamp});
    }
    if (state == ParserState::IN_PATCH) {
        std::cout << "  [WARNING] Unclosed PATCH block: " << currentPatch.path << std::endl;
        directiveParsingValid = false;
        validateCurrentPatch();
        currentPatch.searchText = currentSearchText;
        currentPatch.occurrenceSpec = currentOccurrenceSpec;
        currentPatch.replaceText = currentReplaceText;
        currentPatch.mode = currentMode;
        currentPatch.fuzzyThreshold = currentFuzzyThreshold;
        patches.push_back({currentPatch.path, currentPatch, currentPatchTimestamp});
    }
    
    if (!directiveParsingValid) {
        std::cout << "ERROR: Invalid PATCH directive(s). No deployment changes were made.\n";
        return 1;
    }

    // Do not create even the deployment log until the complete script has
    // passed structural and directive validation.
    std::string logFilePath = "backup/" + sessionTimestamp + "/deploy.log";
    size_t logPos = logFilePath.find_last_of("/\\");
    if (logPos != std::string::npos) {
        std::string logDir = logFilePath.substr(0, logPos);
        if (!createDirectory(logDir)) {
            std::cout << "ERROR: Cannot create deployment log directory.\n";
            return 1;
        }
    }

    // Use the same descriptor/handle-relative no-follow path as later log
    // appends. A plain ofstream here could follow a pre-existing leaf symlink.
    const std::string logHeader = "DEPLOYMENT SESSION: " + sessionTimestamp +
        " | Working directory: " + getCurrentDir() + " | Script: " + scriptFile;
    if (!writeToLog(sessionTimestamp, "SESSION_STARTED", logHeader)) {
        std::cout << "ERROR: Cannot safely create deployment log.\n";
        return 1;
    }

    std::cout << "Commands found: " << commands.size() << " (DIR/FILE)" << std::endl;
    std::cout << "Patches found: " << patches.size() << " (PATCH)" << std::endl;
    std::cout << "\n============================================================\n";
    std::cout << "                 EXECUTING COMMANDS                         \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "--- STEP 1: Creating directories ---\n" << std::endl;
    int dirCount = 0, fileCount = 0, patchCount = 0;
    std::vector<std::string> createdDirs, createdFiles, failedDirs, failedFiles, failedPatches;
    
    for (const auto& cmd : commands) {
        if (cmd.type == "DIR") {
            if (createDirectory(cmd.path)) {
                dirCount++;
                createdDirs.push_back(cmd.path);
            } else {
                failedDirs.push_back(cmd.path);
                if (strictMode) goto summary;
            }
        }
    }

    std::cout << "\n--- STEP 2: Creating files ---\n" << std::endl;
    for (const auto& cmd : commands) {
        if (cmd.type == "FILE") {
            if (createFile(cmd.path, cmd.content, sessionTimestamp, backedUpFiles)) {
                fileCount++;
                createdFiles.push_back(cmd.path);
            } else {
                failedFiles.push_back(cmd.path);
                if (strictMode) goto summary;
            }
        }
    }
    
    std::cout << "\n--- STEP 3: Applying patches ---\n" << std::endl;
    for (const auto& p : patches) {
        std::cout << "  [PATCH] Processing: " << p.path << std::endl;
        if (applyPatch(p.path, p.patch, sessionTimestamp, backedUpFiles, debugMode)) {
            patchCount++;
        } else {
            failedPatches.push_back(p.path);
            if (strictMode) goto summary;
        }
    }
    
summary:
    std::cout << "\n============================================================\n";
    std::cout << "                    SUMMARY REPORT                          \n";
    std::cout << "============================================================\n\n";
    
    std::cout << "STATISTICS:\n";
    std::cout << "  Directories: " << dirCount << " created, " << failedDirs.size() << " failed\n";
    std::cout << "  Files:       " << fileCount << " created, " << failedFiles.size() << " failed\n";
    std::cout << "  Patches:     " << patchCount << " applied, " << failedPatches.size() << " failed\n";
    
    if (!backedUpFiles.empty()) {
        std::cout << "  Backups:     " << backedUpFiles.size() << " files saved to backup/" << sessionTimestamp << "/\n";
    }
    std::cout << "\n";
    
    if (!createdDirs.empty()) {
        std::cout << "CREATED DIRECTORIES (" << createdDirs.size() << "):\n";
        for (const auto& dir : createdDirs) std::cout << "  - " << dir << "\n";
        std::cout << "\n";
    }
    
    if (!createdFiles.empty()) {
        std::cout << "CREATED FILES (" << createdFiles.size() << "):\n";
        for (const auto& file : createdFiles) std::cout << "  - " << file << "\n";
        std::cout << "\n";
    }
    
    if (!failedDirs.empty()) {
        std::cout << "FAILED DIRECTORIES (" << failedDirs.size() << "):\n";
        for (const auto& dir : failedDirs) std::cout << "  - " << dir << "\n";
        std::cout << "\n";
    }
    
    if (!failedFiles.empty()) {
        std::cout << "FAILED FILES (" << failedFiles.size() << "):\n";
        for (const auto& file : failedFiles) std::cout << "  - " << file << "\n";
        std::cout << "\n";
    }
    
    if (!failedPatches.empty()) {
        std::cout << "FAILED PATCHES (" << failedPatches.size() << "):\n";
        for (const auto& patch : failedPatches) std::cout << "  - " << patch << "\n";
        std::cout << "\n";
    }
    
    if (!backedUpFiles.empty()) {
        std::cout << "BACKUP LOCATION: backup/" << sessionTimestamp << "/\n";
        std::cout << "LOG FILE: backup/" << sessionTimestamp << "/deploy.log\n";
        std::cout << "To restore: copy files from backup folder to original locations\n\n";
    }
    
    const bool allSuccess = failedDirs.empty() && failedFiles.empty() && failedPatches.empty();
    const bool noChanges = dirCount == 0 && fileCount == 0 && patchCount == 0;
    const std::string deploymentStatus = !allSuccess ? "PARTIAL" : (noChanges ? "NO_CHANGES" : "SUCCESS");

    // A compact, machine-readable one-line summary is appended after all
    // operations. Detailed per-file events remain in the same deploy.log.
    const std::string summary =
        "status=" + deploymentStatus +
        ";strict=" + std::string(strictMode ? "true" : "false") +
        ";directories_succeeded=" + std::to_string(dirCount) +
        ";directories_failed=" + std::to_string(failedDirs.size()) +
        ";files_succeeded=" + std::to_string(fileCount) +
        ";files_failed=" + std::to_string(failedFiles.size()) +
        ";patches_applied=" + std::to_string(patchCount) +
        ";patches_failed=" + std::to_string(failedPatches.size()) +
        ";backups=" + std::to_string(backedUpFiles.size());
    const bool summaryLogged = writeToLog(sessionTimestamp, "SESSION_SUMMARY", summary);

    if (noChanges && allSuccess) {
        std::cout << "DEPLOYMENT COMPLETED: NOTHING WAS CREATED\n";
    } else {
        std::cout << "DEPLOYMENT COMPLETED: " << (allSuccess ? "SUCCESS" : "PARTIAL") << "\n";
    }
    std::cout << "LOG FILE: backup/" << sessionTimestamp << "/deploy.log\n";
    if (!summaryLogged) {
        std::cout << "WARNING: Deployment summary could not be written to the log.\n";
    }

    return (allSuccess && summaryLogged) ? 0 : 1;
}