#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_metadata_sections.h>
#include <libuasset/libuasset_raw.h>
#include <libuasset/libuasset_stream.h>

#include <rapidcheck.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/golden_packages.h"
#include "support/sparse_package_fixture.h"

namespace {

constexpr std::uint64_t kMaximumElapsedMilliseconds = 300000U;
constexpr std::uint64_t kMaximumResidentOverheadKiB = 1024ULL * 1024ULL;

bool GRegularSparseExecuted = false;
bool GRegularSparsePassed = false;

/**
 * Opens a multi-GiB sparse package through the copying file path and checks
 * all public package views.
 *
 * @param path Fixture path.
 * @param expected_size Expected logical package size in bytes.
 * @param package_prefix Complete small package bytes used to build the file.
 * @param failed Set to true when any check fails.
 */
void verify_regular_large_package(const std::string& path, std::uint64_t expected_size,
                                  const std::vector<std::uint8_t>& package_prefix, bool& failed) {
    lu_error error{};
    lu_package* regular = lu_package_open_file(path.c_str(), nullptr, &error);
    if (regular == nullptr) {
        std::fprintf(stderr, "[FAIL] open regular %s failed: %s\n", path.c_str(), error.message);
        failed = true;
        return;
    }
    if (lu_package_is_memory_mapped(regular) != 0U) {
        std::fprintf(stderr, "[FAIL] %s unexpectedly mapped\n", path.c_str());
        failed = true;
    }
    lu_package_details details{};
    if (lu_package_get_details(regular, &details, &error) != LU_OK ||
        details.file_size != expected_size ||
        details.end_tag_offset != expected_size - test_fixtures::kSparseEndTagBytes) {
        std::fprintf(stderr, "[FAIL] regular details mismatch for %s\n", path.c_str());
        failed = true;
    }
    lu_package_info info{};
    if (lu_package_get_info(regular, &info, &error) != LU_OK || info.export_count != 1U ||
        info.name_count != 6U) {
        std::fprintf(stderr, "[FAIL] regular info mismatch for %s\n", path.c_str());
        failed = true;
    }
    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    if (lu_package_get_original_bytes(regular, &original, &original_size, &error) != LU_OK ||
        original == nullptr || static_cast<std::uint64_t>(original_size) != expected_size ||
        std::memcmp(original, package_prefix.data(), package_prefix.size()) != 0 ||
        std::memcmp(original + static_cast<std::size_t>(expected_size -
                                                        test_fixtures::kSparseEndTagBytes),
                    package_prefix.data() +
                        (package_prefix.size() - test_fixtures::kSparseEndTagBytes),
                    test_fixtures::kSparseEndTagBytes) != 0) {
        std::fprintf(stderr, "[FAIL] regular original bytes mismatch for %s\n", path.c_str());
        failed = true;
    }
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0U;
    if (lu_package_get_export_payload(regular, 0U, &payload, &payload_size, &error) != LU_OK ||
        payload == nullptr || payload_size != test_fixtures::kF1PayloadSize ||
        std::memcmp(payload, package_prefix.data() + test_fixtures::kF1PayloadOffset,
                    test_fixtures::kF1PayloadSize) != 0) {
        std::fprintf(stderr, "[FAIL] regular export payload mismatch for %s\n", path.c_str());
        failed = true;
    }
    lu_package_release(regular);
}

/**
 * Runs the multi-GiB regular sparse-file probes once.
 *
 * @param base_path Prefix used to derive temporary fixture paths.
 * @return True when the probes passed or skipped cleanly.
 */
bool run_regular_sparse_probe(const std::string& base_path) {
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> prefix = test_fixtures::build_f1_package();
    if (prefix.size() <= test_fixtures::kSparseEndTagBytes) {
        return false;
    }
    const char* unsupported = test_fixtures::sparse_files_unsupported_reason();
    if (unsupported != nullptr) {
        std::printf("[SKIP] extended.sparse_regular_large_file: %s\n", unsupported);
        return true;
    }

    bool failed = false;
    const std::uint64_t verified_sizes[2] = {test_fixtures::kSparseAboveTwoGiB,
                                             test_fixtures::kSparseAboveFourGiB};
    for (std::size_t index = 0U; index < 2U; ++index) {
        char suffix[48];
        std::snprintf(suffix, sizeof(suffix), ".sparse_regular_%zu.uasset", index);
        const std::string path = base_path + suffix;
        const test_fixtures::SparseFixtureOutcome outcome =
            test_fixtures::create_sparse_package(path, verified_sizes[index], prefix);
        if (outcome.skipped) {
            std::printf("[SKIP] extended.sparse_regular_large_file: sparse file unavailable for %s\n",
                        path.c_str());
            test_fixtures::sparse_remove_package(path);
            return true;
        }
        const long rss_before = test_fixtures::sparse_max_resident_kib();
        verify_regular_large_package(path, verified_sizes[index], prefix, failed);
        const long rss_after = test_fixtures::sparse_max_resident_kib();
        std::printf("[INFO] sparse regular size=%llu rss_before_kib=%ld rss_after_kib=%ld\n",
                    static_cast<unsigned long long>(verified_sizes[index]), rss_before, rss_after);
        test_fixtures::sparse_remove_package(path);
    }

    const std::chrono::steady_clock::time_point finished = std::chrono::steady_clock::now();
    const long long elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    const long peak_rss = test_fixtures::sparse_max_resident_kib();
    std::printf("[INFO] extended.sparse_regular_large_file elapsed_ms=%lld peak_rss_kib=%ld\n",
                elapsed, peak_rss);
    if (static_cast<std::uint64_t>(elapsed) > kMaximumElapsedMilliseconds) {
        std::fprintf(stderr, "[FAIL] regular sparse probe exceeded elapsed bound\n");
        failed = true;
    }
    const std::uint64_t maximum_resident_kib =
        test_fixtures::kSparseAboveFourGiB / 1024ULL + kMaximumResidentOverheadKiB;
    if (peak_rss > 0L && static_cast<std::uint64_t>(peak_rss) > maximum_resident_kib) {
        std::fprintf(stderr, "[FAIL] regular sparse probe peak RSS %ld KiB exceeds %llu KiB\n",
                     peak_rss, static_cast<unsigned long long>(maximum_resident_kib));
        failed = true;
    }
    return !failed;
}

/** Memoizes the deterministic sparse-file probe across property iterations. */
bool run_once(const std::string& base_path) {
    if (!GRegularSparseExecuted) {
        GRegularSparsePassed = run_regular_sparse_probe(base_path);
        GRegularSparseExecuted = true;
    }
    return GRegularSparsePassed;
}

} // namespace

int main(int argc, char** argv) {
    const std::string base_path =
        argc > 1 ? argv[1] : "/tmp/opencode/libuasset_sparse_regular";
    const bool passed =
        rc::check("extended.sparse_regular_large_file: multi-GiB sparse packages open by copy",
                  [&base_path] { RC_ASSERT(run_once(base_path)); });
    return passed ? 0 : 1;
}
