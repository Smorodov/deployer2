#include "../deployer_core.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

#include <atomic>
#include <chrono>
#include <thread>
#include <cstdlib>

namespace {

struct TestWorkspace {
    fs::path previous;
    fs::path root;

    TestWorkspace() : previous(fs::current_path()) {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("deployer-stage9-" + std::to_string(nonce));
        fs::create_directories(root);
        fs::current_path(root);
    }

    ~TestWorkspace() {
        std::error_code ec;
        fs::current_path(previous, ec);
        fs::remove_all(root, ec);
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool noTemporaryFiles(const fs::path& directory, const std::string& marker) {
    if (!fs::exists(directory)) return true;
    for (const auto& entry : fs::recursive_directory_iterator(directory)) {
        if (entry.path().filename().string().find(marker) != std::string::npos) return false;
    }
    return true;
}

bool testAtomicWriteAndEmptyFile() {
    bool ok = true;
    std::string error;
    ok &= expect(writeFileAtomically("target.bin", std::string("A\0B", 3), "write-test", error),
                 "atomic write should accept binary content");
    ok &= expect(readFile("target.bin") == std::string("A\0B", 3), "binary content must be exact");
    error.clear();
    ok &= expect(writeFileAtomically("target.bin", "", "empty-test", error),
                 "atomic write should accept empty content");
    ok &= expect(fs::exists("target.bin") && fs::file_size("target.bin") == 0,
                 "empty write must publish a zero-byte file");
    ok &= expect(noTemporaryFiles(".", ".deployer-tmp-"), "successful writes must not leave temp files");
    return ok;
}

bool testTemporaryNameCollision() {
    bool ok = true;
    std::ofstream("collision.txt.deployer-tmp-collision-0", std::ios::binary) << "do-not-touch";
    std::string error;
    ok &= expect(writeFileAtomically("collision.txt", "complete", "collision", error),
                 "writer must retry when its first temporary name already exists");
    ok &= expect(readFile("collision.txt.deployer-tmp-collision-0") == "do-not-touch",
                 "pre-existing temporary-name collision must remain untouched");
    ok &= expect(readFile("collision.txt") == "complete", "retry must publish complete target content");
    std::error_code cleanupError;
    fs::remove("collision.txt.deployer-tmp-collision-0", cleanupError);
    return ok;
}

bool testReplacementFailurePreservesTarget() {
    fs::create_directory("target-directory");
    std::ofstream("target-directory/keep.txt") << "keep";
    std::string error;
    const bool result = writeFileAtomically("target-directory", "replacement", "replace-fail", error);
    const bool ok = expect(!result, "replacing a directory must fail") &&
                    expect(readFile("target-directory/keep.txt") == "keep",
                           "failed replacement must preserve directory contents") &&
                    expect(noTemporaryFiles(".", ".deployer-tmp-"),
                           "failed replacement must clean its temporary file");
    return ok;
}

bool testBackupDoesNotOverwriteExistingBackup() {
    bool ok = true;
    fs::create_directories("backup/session/source");
    std::ofstream("source.txt", std::ios::binary) << "new-source";
    std::ofstream("backup/session/source.txt", std::ios::binary) << "older-backup";
    std::set<std::string> backedUp;
    const bool result = backupFile("source.txt", "session", backedUp);
    ok &= expect(!result, "backup must fail rather than overwrite an existing backup");
    ok &= expect(readFile("backup/session/source.txt") == "older-backup",
                 "existing backup content must remain unchanged");
    ok &= expect(backedUp.find("source.txt") == backedUp.end(),
                 "failed backup must not be marked as completed");
    ok &= expect(noTemporaryFiles("backup", ".deployer-backup-tmp-"),
                 "failed backup publication must clean temporary copy");
    return ok;
}

bool testBackupSuccessAndDeduplication() {
    bool ok = true;
    fs::create_directories("source-dir");
    std::ofstream("source-dir/data.txt", std::ios::binary) << "snapshot";
    std::set<std::string> backedUp;
    std::string captured;
    ok &= expect(backupFile("source-dir/data.txt", "success-session", backedUp, &captured),
                 "first backup should succeed");
    ok &= expect(readFile("backup/success-session/source-dir/data.txt") == "snapshot",
                 "published backup must contain the complete source");
    ok &= expect(captured == "snapshot",
                 "captured PATCH content must be exactly the bytes copied into the backup");
    std::ofstream("source-dir/data.txt", std::ios::binary | std::ios::trunc) << "updated";
    captured.clear();
    ok &= expect(backupFile("source-dir/data.txt", "success-session", backedUp, &captured),
                 "repeat backup should remain deduplicated while securely reading the current file");
    ok &= expect(captured == "updated",
                 "later PATCH must read the current file through a safe handle after backup deduplication");
    ok &= expect(readFile("backup/success-session/source-dir/data.txt") == "snapshot",
                 "deduplicated backup must preserve the original pre-deployment snapshot");
    ok &= expect(noTemporaryFiles("backup", ".deployer-backup-tmp-"),
                 "successful backup must not leave temporary copies");
    return ok;
}

bool testLogSuccessAndFailure() {
    bool ok = true;
    ok &= expect(writeToLog("log-session", "CREATED", "alpha.txt"), "log append should succeed");
    ok &= expect(readFile("backup/log-session/deploy.log") == "[CREATED] alpha.txt\n",
                 "log should contain the exact entry");
    fs::create_directories("backup");
    std::ofstream("backup/blocked-log") << "block";
    // A regular file at the required backup/session path blocks directory creation.
    ok &= expect(!writeToLog("blocked-log", "PATCHED", "beta.txt"),
                 "log write must report an unusable log directory");
    return ok;
}

bool testLogLeafSymlinkRejected() {
    bool ok = true;
    const fs::path outside = fs::temp_directory_path() /
        ("deployer-log-outside-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(outside);
    const fs::path outsideTarget = outside / "victim.txt";
    std::ofstream(outsideTarget, std::ios::binary) << "must-stay-unchanged";
    fs::create_directories("backup/log-leaf-link");
    const fs::path link = fs::current_path() / "backup/log-leaf-link/deploy.log";
    std::error_code ec;
#ifdef _WIN32
    const std::string command = "cmd.exe /d /c mklink \"" + link.string() + "\" \"" +
        outsideTarget.string() + "\" >NUL 2>&1";
    const bool linkCreated = std::system(command.c_str()) == 0;
#else
    fs::create_symlink(outsideTarget, link, ec);
    const bool linkCreated = !ec;
#endif
    if (!linkCreated) {
        std::cout << "  [SKIP] file symlink creation unavailable for log leaf test\n";
        fs::remove_all(outside);
        return true;
    }
    ok &= expect(!writeToLog("log-leaf-link", "ATTACK", "outside-target"),
                 "log writer must reject a symlink at the final log filename");
    ok &= expect(readFile(outsideTarget) == "must-stay-unchanged",
                 "rejected log symlink must not truncate or modify its external target");
    fs::remove(link, ec);
    fs::remove_all(outside, ec);
    return ok;
}


fs::path workspaceOutsidePath();

bool testWorkspaceContainmentAndSymlinkEscape() {
    bool ok = true;
    const fs::path outside = workspaceOutsidePath();
    std::error_code ec;
    fs::create_directories(outside, ec);
    if (ec) return expect(false, "outside test directory must be created");

    std::string error;
    const fs::path absoluteTarget = outside / "absolute-escape.txt";
    ok &= expect(!writeFileAtomically(absoluteTarget.u8string(), "blocked", "absolute", error),
                 "absolute write target must be rejected");
    ok &= expect(!fs::exists(absoluteTarget), "absolute rejection must not create outside file");

    const fs::path link = fs::current_path() / "outside-link";
    ec.clear();
#ifdef _WIN32
    // A junction does not require the elevated symlink privilege and exercises
    // the Windows reparse-point case used by ordinary directory junctions.
    const std::string junctionCommand = "cmd.exe /d /c mklink /J \"" + link.string() +
        "\" \"" + outside.string() + "\" >NUL 2>&1";
    const bool linkCreated = std::system(junctionCommand.c_str()) == 0;
#else
    fs::create_directory_symlink(outside, link, ec);
    const bool linkCreated = !ec;
#endif
    if (linkCreated) {
        error.clear();
        const bool escapedWriteSucceeded = writeFileAtomically(
            "outside-link/through-link.txt", "blocked", "symlink", error);
        if (escapedWriteSucceeded) {
            std::cerr << "  [SECURITY] Unexpectedly accepted linked path\n";
        } else if (!error.empty()) {
            std::cout << "  [SECURITY] Linked path rejected: " << error << "\n";
        }
        ok &= expect(!escapedWriteSucceeded,
                     "directory symlink or junction escape must be rejected");
        ok &= expect(!fs::exists(outside / "through-link.txt"),
                     "link escape rejection must not create outside file");
        std::error_code removeError;
        fs::remove(link, removeError);
    } else {
        std::cout << "  [SKIP] directory symlink/junction creation unavailable\n";
    }

    fs::remove_all(outside, ec);
    return ok;
}

fs::path workspaceOutsidePath() {
    return fs::temp_directory_path() / ("deployer-outside-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}

#ifndef _WIN32
bool testDescriptorRelativeOperationsRejectSymlinkParents() {
    bool ok = true;
    std::error_code ec;
    fs::create_directories("real-directory");
    fs::create_directory_symlink("real-directory", "internal-directory-link", ec);
    if (ec) return expect(false, "internal symlink fixture must be created on POSIX");

    std::string error;
    const bool writeThroughLink = writeFileAtomically(
        "internal-directory-link/escaped.txt", "blocked", "internal-link", error);
    ok &= expect(!writeThroughLink,
                 "descriptor-relative write must reject symlink parents even inside workspace");
    ok &= expect(!fs::exists("real-directory/escaped.txt"),
                 "rejected symlink-parent write must not create a file in its target");

    std::ofstream("real-directory/source.txt", std::ios::binary) << "source";
    fs::create_symlink("real-directory/source.txt", "source-link", ec);
    if (!ec) {
        std::set<std::string> backedUp;
        ok &= expect(!backupFile("source-link", "symlink-source", backedUp),
                     "backup must open source without following a symbolic link");
        ok &= expect(!fs::exists("backup/symlink-source/source-link"),
                     "rejected linked source must not publish a backup");
    } else {
        ok &= expect(false, "file symlink fixture must be created on POSIX");
    }
    return ok;
}
#else
bool testWindowsHandleRelativeOperationsRejectJunctionParents() {
    bool ok = true;
    std::error_code ec;
    fs::create_directories("real-directory");
    std::ofstream("real-directory/source.txt", std::ios::binary) << "source";
    const fs::path junction = fs::current_path() / "internal-junction";
    const fs::path target = fs::current_path() / "real-directory";
    const std::string command = "cmd.exe /d /c mklink /J \"" + junction.string() +
                                "\" \"" + target.string() + "\" >NUL 2>&1";
    if (std::system(command.c_str()) != 0) {
        return expect(false, "internal junction fixture must be created on Windows");
    }

    std::string error;
    const bool writeThroughJunction = writeFileAtomically(
        "internal-junction/escaped.txt", "blocked", "internal-junction", error);
    ok &= expect(!writeThroughJunction,
                 "handle-relative write must reject junction parents inside workspace");
    ok &= expect(!fs::exists("real-directory/escaped.txt"),
                 "rejected junction write must not create a file in its target");
    ok &= expect(!createDirectory("internal-junction/new-directory"),
                 "directory creation must reject junction parents");
    std::set<std::string> backedUp;
    ok &= expect(!backupFile("internal-junction/source.txt", "junction-source", backedUp),
                 "backup must reject a source reached through a junction");
    std::error_code removeError;
    fs::remove(junction, removeError);
    return ok;
}
#endif

bool testConcurrentAtomicWriters() {
    std::atomic<bool> first{false};
    std::atomic<bool> second{false};
    std::thread a([&] { std::string e; first = writeFileAtomically("race.txt", std::string(200000, 'A'), "race", e); });
    std::thread b([&] { std::string e; second = writeFileAtomically("race.txt", std::string(200000, 'B'), "race", e); });
    a.join();
    b.join();
    const std::string result = readFile("race.txt");
    const bool complete = result == std::string(200000, 'A') || result == std::string(200000, 'B');
    return expect(first && second, "both concurrent writes should complete") &&
           expect(complete, "concurrent publication must leave one complete version, never mixed data") &&
           expect(noTemporaryFiles(".", ".deployer-tmp-"), "concurrent writes must clean temporary files");
}

} // namespace

int main() {
    TestWorkspace workspace;
    int passed = 0;
    int failed = 0;
    const struct { const char* name; bool (*run)(); } tests[] = {
        {"atomic_write_and_empty_file", testAtomicWriteAndEmptyFile},
        {"temporary_name_collision", testTemporaryNameCollision},
        {"replacement_failure_preserves_target", testReplacementFailurePreservesTarget},
        {"backup_does_not_overwrite_existing_backup", testBackupDoesNotOverwriteExistingBackup},
        {"backup_success_and_deduplication", testBackupSuccessAndDeduplication},
        {"log_success_and_failure", testLogSuccessAndFailure},
        {"log_leaf_symlink_rejected", testLogLeafSymlinkRejected},
        {"concurrent_atomic_writers", testConcurrentAtomicWriters},
        {"workspace_containment_and_symlink_escape", testWorkspaceContainmentAndSymlinkEscape},
#ifndef _WIN32
        {"descriptor_relative_symlink_parent_rejection", testDescriptorRelativeOperationsRejectSymlinkParents},
#else
        {"windows_handle_relative_junction_parent_rejection", testWindowsHandleRelativeOperationsRejectJunctionParents},
#endif
    };
    for (const auto& test : tests) {
        std::cout << "[TEST] " << test.name << std::noboolalpha << std::endl;
        if (test.run()) { ++passed; std::cout << "  PASS" << std::endl; }
        else { ++failed; std::cout << "  FAIL" << std::endl; }
    }
    std::cout << "STAGE9 RESULTS: PASSED=" << passed << " FAILED=" << failed << std::endl;
    return failed == 0 ? 0 : 1;
}
