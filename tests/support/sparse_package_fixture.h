#pragma once

/**
 * Sparse package fixtures shared by opt-in multi-GiB file and memory-path tests.
 *
 * The helpers build valid package prefixes and trailing end tags over sparse
 * holes in files or anonymous mapped buffers.
 */

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace test_fixtures {

/** One gibibyte in bytes for sparse fixture sizing. */
inline constexpr std::uint64_t kSparseGiB = 1024ULL * 1024ULL * 1024ULL;
/** Sparse package size just above the 2 GiB boundary. */
inline constexpr std::uint64_t kSparseAboveTwoGiB = 2ULL * kSparseGiB + 64ULL * 1024ULL;
/** Sparse package size just above the 4 GiB boundary. */
inline constexpr std::uint64_t kSparseAboveFourGiB = 4ULL * kSparseGiB + 64ULL * 1024ULL;
/** Size of the package end tag placed at the trailing file offset. */
inline constexpr std::size_t kSparseEndTagBytes = 4U;

/** Result of creating a sparse package fixture file. */
struct SparseFixtureOutcome {
    /** True when sparse holes or 64-bit file offsets are unavailable. */
    bool skipped = false;
};

/**
 * Returns why sparse fixture files are unsupported on this platform.
 *
 * @return Diagnostic text for callers to report as a skip, or null when
 * 64-bit sparse files are supported.
 */
inline const char* sparse_files_unsupported_reason() {
#if defined(_WIN32)
    return "sparse file creation requires POSIX";
#else
    if (sizeof(void*) < sizeof(std::uint64_t) ||
        sizeof(off_t) < sizeof(std::uint64_t)) {
        return "64-bit address/file offset required";
    }
    return nullptr;
#endif
}

/**
 * Returns peak resident set size in KiB.
 *
 * @return Peak RSS in KiB on POSIX, or zero when unavailable.
 */
inline long sparse_max_resident_kib() {
#if defined(_WIN32)
    return 0L;
#else
    struct rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return static_cast<long>(usage.ru_maxrss);
    }
    return 0L;
#endif
}

/**
 * Removes a sparse fixture file and ignores a missing path.
 *
 * @param path Fixture path to remove.
 */
inline void sparse_remove_package(const std::string& path) {
#if defined(_WIN32)
    (void)path;
#else
    ::unlink(path.c_str());
#endif
}

/**
 * Returns why anonymous sparse memory mappings are unsupported on this platform.
 *
 * @return Diagnostic text for callers to report as a skip, or null when a
 * 64-bit anonymous mapping is supported.
 */
inline const char* sparse_memory_unsupported_reason() {
#if defined(_WIN32)
    return "anonymous sparse memory mapping requires POSIX";
#else
    if (sizeof(void*) < sizeof(std::uint64_t) ||
        sizeof(std::size_t) < sizeof(std::uint64_t)) {
        return "64-bit address space required";
    }
    return nullptr;
#endif
}

/** Result of allocating an anonymous sparse memory region. */
struct SparseMemoryOutcome {
    /** True when this platform cannot provide the anonymous mapping at all. */
    bool skipped = false;
    /** OS error number when mapping failed; zero on success. */
    int error_number = 0;
};

/** Owns an anonymous read-write memory region used as a large package buffer. */
class SparseMemoryRegion {
  public:
    SparseMemoryRegion() = default;
    ~SparseMemoryRegion() {
        reset();
    }
    SparseMemoryRegion(const SparseMemoryRegion&) = delete;
    SparseMemoryRegion& operator=(const SparseMemoryRegion&) = delete;

    /**
     * Maps an anonymous region with untouched pages left sparse.
     *
     * @param size Requested logical region size in bytes.
     * @return Outcome; error_number holds errno when mapping fails.
     */
    SparseMemoryOutcome allocate(std::uint64_t size) {
#if defined(_WIN32)
        (void)size;
        return SparseMemoryOutcome{true, ENOSYS};
#else
        if (size == 0U || size > static_cast<std::uint64_t>(
                                   std::numeric_limits<std::size_t>::max())) {
            return SparseMemoryOutcome{true, EOVERFLOW};
        }
        int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#if defined(MAP_NORESERVE)
        flags |= MAP_NORESERVE;
#endif
        void* mapped = ::mmap(nullptr, static_cast<std::size_t>(size), PROT_READ | PROT_WRITE,
                              flags, -1, 0);
        if (mapped == MAP_FAILED) {
            return SparseMemoryOutcome{false, errno};
        }
        data_ = static_cast<std::uint8_t*>(mapped);
        size_ = static_cast<std::size_t>(size);
        return SparseMemoryOutcome{false, 0};
#endif
    }

