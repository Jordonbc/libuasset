#include <libuasset/libuasset.h>
#include <libuasset/libuasset_raw.h>
#include <libuasset/libuasset_stream.h>

#include <rapidcheck.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#if defined(__linux__)
#include <fstream>
#endif

#if !defined(_WIN32)
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "support/golden_packages.h"
#include "support/sparse_package_fixture.h"

namespace {

constexpr std::uint64_t kAddressSpaceHeadroomBytes = test_fixtures::kSparseGiB;
constexpr std::uint64_t kFallbackAddressSpaceLimitBytes = 2ULL * test_fixtures::kSparseGiB;
constexpr std::uint64_t kBytesPerKiB = 1024ULL;
constexpr std::uint64_t kMaximumElapsedMilliseconds = 120000U;

bool GAddressSpaceExecuted = false;
bool GAddressSpacePassed = false;

#if !defined(_WIN32)
constexpr int kChildProbeSuccessExit = 0;
constexpr int kChildProbeFailureExit = 1;
constexpr int kChildProbeSkipExit = 2;

/** Result observed by the parent for one fork-based address-space probe. */
struct ChildProbeOutcome {
    /** True when the child completed all assertions successfully. */
    bool passed = false;
    /** True when fork or setrlimit support is unavailable. */
    bool skipped = false;
    /** Exit code, errno or terminating signal for diagnostics. */
    int detail = 0;
};

/** Returns current process virtual size in bytes on Linux, or zero when unavailable. */
std::uint64_t current_virtual_bytes() {
#if defined(__linux__)
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("VmSize:", 0U) != 0U) {
            continue;
        }
        std::uint64_t kibibytes = 0U;
        bool found_digit = false;
        for (std::size_t index = 0U; index < line.size(); ++index) {
            const char character = line[index];
            if (character >= '0' && character <= '9') {
                found_digit = true;
                kibibytes =
                    kibibytes * 10U + static_cast<std::uint64_t>(character - '0');
            } else if (found_digit) {
                break;
            }
        }
        if (!found_digit) {
            return 0U;
        }
        return kibibytes * kBytesPerKiB;
    }
    return 0U;
#else
    return 0U;
#endif
}

/**
 * Applies an RLIMIT_AS soft limit below the 4 GiB copy allocation while
 * keeping headroom above the current virtual size when available.
 *
 * @param base_limit Desired limit when the virtual size cannot be measured.
 * @return True when the limit was applied; false requests a clean skip.
 */
bool apply_address_space_limit(std::uint64_t base_limit) {
    const std::uint64_t virtual_bytes = current_virtual_bytes();
    std::uint64_t target = virtual_bytes == 0U
                               ? base_limit
                               : virtual_bytes + kAddressSpaceHeadroomBytes;
    struct rlimit current{};
    if (::getrlimit(RLIMIT_AS, &current) != 0) {
        return false;
    }
    if (current.rlim_max != RLIM_INFINITY) {
        const std::uint64_t hard_limit = static_cast<std::uint64_t>(current.rlim_max);
        if (target > hard_limit) {
            target = hard_limit;
        }
    }
    if (virtual_bytes != 0U && target <= virtual_bytes) {
        return false;
    }
    struct rlimit lowered{};
    lowered.rlim_cur = static_cast<rlim_t>(target);
    lowered.rlim_max = current.rlim_max;
    return ::setrlimit(RLIMIT_AS, &lowered) == 0;
}

/**
 * Runs one probe in a forked child and reports its controlled exit outcome.
 *
 * @param probe Child callable returning one of the child exit constants.
 * @return Parent-observed completion state.
 */
template <typename Probe> ChildProbeOutcome run_child_probe(Probe probe) {
    const pid_t pid = ::fork();
    if (pid < 0) {
        const int fork_error = errno;
        if (fork_error == ENOSYS || fork_error == EAGAIN || fork_error == ENOMEM) {
            return ChildProbeOutcome{false, true, fork_error};
        }
        return ChildProbeOutcome{false, false, fork_error};
    }
    if (pid == 0) {
        ::_exit(probe());
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return ChildProbeOutcome{false, false, errno};
        }
    }
    if (WIFEXITED(status)) {
        const int exit_code = WEXITSTATUS(status);
        if (exit_code == kChildProbeSuccessExit) {
            return ChildProbeOutcome{true, false, 0};
        }
        if (exit_code == kChildProbeSkipExit) {
            return ChildProbeOutcome{false, true, exit_code};
        }
        return ChildProbeOutcome{false, false, exit_code};
    }
    if (WIFSIGNALED(status)) {
        return ChildProbeOutcome{false, false, WTERMSIG(status)};
    }
    return ChildProbeOutcome{false, false, status};
}

/**
 * Child probe: opening a >4 GiB file under an address-space cap must fail with
 * a structured internal error and no package handle.
 *
 * @param path Sparse >4 GiB package fixture path.
 * @return Child exit code.
 */
int probe_file_open_under_limit(const std::string& path) {
    if (!apply_address_space_limit(kFallbackAddressSpaceLimitBytes)) {
        return kChildProbeSkipExit;
    }
    lu_error error{};
    lu_package* package = lu_package_open_file(path.c_str(), nullptr, &error);
    if (package != nullptr) {
        lu_package_release(package);
        return kChildProbeFailureExit;
    }
    if (error.code != LU_ERROR_INTERNAL || error.no_output != 1U) {
        return kChildProbeFailureExit;
    }
    return kChildProbeSuccessExit;
}

