#include "test_registry.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

constexpr const char* kListOption = "--list";
constexpr const char* kAllOption = "--all";
constexpr const char* kCliExecutableName = "libuasset-cli";
constexpr const char* kOutputDirectoryEnv = "LIBUASSET_TEST_OUTPUT_DIR";
constexpr const char* kCliPathEnv = "LIBUASSET_CLI_PATH";
constexpr const char* kDefaultProgramName = "libuasset-tests";
constexpr const char* kOutputSuffix = ".out";
constexpr const char* kPackageSuffix = ".uasset";
constexpr const char* kGoldenFixturePackage = "/unit.golden_packages.out/f1.uasset";
constexpr const char* kGoldenFixtureSetupName = "unit.golden_packages";
constexpr const char* kGoldenFixtureKey = "golden_package_fixture";
constexpr char kWindowsQuote = '"';
constexpr char kWindowsBackslash = '\\';
constexpr int kSuccess = 0;
constexpr int kFailure = 1;
constexpr int kSignaledExitBase = 128;
constexpr int kExecFailureExitCode = 127;

/** Outcome of spawning one child process without a shell. */
struct ProcessResult {
    bool spawned = false;
    int exit_code = kFailure;
};

#if defined(_WIN32)
/** Quotes one argument following Windows CRT parsing rules. */
std::string QuoteWindowsArgument(const std::string& argument) {
    if (!argument.empty() &&
        argument.find_first_of(" \t\n\v\"") == std::string::npos) {
        return argument;
    }
    std::string quoted;
    quoted.push_back(kWindowsQuote);
    std::size_t backslash_count = 0U;
    for (const char character : argument) {
        if (character == kWindowsBackslash) {
            ++backslash_count;
            continue;
        }
        if (character == kWindowsQuote) {
            quoted.append(backslash_count * 2U + 1U, kWindowsBackslash);
            quoted.push_back(kWindowsQuote);
            backslash_count = 0U;
            continue;
        }
        quoted.append(backslash_count, kWindowsBackslash);
        backslash_count = 0U;
        quoted.push_back(character);
    }
    quoted.append(backslash_count * 2U, kWindowsBackslash);
    quoted.push_back(kWindowsQuote);
    return quoted;
}
#endif

/** Executes one program with arguments, inheriting standard streams. */
ProcessResult RunProcess(const std::vector<std::string>& arguments) {
    if (arguments.empty() || arguments[0].empty()) {
        std::fprintf(stderr, "cannot spawn an empty command\n");
        return ProcessResult{false, kFailure};
    }
    std::vector<std::string> storage = arguments;
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1U);
    for (std::string& argument : storage) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
#if defined(_WIN32)
    std::vector<std::string> quoted_arguments;
    quoted_arguments.reserve(storage.size());
    for (const std::string& argument : storage) {
        quoted_arguments.push_back(QuoteWindowsArgument(argument));
    }
    std::vector<char*> quoted_argv;
    quoted_argv.reserve(quoted_arguments.size() + 1U);
    for (std::string& argument : quoted_arguments) {
        quoted_argv.push_back(argument.data());
    }
    quoted_argv.push_back(nullptr);
    const std::intptr_t result = _spawnv(_P_WAIT, storage[0].c_str(), quoted_argv.data());
    if (result == static_cast<std::intptr_t>(-1)) {
        std::fprintf(stderr, "failed to spawn '%s': %s\n", storage[0].c_str(),
                     std::strerror(errno));
        return ProcessResult{false, kFailure};
    }
    return ProcessResult{true, static_cast<int>(result)};