    /** Unmaps the region when owned. */
    void reset() {
#if !defined(_WIN32)
        if (data_ != nullptr) {
            ::munmap(data_, size_);
        }
#endif
        data_ = nullptr;
        size_ = 0U;
    }

    /** Returns true when a mapping is owned. */
    bool valid() const {
        return data_ != nullptr;
    }

    /** Returns the mapped writable bytes, or null when not mapped. */
    std::uint8_t* data() {
        return data_;
    }

    /** Returns the mapped bytes for read-only access, or null when not mapped. */
    const std::uint8_t* data() const {
        return data_;
    }

    /** Returns the logical mapping size in bytes. */
    std::size_t size() const {
        return size_;
    }

  private:
    std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0U;
};

/**
 * Writes a package prefix at offset zero and its end tag at the trailing
 * offset of an allocated sparse memory region.
 *
 * @param region Mapped region large enough for prefix and file_size.
 * @param file_size Total logical package size in bytes.
 * @param package_prefix Small complete package whose prefix and end tag are copied.
 */
inline void write_sparse_memory_package(SparseMemoryRegion& region, std::uint64_t file_size,
                                        const std::vector<std::uint8_t>& package_prefix) {
    if (!region.valid() || static_cast<std::uint64_t>(region.size()) < file_size ||
        package_prefix.size() < kSparseEndTagBytes || package_prefix.size() > file_size) {
        return;
    }
    std::uint8_t* bytes = region.data();
    for (std::size_t index = 0U; index < package_prefix.size(); ++index) {
        bytes[index] = package_prefix[index];
    }
    const std::size_t end_destination = static_cast<std::size_t>(file_size - kSparseEndTagBytes);
    const std::size_t end_source = package_prefix.size() - kSparseEndTagBytes;
    for (std::size_t index = 0U; index < kSparseEndTagBytes; ++index) {
        bytes[end_destination + index] = package_prefix[end_source + index];
    }
}

#if !defined(_WIN32)
/**
 * Writes a complete buffer at an absolute offset, retrying short writes.
 *
 * @param fd Open file descriptor.
 * @param data Source bytes.
 * @param size Number of bytes to write.
 * @param offset Absolute file offset to write at.
 * @return True when all bytes were written.
 */
inline bool sparse_write_all_at(int fd, const std::uint8_t* data, std::size_t size,
                                off_t offset) {
    std::size_t written_total = 0U;
    while (written_total < size) {
        const ssize_t written =
            ::pwrite(fd, data + written_total, size - written_total,
                     static_cast<off_t>(static_cast<std::uint64_t>(offset) + written_total));
        if (written <= 0) {
            return false;
        }
        written_total += static_cast<std::size_t>(written);
    }
    return true;
}
#endif

/**
 * Creates a sparse package file with a valid prefix and trailing end tag.
 *
 * @param path Destination fixture path.
 * @param file_size Total logical package size in bytes.
 * @param package_prefix Complete small package bytes whose prefix and trailing
 * end tag are placed in the large file.
 * @return Outcome; skipped is true when the platform or filesystem cannot
 * provide a sparse hole, and the file is removed in that case.
 */
inline SparseFixtureOutcome create_sparse_package(const std::string& path,
                                                  std::uint64_t file_size,
                                                  const std::vector<std::uint8_t>& package_prefix) {
#if defined(_WIN32)
    (void)path;
    (void)file_size;
    (void)package_prefix;
    return SparseFixtureOutcome{true};
#else
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return SparseFixtureOutcome{true};
    }
    bool ok = ::ftruncate(fd, static_cast<off_t>(file_size)) == 0;
    if (ok && package_prefix.size() <= file_size) {
        ok = sparse_write_all_at(fd, package_prefix.data(), package_prefix.size(), 0);
    }
    if (ok) {
        const std::size_t end_offset = package_prefix.size() - kSparseEndTagBytes;
        ok = sparse_write_all_at(fd, package_prefix.data() + end_offset, kSparseEndTagBytes,
                                 static_cast<off_t>(file_size - kSparseEndTagBytes));
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        ::unlink(path.c_str());
        return SparseFixtureOutcome{true};
    }
    struct stat status{};
    if (::stat(path.c_str(), &status) != 0) {
        ::unlink(path.c_str());
        return SparseFixtureOutcome{true};
    }
    // Reject filesystems that materialized the hole rather than allocating sparsely.
    if (status.st_blocks > 0 &&
        static_cast<std::uint64_t>(status.st_blocks) * 512ULL >= file_size / 2ULL) {
        ::unlink(path.c_str());
        return SparseFixtureOutcome{true};
    }
    return SparseFixtureOutcome{false};
#endif
}

} // namespace test_fixtures