#if defined(__linux__)
/**
 * Child probe: opening a >4 GiB mapped synthetic buffer under an address-space
 * cap must fail with a structured internal error and no package handle.
 *
 * @param prefix Complete small package bytes used to populate the mapping.
 * @return Child exit code.
 */
int probe_memory_open_under_limit(const std::vector<std::uint8_t>& prefix) {
    test_fixtures::SparseMemoryRegion region;
    const test_fixtures::SparseMemoryOutcome allocated =
        region.allocate(test_fixtures::kSparseAboveFourGiB);
    if (!region.valid()) {
        (void)allocated;
        return kChildProbeSkipExit;
    }
    test_fixtures::write_sparse_memory_package(region, test_fixtures::kSparseAboveFourGiB,
                                               prefix);
    if (current_virtual_bytes() == 0U ||
        !apply_address_space_limit(kFallbackAddressSpaceLimitBytes)) {
        return kChildProbeSkipExit;
    }
    lu_error error{};
    lu_package* package = lu_package_open_memory(region.data(), region.size(), nullptr, &error);
    if (package != nullptr) {
        lu_package_release(package);
        return kChildProbeFailureExit;
    }
    if (error.code != LU_ERROR_INTERNAL || error.no_output != 1U) {
        return kChildProbeFailureExit;
    }
    return kChildProbeSuccessExit;
}
#endif

/**
 * Runs the address-space-limited file and memory open probes once.
 *
 * @param base_path Prefix used to derive the temporary sparse fixture path.
 * @return True when the probes passed or skipped cleanly.
 */
bool run_address_space_probe(const std::string& base_path) {
    const char* unsupported = test_fixtures::sparse_files_unsupported_reason();
    if (unsupported != nullptr) {
        std::printf("[SKIP] extended.sparse_address_space_limit: %s\n", unsupported);
        return true;
    }
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> prefix = test_fixtures::build_f1_package();
    if (prefix.size() <= test_fixtures::kSparseEndTagBytes) {
        return false;
    }
    const std::string path = base_path + ".sparse_address_space.uasset";
    const test_fixtures::SparseFixtureOutcome fixture =
        test_fixtures::create_sparse_package(path, test_fixtures::kSparseAboveFourGiB, prefix);

    bool failed = false;
    if (fixture.skipped) {
        std::printf("[FAIL] extended.sparse_address_space_limit: sparse fixture unavailable\n");
        test_fixtures::sparse_remove_package(path);
        failed = true;
    } else {
        const ChildProbeOutcome file_outcome =
            run_child_probe([&path]() -> int { return probe_file_open_under_limit(path); });
        test_fixtures::sparse_remove_package(path);
        if (file_outcome.skipped) {
            std::fprintf(stderr,
                         "[FAIL] file open address-space probe unsupported (detail=%d)\n",
                         file_outcome.detail);
            failed = true;
        } else if (!file_outcome.passed) {
            std::fprintf(stderr, "[FAIL] file open under address-space limit failed (detail=%d)\n",
                         file_outcome.detail);
            failed = true;
        } else {
            std::printf("[INFO] sparse address_space file probe=passed\n");
        }
    }

#if defined(__linux__)
    const ChildProbeOutcome memory_outcome =
        run_child_probe([&prefix]() -> int { return probe_memory_open_under_limit(prefix); });
    if (memory_outcome.skipped) {
        std::fprintf(stderr, "[FAIL] memory open address-space probe skipped (detail=%d)\n",
                     memory_outcome.detail);
        failed = true;
    } else if (!memory_outcome.passed) {
        std::fprintf(stderr, "[FAIL] memory open under address-space limit failed (detail=%d)\n",
                     memory_outcome.detail);
        failed = true;
    } else {
        std::printf("[INFO] sparse address_space memory probe=passed\n");
    }
#endif

    const std::chrono::steady_clock::time_point finished = std::chrono::steady_clock::now();
    const long long elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    std::printf("[INFO] extended.sparse_address_space_limit elapsed_ms=%lld\n", elapsed);
    if (static_cast<std::uint64_t>(elapsed) > kMaximumElapsedMilliseconds) {
        std::fprintf(stderr, "[FAIL] address-space probe exceeded elapsed bound\n");
        failed = true;
    }
    return !failed;
}
#endif

/** Memoizes the deterministic address-space probe across property iterations. */
bool run_once(const std::string& base_path) {
    if (!GAddressSpaceExecuted) {
#if defined(_WIN32)
        (void)base_path;
        std::printf("[SKIP] extended.sparse_address_space_limit: fork requires POSIX\n");
        GAddressSpacePassed = true;
#else
        GAddressSpacePassed = run_address_space_probe(base_path);
#endif
        GAddressSpaceExecuted = true;
    }
    return GAddressSpacePassed;
}

} // namespace

int main(int argc, char** argv) {
    const std::string base_path =
        argc > 1 ? argv[1] : "/tmp/opencode/libuasset_sparse_address_space";
    const bool passed =
        rc::check("extended.sparse_address_space_limit: capped opens fail with structured errors",
                  [&base_path] { RC_ASSERT(run_once(base_path)); });
    return passed ? 0 : 1;
}
