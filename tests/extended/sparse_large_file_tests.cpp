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
#include <limits>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "support/golden_packages.h"

namespace {

constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kAboveTwoGiB = 2ULL * kGiB + 64ULL * 1024ULL;
constexpr std::uint64_t kAboveFourGiB = 4ULL * kGiB + 64ULL * 1024ULL;
constexpr std::uint64_t kModerateSparseSize = 8ULL * 1024ULL * 1024ULL;
constexpr std::size_t kEndTagBytes = 4U;
constexpr std::uint64_t kMaximumElapsedMilliseconds = 120000U;
constexpr long kMaximumResidentKiB = 1536L * 1024L;

bool GSparseExecuted = false;
bool GSparsePassed = false;

struct SparseOutcome {
    bool passed = true;
    bool skipped = false;
};

/** Returns peak resident set size in KiB on POSIX, or zero when unavailable. */
long max_resident_kib() {
#if !defined(_WIN32)
    struct rusage usage {};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return static_cast<long>(usage.ru_maxrss);
    }
#endif
    return 0;
}

#if !defined(_WIN32)
/** Writes a complete buffer at an absolute offset, retrying short writes. */
bool write_all_at(int fd, const std::uint8_t* data, std::size_t size, off_t offset) {
    std::size_t written_total = 0U;
    while (written_total < size) {
        const ssize_t written =
            ::pwrite(fd, data + written_total, size - written_total,
                     static_cast<off_t>(static_cast<std::uint64_t>(offset) + written_total));
        if (written < 0) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        written_total += static_cast<std::size_t>(written);
    }
    return true;
}

/**
 * Creates a sparse package file with a valid prefix and trailing end tag.
 *
 * Returns skipped when the platform or filesystem cannot create the sparse
 * hole; otherwise the file contains the complete package layout validated by
 * the mapped/regular readers.
 */
SparseOutcome create_sparse_package(const std::string& path, std::uint64_t file_size,
                                    const std::vector<std::uint8_t>& package_prefix) {
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return SparseOutcome{true, true};
    }
    bool ok = ::ftruncate(fd, static_cast<off_t>(file_size)) == 0;
    if (ok && package_prefix.size() <= file_size) {
        ok = write_all_at(fd, package_prefix.data(), package_prefix.size(), 0);
    }
    if (ok) {
        ok = write_all_at(fd, package_prefix.data() + package_prefix.size() - kEndTagBytes,
                          kEndTagBytes,
                          static_cast<off_t>(file_size - kEndTagBytes));
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        ::unlink(path.c_str());
        return SparseOutcome{true, true};
    }
    struct stat status {};
    if (::stat(path.c_str(), &status) != 0) {
        ::unlink(path.c_str());
        return SparseOutcome{true, true};
    }
    // Reject filesystems that materialized the hole rather than allocating sparsely.
    if (status.st_blocks > 0 &&
        static_cast<std::uint64_t>(status.st_blocks) * 512ULL >= file_size / 2ULL) {
        ::unlink(path.c_str());
        return SparseOutcome{true, true};
    }
    return SparseOutcome{true, false};
}
#endif

/** Opens a large sparse file through the mapped path and checks borrowed views. */
void verify_mapped_package(const std::string& path, std::uint64_t expected_size,
                           const std::vector<std::uint8_t>& package_prefix, bool& failed) {
    lu_error error{};
    lu_package* mapped = lu_package_open_file_mapped(path.c_str(), nullptr, &error);
    if (mapped == nullptr) {
        std::fprintf(stderr, "[FAIL] open mapped %s failed: %s\n", path.c_str(), error.message);
        failed = true;
        return;
    }
    if (lu_package_is_memory_mapped(mapped) != 1U) {
        std::fprintf(stderr, "[FAIL] %s is not memory mapped\n", path.c_str());
        failed = true;
    }
    lu_package_details details{};
    if (lu_package_get_details(mapped, &details, &error) != LU_OK ||
        details.file_size != expected_size ||
        details.end_tag_offset != expected_size - kEndTagBytes) {
        std::fprintf(stderr, "[FAIL] mapped details mismatch for %s\n", path.c_str());
        failed = true;
    }
    lu_package_info info{};
    if (lu_package_get_info(mapped, &info, &error) != LU_OK || info.export_count != 1U ||
        info.name_count != 6U) {
        std::fprintf(stderr, "[FAIL] mapped info mismatch for %s\n", path.c_str());
        failed = true;
    }
    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    if (lu_package_get_original_bytes(mapped, &original, &original_size, &error) != LU_OK ||
        original == nullptr || original_size != expected_size) {
        std::fprintf(stderr, "[FAIL] mapped original bytes mismatch for %s\n", path.c_str());
        failed = true;
    }
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0U;
    if (lu_package_get_export_payload(mapped, 0U, &payload, &payload_size, &error) != LU_OK ||
        payload == nullptr || payload_size != test_fixtures::kF1PayloadSize ||
        std::memcmp(payload, package_prefix.data() + test_fixtures::kF1PayloadOffset,
                    test_fixtures::kF1PayloadSize) != 0) {
        std::fprintf(stderr, "[FAIL] mapped export payload mismatch for %s\n", path.c_str());
        failed = true;
    }
    lu_package_release(mapped);
}

