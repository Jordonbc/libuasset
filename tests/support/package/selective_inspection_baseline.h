// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic padded package fixture and per-operation measurement helpers used
// by selective-inspection baseline tests. The padded fixture appends
// deterministic unreferenced bytes between the golden F1 package and its end
// tag, leaving all parsed tables and metadata identical to F1.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"

#if defined(__linux__)
#include <fcntl.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <chrono>
#endif

namespace test_fixtures {

/** Bytes copied from the F1 package as the trailing package end tag. */
inline constexpr std::uint64_t kSelectiveEndTagBytes = 4U;

/**
 * Writes a valid F1-derived package padded to total_size bytes.
 *
 * Bytes between the F1 package and the relocated end tag are deterministic
 * filler that no selected table references. The metadata tables and counts are
 * identical to F1 for every total_size.
 *
 * @param path Destination fixture path.
 * @param total_size Total logical package size in bytes.
 * @return True when the complete deterministic file was written.
 */
inline bool write_padded_f1_package(const std::string& path, std::uint64_t total_size) {
    const std::vector<std::uint8_t> base = build_f1_package();
    if (total_size < base.size() + kSelectiveEndTagBytes) {
        return false;
    }
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    bool ok = std::fwrite(base.data(), 1U, base.size(), file) == base.size();
    const std::uint64_t fill_end = total_size - kSelectiveEndTagBytes;
    std::uint8_t chunk[4096];
    std::uint64_t offset = base.size();
    while (ok && offset < fill_end) {
        const std::uint64_t remaining = fill_end - offset;
        const std::size_t count =
            remaining < sizeof(chunk) ? static_cast<std::size_t>(remaining) : sizeof(chunk);
        for (std::size_t index = 0U; index < count; ++index) {
            chunk[index] = static_cast<std::uint8_t>(((offset + index) * 131U + 17U) & 0xFFU);
        }
        ok = std::fwrite(chunk, 1U, count, file) == count;
        offset += count;
    }
    if (ok) {
        const std::uint8_t* const tag = base.data() + (base.size() - kSelectiveEndTagBytes);
        ok = std::fwrite(tag, 1U, kSelectiveEndTagBytes, file) == kSelectiveEndTagBytes;
    }
    if (std::fclose(file) != 0) {
        ok = false;
    }
    if (!ok) {
        std::remove(path.c_str());
    }
    return ok;
}

#if defined(__linux__)

/** Linux process I/O counters read from /proc/self/io. */
struct ProcessIoCounters {
    /** True when both counters were parsed. */
    bool available = false;
    /** Bytes passed to read-family syscalls (including page cache). */
    std::uint64_t rchar_bytes = 0U;
    /** Bytes accounted as block-layer read I/O. */
    std::uint64_t read_bytes = 0U;
};

/** Per-operation resource delta captured around one measured call. */
struct OperationMeasurement {
    /** Monotonic wall-clock latency in nanoseconds. */
    std::uint64_t wall_ns = 0U;
    /** Process CPU time delta in nanoseconds. */
    std::uint64_t cpu_ns = 0U;
    /** Current resident set size change in KiB across the operation. */
    std::int64_t rss_delta_kib = 0;
    /** Current resident set size after the operation in KiB. */
    std::uint64_t rss_after_kib = 0U;
    /** Process peak RSS increase in KiB observed by the operation. */
    std::uint64_t peak_rss_delta_kib = 0U;
    /** Process peak RSS after the operation in KiB. */
    std::uint64_t peak_rss_after_kib = 0U;
    /** Minor page faults attributed to the operation. */
    std::uint64_t minor_faults = 0U;
    /** Major page faults attributed to the operation. */
    std::uint64_t major_faults = 0U;
    /** rchar delta in bytes when /proc/self/io was readable. */
    std::uint64_t rchar_bytes = 0U;
    /** read_bytes delta in bytes when /proc/self/io was readable. */
    std::uint64_t read_bytes = 0U;
    /** True when /proc/self/io counters were readable at both endpoints. */
    bool io_available = false;
};

namespace selective_detail {

struct MemoryCounters {
    std::uint64_t rss_kib = 0U;
    std::uint64_t peak_rss_kib = 0U;
};

inline MemoryCounters read_memory_counters() {
    MemoryCounters counters{};
    std::FILE* file = std::fopen("/proc/self/status", "r");
    if (file != nullptr) {
        char line[256];
        while (std::fgets(line, sizeof(line), file) != nullptr) {
            unsigned long long value = 0ULL;
            if (std::sscanf(line, "VmRSS: %llu kB", &value) == 1) {
                counters.rss_kib = static_cast<std::uint64_t>(value);
            } else if (std::sscanf(line, "VmHWM: %llu kB", &value) == 1) {
                counters.peak_rss_kib = static_cast<std::uint64_t>(value);
            }
        }
        std::fclose(file);
    }
    return counters;
}

inline ProcessIoCounters read_process_io() {
    ProcessIoCounters counters{};
    std::FILE* file = std::fopen("/proc/self/io", "r");
    if (file == nullptr) {
        return counters;
    }
    bool have_rchar = false;
    bool have_read_bytes = false;
    char line[256];
    while (std::fgets(line, sizeof(line), file) != nullptr) {
        unsigned long long value = 0ULL;
        if (std::sscanf(line, "rchar: %llu", &value) == 1) {
            counters.rchar_bytes = static_cast<std::uint64_t>(value);
            have_rchar = true;
        } else if (std::sscanf(line, "read_bytes: %llu", &value) == 1) {
            counters.read_bytes = static_cast<std::uint64_t>(value);
            have_read_bytes = true;
        }
    }
    std::fclose(file);
    counters.available = have_rchar && have_read_bytes;
    return counters;
}

} // namespace selective_detail

/** Snapshot taken immediately before one measured operation. */
struct MeasurementStart {
    std::uint64_t rss_kib = 0U;
    std::uint64_t peak_rss_kib = 0U;
    long minor_faults = 0L;
    long major_faults = 0L;
    ProcessIoCounters io{};
    struct timespec cpu{0, 0};
    std::chrono::steady_clock::time_point wall{};
};

/** Captures resource counters immediately before an operation. */
inline MeasurementStart begin_measurement() {
    MeasurementStart start{};
    const selective_detail::MemoryCounters memory = selective_detail::read_memory_counters();
    struct rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    start.rss_kib = memory.rss_kib;
    start.peak_rss_kib = memory.peak_rss_kib;
    start.minor_faults = usage.ru_minflt;
    start.major_faults = usage.ru_majflt;
    start.io = selective_detail::read_process_io();
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &start.cpu);
    start.wall = std::chrono::steady_clock::now();
    return start;
}

