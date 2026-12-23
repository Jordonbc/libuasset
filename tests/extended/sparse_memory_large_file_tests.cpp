#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_raw.h>
#include <libuasset/libuasset_stream.h>

#include <rapidcheck.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/golden_packages.h"
#include "support/sparse_package_fixture.h"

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
    lu_error error{};
    lu_package* package = lu_package_open_memory(
        bytes, static_cast<std::size_t>(expected_size), nullptr, &error);
    if (package == nullptr) {
        std::fprintf(stderr, "[FAIL] open memory size=%llu failed: %s\n",
                     static_cast<unsigned long long>(expected_size), error.message);
        failed = true;
        return;
    }
    if (lu_package_is_memory_mapped(package) != 0U) {
        std::fprintf(stderr, "[FAIL] memory package size=%llu unexpectedly mapped\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    lu_package_details details{};
    if (lu_package_get_details(package, &details, &error) != LU_OK ||
        details.file_size != expected_size ||
        details.end_tag_offset != expected_size - test_fixtures::kSparseEndTagBytes) {
        std::fprintf(stderr, "[FAIL] memory details mismatch for size=%llu\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    lu_package_info info{};
    if (lu_package_get_info(package, &info, &error) != LU_OK || info.export_count != 1U ||
        info.name_count != 6U) {
        std::fprintf(stderr, "[FAIL] memory info mismatch for size=%llu\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    if (lu_package_get_original_bytes(package, &original, &original_size, &error) != LU_OK ||
        original == nullptr || static_cast<std::uint64_t>(original_size) != expected_size ||
        std::memcmp(original, package_prefix.data(), package_prefix.size()) != 0 ||
        std::memcmp(original + static_cast<std::size_t>(expected_size -
                                                        test_fixtures::kSparseEndTagBytes),
                    package_prefix.data() +
                        (package_prefix.size() - test_fixtures::kSparseEndTagBytes),
                    test_fixtures::kSparseEndTagBytes) != 0) {
        std::fprintf(stderr, "[FAIL] memory original bytes mismatch for size=%llu\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0U;
    if (lu_package_get_export_payload(package, 0U, &payload, &payload_size, &error) != LU_OK ||
        payload == nullptr || payload_size != test_fixtures::kF1PayloadSize ||
        std::memcmp(payload, package_prefix.data() + test_fixtures::kF1PayloadOffset,
                    test_fixtures::kF1PayloadSize) != 0) {
        std::fprintf(stderr, "[FAIL] memory export payload mismatch for size=%llu\n",
                     static_cast<unsigned long long>(expected_size));
        failed = true;
    }
    lu_package_release(package);
}

/**
 * Runs the multi-GiB synthetic memory-buffer probes once.
 *
 * @return True when the probes passed or skipped cleanly.
 */
bool run_memory_sparse_probe() {
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> prefix = test_fixtures::build_f1_package();
    if (prefix.size() <= test_fixtures::kSparseEndTagBytes) {
        return false;
    }
    const char* unsupported = test_fixtures::sparse_memory_unsupported_reason();
    if (unsupported != nullptr) {
        std::printf("[SKIP] extended.sparse_memory_large_file: %s\n", unsupported);
        return true;
    }

    bool failed = false;
    const std::uint64_t verified_sizes[2] = {test_fixtures::kSparseAboveTwoGiB,
                                             test_fixtures::kSparseAboveFourGiB};
    for (std::size_t index = 0U; index < 2U; ++index) {
        test_fixtures::SparseMemoryRegion region;
        const test_fixtures::SparseMemoryOutcome outcome = region.allocate(verified_sizes[index]);
        if (!region.valid()) {
            const int error_number = outcome.error_number;
            if (outcome.skipped || error_number == ENOMEM || error_number == EAGAIN) {
                std::printf("[SKIP] extended.sparse_memory_large_file: insufficient address space "
                            "for size=%llu errno=%d\n",
                            static_cast<unsigned long long>(verified_sizes[index]), error_number);
                return true;
            }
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