#else
    const pid_t child = fork();
    if (child < 0) {
        std::fprintf(stderr, "failed to fork for '%s': %s\n", storage[0].c_str(),
                     std::strerror(errno));
        return ProcessResult{false, kFailure};
    }
    if (child == 0) {
        execv(storage[0].c_str(), argv.data());
        std::fprintf(stderr, "failed to execute '%s': %s\n", storage[0].c_str(),
                     std::strerror(errno));
        _exit(kExecFailureExitCode);
    }
    int status = 0;
    pid_t waited = waitpid(child, &status, 0);
    while (waited < 0 && errno == EINTR) {
        waited = waitpid(child, &status, 0);
    }
    if (waited < 0) {
        std::fprintf(stderr, "failed to wait for '%s': %s\n", storage[0].c_str(),
                     std::strerror(errno));
        return ProcessResult{false, kFailure};
    }
    if (WIFEXITED(status)) {
        return ProcessResult{true, WEXITSTATUS(status)};
    }
    if (WIFSIGNALED(status)) {
        return ProcessResult{true, kSignaledExitBase + WTERMSIG(status)};
    }
    return ProcessResult{true, kFailure};
#endif
}

/** Resolves the running test executable path for child spawning. */
std::filesystem::path DetermineExecutablePath(const char* argv0) {
#if defined(__linux__)
    std::error_code error;
    const std::filesystem::path resolved = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error && !resolved.empty()) {
        return resolved;
    }
#endif
    if (argv0 != nullptr && argv0[0] != '\0') {
        return std::filesystem::path(argv0);
    }
    return std::filesystem::path(kDefaultProgramName);
}

/** Resolves and creates the per-configuration test output directory. */
bool EnsureOutputDirectory(std::string& output_directory) {
    const char* const from_environment = std::getenv(kOutputDirectoryEnv);
    if (from_environment != nullptr && from_environment[0] != '\0') {
        output_directory = from_environment;
    } else {
        output_directory = LIBUASSET_TEST_OUTPUT_DIR;
    }
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(output_directory), error);
    if (error) {
        std::fprintf(stderr, "failed to create test output directory '%s': %s\n",
                     output_directory.c_str(), error.message().c_str());
        return false;
    }
    return true;
}

/** Verifies registry names are present and unique before running anything. */
bool ValidateRegistry() {
    const std::size_t count = libuasset_tests::GLibuassetTestEntryCount;
    for (std::size_t index = 0; index < count; ++index) {
        const libuasset_tests::TestEntry& entry = libuasset_tests::GLibuassetTestEntries[index];
        if (entry.name == nullptr || entry.name[0] == '\0') {
            std::fprintf(stderr, "test registry entry %zu has an empty name\n", index);
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            const libuasset_tests::TestEntry& candidate =
                libuasset_tests::GLibuassetTestEntries[previous];
            if (candidate.name != nullptr && std::strcmp(candidate.name, entry.name) == 0) {
                std::fprintf(stderr, "duplicate test registration: '%s'\n", entry.name);
                return false;
            }
        }
    }
    return true;
}

/** Returns every registered test sorted deterministically by name. */
std::vector<const libuasset_tests::TestEntry*> SortedTestEntries() {
    std::vector<const libuasset_tests::TestEntry*> entries;
    entries.reserve(libuasset_tests::GLibuassetTestEntryCount);
    for (std::size_t index = 0; index < libuasset_tests::GLibuassetTestEntryCount; ++index) {
        entries.push_back(&libuasset_tests::GLibuassetTestEntries[index]);
    }
    std::sort(entries.begin(), entries.end(),
              [](const libuasset_tests::TestEntry* left,
                 const libuasset_tests::TestEntry* right) {
                  return std::strcmp(left->name, right->name) < 0;
              });
    return entries;
}

/** Finds one registered test by exact name. */
const libuasset_tests::TestEntry* FindTestEntry(const char* name) {
    for (std::size_t index = 0; index < libuasset_tests::GLibuassetTestEntryCount; ++index) {
        const libuasset_tests::TestEntry& entry = libuasset_tests::GLibuassetTestEntries[index];
        if (entry.name != nullptr && std::strcmp(entry.name, name) == 0) {
            return &entry;
        }
    }
    return nullptr;
}

/** Sets an environment variable portably. */
bool SetEnvironmentVariable(const std::string& name, const std::string& value) {
#if defined(_WIN32)
    return _putenv_s(name.c_str(), value.c_str()) == 0;
#else
    return setenv(name.c_str(), value.c_str(), 1) == 0;
#endif
}