/** Opens a moderate sparse file through the copying path and checks its layout. */
void verify_regular_package(const std::string& path, std::uint64_t expected_size,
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
        details.end_tag_offset != expected_size - kEndTagBytes) {
        std::fprintf(stderr, "[FAIL] regular details mismatch for %s\n", path.c_str());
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

/** Runs the multi-GiB mapped and moderate regular sparse-file probes once. */
bool run_sparse_probe(const std::string& base_path) {
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> prefix = test_fixtures::build_f1_package();
    if (prefix.size() <= kEndTagBytes) {
        return false;
    }
#if defined(_WIN32)
    std::printf("[SKIP] extended.sparse_large_file: sparse file creation requires POSIX\n");
    return true;
#else
    if (sizeof(void*) < sizeof(std::uint64_t) ||
        sizeof(off_t) < sizeof(std::uint64_t)) {
        std::printf("[SKIP] extended.sparse_large_file: 64-bit address/file offset required\n");
        return true;
    }
    bool failed = false;
    std::uint64_t verified_sizes[2] = {kAboveTwoGiB, kAboveFourGiB};
    for (std::size_t index = 0U; index < 2U; ++index) {
        char suffix[32];
        std::snprintf(suffix, sizeof(suffix), ".sparse_%zu.uasset", index);
        const std::string path = base_path + suffix;
        const SparseOutcome outcome =
            create_sparse_package(path, verified_sizes[index], prefix);
        if (outcome.skipped) {
            std::printf("[SKIP] extended.sparse_large_file: sparse file unavailable for %s\n",
                        path.c_str());
            ::unlink(path.c_str());
            return true;
        }
        const long rss_before = max_resident_kib();
        verify_mapped_package(path, verified_sizes[index], prefix, failed);
        const long rss_after = max_resident_kib();
        std::printf("[INFO] sparse mapped size=%llu rss_before_kib=%ld rss_after_kib=%ld\n",
                    static_cast<unsigned long long>(verified_sizes[index]), rss_before,
                    rss_after);
        ::unlink(path.c_str());
    }

    // lu_package_open_file copies the complete file into memory, so multi-GiB
    // regular opens would require multi-GiB resident memory by design. Exercise
    // the regular path at a moderate sparse boundary and leave the multi-GiB
    // coverage to the memory-mapped path.
    const std::string moderate_path = base_path + ".sparse_moderate.uasset";
    const SparseOutcome moderate =
        create_sparse_package(moderate_path, kModerateSparseSize, prefix);
    if (!moderate.skipped) {
        verify_regular_package(moderate_path, kModerateSparseSize, prefix, failed);
    } else {
        std::printf("[SKIP] extended.sparse_large_file: moderate sparse file unavailable\n");
    }
    ::unlink(moderate_path.c_str());

    const std::chrono::steady_clock::time_point finished = std::chrono::steady_clock::now();
    const long long elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    const long peak_rss = max_resident_kib();
    std::printf("[INFO] extended.sparse_large_file elapsed_ms=%lld peak_rss_kib=%ld\n", elapsed,
                peak_rss);
    if (static_cast<std::uint64_t>(elapsed) > kMaximumElapsedMilliseconds) {
        std::fprintf(stderr, "[FAIL] sparse probe exceeded elapsed bound\n");
        failed = true;
    }
    if (peak_rss > kMaximumResidentKiB) {
        std::fprintf(stderr, "[FAIL] sparse probe peak RSS %ld KiB exceeds %ld KiB\n", peak_rss,
                     kMaximumResidentKiB);
        failed = true;
    }
    return !failed;
#endif
}

/** Memoizes the deterministic sparse-file probe across property iterations. */
bool run_once(const std::string& base_path) {
    if (!GSparseExecuted) {
        GSparsePassed = run_sparse_probe(base_path);
        GSparseExecuted = true;
    }
    return GSparsePassed;
}

} // namespace

int main(int argc, char** argv) {
    const std::string base_path = argc > 1 ? argv[1] : "/tmp/opencode/libuasset_sparse";
    const bool passed = rc::check(
        "extended.sparse_large_file: multi-GiB sparse packages open memory-mapped",
        [&base_path] { RC_ASSERT(run_once(base_path)); });
    return passed ? 0 : 1;
}