/** Computes deltas after the operation while its resources are still live. */
inline OperationMeasurement finish_measurement(const MeasurementStart& start) {
    const std::chrono::steady_clock::time_point wall_end = std::chrono::steady_clock::now();
    struct timespec cpu_end{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_end);
    struct rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    const selective_detail::MemoryCounters memory = selective_detail::read_memory_counters();
    const ProcessIoCounters io_end = selective_detail::read_process_io();

    OperationMeasurement measurement{};
    measurement.wall_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(wall_end - start.wall).count());
    const long long cpu_ns =
        (static_cast<long long>(cpu_end.tv_sec) - static_cast<long long>(start.cpu.tv_sec)) *
            1000000000LL +
        (static_cast<long long>(cpu_end.tv_nsec) - static_cast<long long>(start.cpu.tv_nsec));
    measurement.cpu_ns = cpu_ns > 0 ? static_cast<std::uint64_t>(cpu_ns) : 0U;
    measurement.rss_after_kib = memory.rss_kib;
    measurement.rss_delta_kib =
        static_cast<std::int64_t>(memory.rss_kib) - static_cast<std::int64_t>(start.rss_kib);
    measurement.peak_rss_after_kib = memory.peak_rss_kib;
    if (memory.peak_rss_kib > start.peak_rss_kib) {
        measurement.peak_rss_delta_kib = memory.peak_rss_kib - start.peak_rss_kib;
    }
    if (usage.ru_minflt > start.minor_faults) {
        measurement.minor_faults = static_cast<std::uint64_t>(usage.ru_minflt - start.minor_faults);
    }
    if (usage.ru_majflt > start.major_faults) {
        measurement.major_faults = static_cast<std::uint64_t>(usage.ru_majflt - start.major_faults);
    }
    if (start.io.available && io_end.available) {
        measurement.io_available = true;
        if (io_end.rchar_bytes >= start.io.rchar_bytes) {
            measurement.rchar_bytes = io_end.rchar_bytes - start.io.rchar_bytes;
        }
        if (io_end.read_bytes >= start.io.read_bytes) {
            measurement.read_bytes = io_end.read_bytes - start.io.read_bytes;
        }
    }
    return measurement;
}

/**
 * Flushes and requests page-cache eviction for a fixture file (best effort).
 *
 * @param path Fixture path.
 * @return True when fsync and posix_fadvise(DONTNEED) both succeeded.
 */
inline bool evict_file_cache(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDWR);
    if (fd < 0) {
        return false;
    }
    bool ok = ::fsync(fd) == 0;
    const int advice = ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    if (advice != 0) {
        ok = false;
    }
    if (::close(fd) != 0) {
        ok = false;
    }
    return ok;
}

#endif

} // namespace test_fixtures