/** Provides fixture-local environment variables when CTest has not set them. */
bool PrepareFixtureEnvironment(const libuasset_tests::TestEntry& entry,
                               const std::string& output_directory) {
    if (entry.environment_name == nullptr || entry.environment_name[0] == '\0') {
        return true;
    }
    const char* const existing = std::getenv(entry.environment_name);
    if (existing != nullptr && existing[0] != '\0') {
        return true;
    }
    if (entry.environment_relative_path == nullptr || entry.environment_relative_path[0] == '\0') {
        return true;
    }
    std::string value = output_directory;
    value += "/";
    value += entry.environment_relative_path;
    if (!SetEnvironmentVariable(entry.environment_name, value)) {
        std::fprintf(stderr, "failed to set environment variable '%s' for '%s'\n",
                     entry.environment_name, entry.name);
        return false;
    }
    return true;
}

/** Resolves the CLI path from the configured build or beside the test executable. */
bool ResolveCliPath(const std::string& executable_path, std::string& cli_path) {
#if defined(LIBUASSET_CLI_PATH)
    if (LIBUASSET_CLI_PATH[0] != '\0') {
        cli_path = LIBUASSET_CLI_PATH;
        return true;
    }
#endif
    const char* const from_environment = std::getenv(kCliPathEnv);
    if (from_environment != nullptr && from_environment[0] != '\0') {
        cli_path = from_environment;
        return true;
    }
    std::filesystem::path executable_name(kCliExecutableName);
#if defined(_WIN32)
    executable_name += ".exe";
#endif
    const std::filesystem::path sibling =
        std::filesystem::path(executable_path).parent_path() / executable_name;
    cli_path = sibling.string();
    return true;
}

/** Runs one registered test (source test in-process or script via CMake). */
int RunTestEntry(const libuasset_tests::TestEntry& entry,
                 const std::string& output_directory, const std::string& executable_path,
                 int extra_argc, char** extra_argv) {
    if (entry.name == nullptr || entry.name[0] == '\0') {
        std::fprintf(stderr, "cannot run a test entry with an empty name\n");
        return kFailure;
    }
    if (!PrepareFixtureEnvironment(entry, output_directory)) {
        return kFailure;
    }
    if (entry.kind == libuasset_tests::TestKind::Source) {
        if (entry.invoke == nullptr) {
            std::fprintf(stderr, "test '%s' has no invocation handler\n", entry.name);
            return kFailure;
        }
        const std::string output_path = output_directory + "/" + entry.name + kOutputSuffix;
        std::vector<std::string> arguments;
        arguments.push_back(executable_path.empty() ? kDefaultProgramName : executable_path);
        arguments.push_back(output_path);
        for (int index = 0; index < extra_argc; ++index) {
            if (extra_argv != nullptr && extra_argv[index] != nullptr) {
                arguments.push_back(extra_argv[index]);
            } else {
                arguments.push_back(std::string());
            }
        }
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1U);
        for (std::string& argument : arguments) {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        const int synthetic_argc = static_cast<int>(arguments.size());
        try {
            return entry.invoke(synthetic_argc, argv.data());
        } catch (const std::exception& exception) {
            std::fprintf(stderr, "test '%s' threw an exception: %s\n", entry.name,
                         exception.what());
            return kFailure;
        } catch (...) {
            std::fprintf(stderr, "test '%s' threw an unknown exception\n", entry.name);
            return kFailure;
        }
    }
    if (entry.script_path == nullptr || entry.script_path[0] == '\0') {
        std::fprintf(stderr, "script test '%s' has no script path\n", entry.name);
        return kFailure;
    }
    std::string cli_path;
    if (!ResolveCliPath(executable_path, cli_path)) {
        return kFailure;
    }
    std::string fixture_package = output_directory;
    fixture_package += kGoldenFixturePackage;
    std::string output_package = output_directory;
    output_package += "/";
    output_package += entry.name;
    output_package += kPackageSuffix;
    std::vector<std::string> arguments;
    arguments.push_back(LIBUASSET_CMAKE_COMMAND);
    arguments.push_back("-DCLI=" + cli_path);
    arguments.push_back("-DBINARY_DIR=" + output_directory);
    arguments.push_back("-DINPUT_PACKAGE=" + fixture_package);
    arguments.push_back("-DPACKAGE_INPUT=" + fixture_package);
    arguments.push_back("-DOUTPUT_PACKAGE=" + output_package);
    arguments.push_back("-P");
    arguments.push_back(entry.script_path);
    const ProcessResult result = RunProcess(arguments);
    if (!result.spawned) {
        return kFailure;
    }
    return result.exit_code == 0 ? kSuccess : kFailure;
}

} // namespace

