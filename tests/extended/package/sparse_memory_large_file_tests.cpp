// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/libuasset.h>

#include <rapidcheck.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"
#include "support/package/sparse_package_fixture.h"

namespace {

constexpr std::uint64_t kMaximumElapsedMilliseconds = 300000U;
constexpr std::uint64_t kMaximumResidentKiB = 8ULL * 1024ULL * 1024ULL;

bool GMemorySparseExecuted = false;
bool GMemorySparsePassed = false;

/**
 * Opens a multi-GiB synthetic buffer through the copying memory path and
 * checks all public package views.
 *
 * @param bytes Synthetic package bytes.
 * @param expected_size Expected package buffer size in bytes.
 * @param package_prefix Complete small package bytes used to build the buffer.
 * @param failed Set to true when any check fails.
 */
void verify_memory_large_package(const std::uint8_t* bytes, std::uint64_t expected_size,
                                 const std::vector<std::uint8_t>& package_prefix, bool& failed) {
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes, static_cast<std::size_t>(expected_size), nullptr, &error);
    if (package == nullptr) {
        std::fprintf(stderr, "[FAIL] open memory size=%llu failed: %s\n",
                     static_cast<unsigned long long>(expected_size), error.message);
        failed = true;
        return;
    }
    if (uasset_package_is_memory_mapped(package) != 0U) {
        std::fprintf(stderr, "[FAIL] memory package size=%llu unexpectedly mapped\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    const std::string target = "size=" + std::to_string(expected_size);
    test_fixtures::verify_sparse_package_views(package, "memory", target, expected_size,
                                               package_prefix, true, failed);
    uasset_package_release(package);
}

/**
 * Runs the multi-GiB synthetic memory-buffer probes once.
 *
 * @return True when the probes passed or skipped cleanly.
 */
bool run_memory_sparse_probe() {
    const char* unsupported = test_fixtures::sparse_memory_unsupported_reason();
    if (unsupported != nullptr) {
        std::printf("[SKIP] extended.sparse_memory_large_file: %s\n", unsupported);
        return true;
    }
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> prefix = test_fixtures::build_f1_package();
    if (prefix.size() <= test_fixtures::kSparseEndTagBytes) {
        return false;
    }

    bool failed = false;
    const std::uint64_t verified_sizes[2] = {test_fixtures::kSparseAboveTwoGiB,
                                             test_fixtures::kSparseAboveFourGiB};
    for (std::size_t index = 0U; index < 2U; ++index) {
        test_fixtures::SparseMemoryRegion region;
        const test_fixtures::SparseMemoryOutcome outcome = region.allocate(verified_sizes[index]);
        if (!region.valid()) {
            const int error_number = outcome.error_number;
            std::fprintf(stderr, "[FAIL] memory mapping size=%llu failed errno=%d (%s)\n",
                         static_cast<unsigned long long>(verified_sizes[index]), error_number,
                         std::strerror(error_number));
            failed = true;
            break;
        }
        test_fixtures::write_sparse_memory_package(region, verified_sizes[index], prefix);
        const long rss_before = test_fixtures::sparse_max_resident_kib();
        verify_memory_large_package(region.data(), verified_sizes[index], prefix, failed);
        const long rss_after = test_fixtures::sparse_max_resident_kib();
        std::printf("[INFO] sparse memory size=%llu rss_before_kib=%ld rss_after_kib=%ld\n",
                    static_cast<unsigned long long>(verified_sizes[index]), rss_before, rss_after);
    }

    const std::chrono::steady_clock::time_point finished = std::chrono::steady_clock::now();
    const long long elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    const long peak_rss = test_fixtures::sparse_max_resident_kib();
    std::printf("[INFO] extended.sparse_memory_large_file elapsed_ms=%lld peak_rss_kib=%ld\n",
                elapsed, peak_rss);
    if (static_cast<std::uint64_t>(elapsed) > kMaximumElapsedMilliseconds) {
        std::fprintf(stderr, "[FAIL] memory sparse probe exceeded elapsed bound\n");
        failed = true;
    }
    if (peak_rss > 0L && static_cast<std::uint64_t>(peak_rss) > kMaximumResidentKiB) {
        std::fprintf(stderr, "[FAIL] memory sparse probe peak RSS %ld KiB exceeds %llu KiB\n",
                     peak_rss, static_cast<unsigned long long>(kMaximumResidentKiB));
        failed = true;
    }
    return !failed;
}

/** Memoizes the deterministic memory-buffer probe across property iterations. */
bool run_once() {
    if (!GMemorySparseExecuted) {
        GMemorySparsePassed = run_memory_sparse_probe();
        GMemorySparseExecuted = true;
    }
    return GMemorySparsePassed;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    const bool passed =
        rc::check("extended.sparse_memory_large_file: multi-GiB sparse buffers open by copy",
                  [] { RC_ASSERT(run_once()); });
    return passed ? 0 : 1;
}