int main(int argc, char** argv) {
    const std::string executable_path =
        DetermineExecutablePath(argc > 0 && argv != nullptr ? argv[0] : nullptr).string();
    if (!ValidateRegistry()) {
        return kFailure;
    }
    if (argc >= 2 && std::strcmp(argv[1], kListOption) == 0) {
        const std::vector<const libuasset_tests::TestEntry*> entries = SortedTestEntries();
        for (const libuasset_tests::TestEntry* entry : entries) {
            std::printf("%s\n", entry->name);
        }
        return kSuccess;
    }
    if (argc >= 2 && std::strcmp(argv[1], kAllOption) == 0) {
        std::string output_directory;
        if (!EnsureOutputDirectory(output_directory)) {
            return kFailure;
        }
        std::vector<const libuasset_tests::TestEntry*> entries = SortedTestEntries();
        std::sort(entries.begin(), entries.end(),
                  [](const libuasset_tests::TestEntry* left,
                     const libuasset_tests::TestEntry* right) {
                      if (left->fixture_setup != right->fixture_setup) {
                          return left->fixture_setup;
                      }
                      return std::strcmp(left->name, right->name) < 0;
                  });
        std::vector<std::string> failed_names;
        bool golden_fixture_failed = false;
        for (const libuasset_tests::TestEntry* entry : entries) {
            if (golden_fixture_failed && entry->fixture_required != nullptr &&
                std::strcmp(entry->fixture_required, kGoldenFixtureKey) == 0) {
                std::fprintf(stderr,
                             "test '%s' not run because fixture '%s' failed setup\n",
                             entry->name, entry->fixture_required);
                failed_names.push_back(entry->name);
                continue;
            }
            std::vector<std::string> arguments;
            arguments.push_back(executable_path);
            arguments.push_back(entry->name);
            const ProcessResult result = RunProcess(arguments);
            if (!result.spawned || result.exit_code != 0) {
                failed_names.push_back(entry->name);
                if (entry->fixture_setup &&
                    std::strcmp(entry->name, kGoldenFixtureSetupName) == 0) {
                    golden_fixture_failed = true;
                }
            }
        }
        if (!failed_names.empty()) {
            for (const std::string& failed : failed_names) {
                std::fprintf(stderr, "FAILED: %s\n", failed.c_str());
            }
            return kFailure;
        }
        return kSuccess;
    }
    if (argc < 2) {
        const char* const program_name = argc > 0 ? argv[0] : kDefaultProgramName;
        std::fprintf(stderr, "usage: %s <test-name> | --list | --all\n",
                     program_name != nullptr ? program_name : kDefaultProgramName);
        return kFailure;
    }
    const libuasset_tests::TestEntry* const entry = FindTestEntry(argv[1]);
    if (entry == nullptr) {
        std::fprintf(stderr, "unknown test name '%s'\n", argv[1]);
        return kFailure;
    }
    std::string output_directory;
    if (!EnsureOutputDirectory(output_directory)) {
        return kFailure;
    }
    const int extra_argc = argc > 2 ? argc - 2 : 0;
    char** const extra_argv = argc > 2 ? argv + 2 : nullptr;
    return RunTestEntry(*entry, output_directory, executable_path, extra_argc, extra_argv);
}
