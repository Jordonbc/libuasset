// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/libuasset.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace test_fixtures {

inline constexpr std::uint64_t kScaleEndTagBytes = 4U;
inline constexpr std::uint64_t kBytesPerKiB = 1024U;

/** Returns process peak resident set size in KiB, or zero when unavailable. */
inline std::uint64_t peak_resident_kib() {
#if defined(_WIN32)
    return 0U;
#else
    struct rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        return 0U;
    }
#if defined(__APPLE__)
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#endif
#endif
}

/** Returns current resident set size in KiB on supported platforms, else zero. */
inline std::uint64_t current_resident_kib() {
#if defined(__linux__)
    FILE* handle = std::fopen("/proc/self/statm", "r");
    if (handle == nullptr) {
        return 0U;
    }
    unsigned long total_pages = 0UL;
    unsigned long resident_pages = 0UL;
    const int scanned = std::fscanf(handle, "%lu %lu", &total_pages, &resident_pages);
    std::fclose(handle);
    if (scanned != 2 || total_pages == 0UL) {
        return 0U;
    }
    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0L) {
        return 0U;
    }
    return static_cast<std::uint64_t>(resident_pages) * static_cast<std::uint64_t>(page_size) /
           kBytesPerKiB;
#else
    return 0U;
#endif
}

/** Scale and assertion bounds for one synthetic package probe. */
struct PackageScaleConfig {
    /** Number of additional generated name entries beyond the fixed base names. */
    std::uint32_t extra_name_count = 0U;
    /** Number of additional package imports beyond the fixed base imports. */
    std::uint32_t extra_import_count = 0U;
    /** Number of exports appended to the package. */
    std::uint32_t export_count = 0U;
    /** Serialized byte size of each export payload. */
    std::size_t export_payload_bytes = 0U;
    /** Minimum accepted serialized package size in bytes. */
    std::uint64_t minimum_package_bytes = 0U;
    /** Maximum accepted serialized package size in bytes. */
    std::uint64_t maximum_package_bytes = 0U;
    /** Generous elapsed-time bound in milliseconds to detect pathological blowups. */
    std::uint64_t maximum_elapsed_milliseconds = 0U;
    /** Generous probe-induced resident growth bound in KiB; zero disables the check. */
    std::uint64_t maximum_resident_kib = 0U;
    /** Verify byte-identical reserialization after reopening. */
    bool verify_byte_identical_roundtrip = false;
};

struct PackageScaleResult {
    /** True when all structural, validation and round-trip checks passed. */
    bool passed = false;
    /** Number of failed assertions. */
    int failures = 0;
    /** Serialized package size in bytes. */
    std::size_t package_bytes = 0U;
    /** Total elapsed time in milliseconds. */
    long long elapsed_milliseconds = 0;
    /** Peak resident set size in KiB before the probe. */
    std::uint64_t rss_before_kib = 0U;
    /** Current resident set size in KiB sampled at probe entry. */
    std::uint64_t rss_entry_kib = 0U;
    /** Peak resident set size in KiB after the probe. */
    std::uint64_t rss_after_kib = 0U;
    /** Probe-induced resident growth in KiB, clamped at zero. */
    std::uint64_t rss_growth_kib = 0U;
};

/** Records one failed scale assertion without aborting the probe. */
inline bool scale_check(bool condition, const char* expression, int line, const char* label,
                        int& failures) {
    if (!condition) {
        std::fprintf(stderr, "[FAIL] %s line %d: %s\n", label, line, expression);
        ++failures;
    }
    return condition;
}

/** Runs one deterministic synthetic scale, validation and reopen exercise. */
inline PackageScaleResult run_package_scale_probe(const PackageScaleConfig& config,
                                                  const char* label) {
    PackageScaleResult result{};
    const std::uint64_t rss_before = peak_resident_kib();
    result.rss_before_kib = rss_before;
    const std::uint64_t rss_entry = current_resident_kib();
    result.rss_entry_kib = rss_entry > 0U ? rss_entry : rss_before;
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    if (!scale_check(package != nullptr, "uasset_package_create", __LINE__, label,
                     result.failures)) {
        return result;
    }

    const std::array<const char*, 6> base_names = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset"};
    std::uint32_t index = 0U;
    for (std::size_t base = 0; base < base_names.size(); ++base) {
        if (!scale_check(uasset_package_add_name(package, base_names[base], &index, &error) ==
                             UASSET_OK,
                         "uasset_package_add_name(base)", __LINE__, label, result.failures) ||
            !scale_check(index == base, "base name index", __LINE__, label, result.failures)) {
            uasset_package_release(package);
            return result;
        }
    }
    for (std::uint32_t extra = 0U; extra < config.extra_name_count; ++extra) {
        char name_buffer[48];
        std::snprintf(name_buffer, sizeof(name_buffer), "SyntheticName%06u",
                      static_cast<unsigned int>(extra));
        if (!scale_check(uasset_package_add_name(package, name_buffer, &index, &error) ==
                                 UASSET_OK &&
                             index == base_names.size() + extra,
                         "uasset_package_add_name(generated)", __LINE__, label, result.failures)) {
            uasset_package_release(package);
            return result;
        }
    }

    uasset_import_info import{};
    import.class_package = {1, 0};
    import.class_name = {2, 0};
    import.object_name = {1, 0};
    std::uint32_t import_index = 0U;
    if (!scale_check(uasset_package_add_import(package, &import, &import_index, &error) ==
                         UASSET_OK,
                     "uasset_package_add_import(base package)", __LINE__, label, result.failures)) {
        uasset_package_release(package);
        return result;
    }
    import.class_name = {3, 0};
    import.outer_index = -1;
    import.object_name = {4, 0};
    if (!scale_check(uasset_package_add_import(package, &import, &import_index, &error) ==
                         UASSET_OK,
                     "uasset_package_add_import(base class)", __LINE__, label, result.failures)) {
        uasset_package_release(package);
        return result;
    }
    for (std::uint32_t extra = 0U; extra < config.extra_import_count; ++extra) {
        import.class_name = {2, 0};
        import.outer_index = 0;
        import.object_name = {5, 0};
        if (!scale_check(
                uasset_package_add_import(package, &import, &import_index, &error) == UASSET_OK,
                "uasset_package_add_import(generated)", __LINE__, label, result.failures)) {
            uasset_package_release(package);
            return result;
        }
    }

    std::vector<std::uint8_t> payload(config.export_payload_bytes);
    for (std::size_t byte = 0U; byte < payload.size(); ++byte) {
        payload[byte] = static_cast<std::uint8_t>((byte * 131U + 17U) & 0xFFU);
    }
    uasset_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name = {5, 0};
    export_info.first_export_dependency = -1;
    for (std::uint32_t export_index = 0U; export_index < config.export_count; ++export_index) {
        if (payload.size() >= 4U) {
            payload[0] = static_cast<std::uint8_t>(export_index & 0xFFU);
            payload[1] = static_cast<std::uint8_t>((export_index >> 8U) & 0xFFU);
            payload[2] = static_cast<std::uint8_t>((export_index >> 16U) & 0xFFU);
            payload[3] = static_cast<std::uint8_t>((export_index >> 24U) & 0xFFU);
        }
        std::uint32_t out_index = 0U;
        if (!scale_check(uasset_package_add_export(package, &export_info, payload.data(),
                                                   payload.size(), &out_index,
                                                   &error) == UASSET_OK &&
                             out_index == export_index,
                         "uasset_package_add_export", __LINE__, label, result.failures)) {
            uasset_package_release(package);
            return result;
        }
    }

    uasset_package_info info{};
    if (!scale_check(uasset_package_get_info(package, &info, &error) == UASSET_OK,
                     "uasset_package_get_info(created)", __LINE__, label, result.failures) ||
        !scale_check(info.name_count == base_names.size() + config.extra_name_count,
                     "created name_count", __LINE__, label, result.failures) ||
        !scale_check(info.import_count == 2U + config.extra_import_count, "created import_count",
                     __LINE__, label, result.failures) ||
        !scale_check(info.export_count == config.export_count, "created export_count", __LINE__,
                     label, result.failures)) {
        uasset_package_release(package);
        return result;
    }

    uasset_validation_report* layers = nullptr;
    if (!scale_check(uasset_package_validate_layers(package, &layers, &error) == UASSET_OK &&
                         layers != nullptr,
                     "uasset_package_validate_layers(created)", __LINE__, label, result.failures)) {
        uasset_validation_report_release(layers);
        uasset_package_release(package);
        return result;
    }
    uasset_validation_report_release(layers);
    if (!scale_check(uasset_package_validate(package, 0U, &error) == UASSET_OK,
                     "uasset_package_validate(created)", __LINE__, label, result.failures)) {
        uasset_package_release(package);
        return result;
    }

    uasset_write_options write_options{};
    uasset_write_options_init(&write_options);
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    if (!scale_check(uasset_package_write_memory(package, &write_options, &written, &written_size,
                                                 &error) == UASSET_OK,
                     "uasset_package_write_memory", __LINE__, label, result.failures) ||
        !scale_check(written != nullptr && written_size >= config.minimum_package_bytes &&
                         written_size <= config.maximum_package_bytes,
                     "serialized size bounds", __LINE__, label, result.failures)) {
        uasset_buffer_release(written);
        uasset_package_release(package);
        return result;
    }
    std::vector<std::uint8_t> serialized(written, written + written_size);
    uasset_buffer_release(written);
    written = nullptr;
    uasset_package_release(package);
    package = nullptr;
    result.package_bytes = serialized.size();

    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    uasset_package* reopened =
        uasset_package_open_memory(serialized.data(), serialized.size(), &open_options, &error);
    if (!scale_check(reopened != nullptr, "uasset_package_open_memory(reopen)", __LINE__, label,
                     result.failures)) {
        return result;
    }
    uasset_package_info reopened_info{};
    uasset_package_details details{};
    if (!scale_check(uasset_package_get_info(reopened, &reopened_info, &error) == UASSET_OK,
                     "uasset_package_get_info(reopened)", __LINE__, label, result.failures) ||
        !scale_check(reopened_info.name_count == info.name_count &&
                         reopened_info.import_count == info.import_count &&
                         reopened_info.export_count == info.export_count &&
                         reopened_info.saved_hash_verified == 1U,
                     "reopened table counts and hash", __LINE__, label, result.failures) ||
        !scale_check(uasset_package_get_details(reopened, &details, &error) == UASSET_OK &&
                         details.struct_size == sizeof(details) &&
                         details.file_size == serialized.size() &&
                         details.end_tag_offset == serialized.size() - kScaleEndTagBytes,
                     "reopened details", __LINE__, label, result.failures) ||
        !scale_check(uasset_package_section_count(reopened) > 0U, "reopened section_count",
                     __LINE__, label, result.failures) ||
        !scale_check(uasset_package_validate(reopened, 1U, &error) == UASSET_OK,
                     "uasset_package_validate(reopened hash)", __LINE__, label, result.failures)) {
        uasset_package_release(reopened);
        return result;
    }

    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    if (!scale_check(uasset_package_get_original_bytes(reopened, &original, &original_size,
                                                       &error) == UASSET_OK &&
                         original != nullptr && original_size == serialized.size(),
                     "reopened original bytes", __LINE__, label, result.failures)) {
        uasset_package_release(reopened);
        return result;
    }

    uasset_string last_name{};
    char expected_last_name[48];
    if (config.extra_name_count > 0U) {
        std::snprintf(expected_last_name, sizeof(expected_last_name), "SyntheticName%06u",
                      static_cast<unsigned int>(config.extra_name_count - 1U));
    } else {
        std::strcpy(expected_last_name, "Asset");
    }
    if (!scale_check(uasset_package_get_name(reopened, reopened_info.name_count - 1U, &last_name,
                                             &error) == UASSET_OK &&
                         last_name.data != nullptr &&
                         std::strcmp(last_name.data, expected_last_name) == 0,
                     "reopened last name", __LINE__, label, result.failures)) {
        uasset_string_release(&last_name);
        uasset_package_release(reopened);
        return result;
    }
    uasset_string_release(&last_name);

    const std::size_t sample_offset = payload.size() / 2U;
    for (std::uint32_t export_index = 0U; export_index < config.export_count; ++export_index) {
        const std::uint8_t* export_bytes = nullptr;
        std::size_t export_size = 0U;
        if (!scale_check(uasset_package_get_export_payload(reopened, export_index, &export_bytes,
                                                           &export_size, &error) == UASSET_OK &&
                             export_size == config.export_payload_bytes && export_bytes != nullptr,
                         "reopened export payload", __LINE__, label, result.failures)) {
            uasset_package_release(reopened);
            return result;
        }
        if (payload.size() >= 4U &&
            !scale_check(export_bytes[0] == static_cast<std::uint8_t>(export_index & 0xFFU) &&
                             export_bytes[1] ==
                                 static_cast<std::uint8_t>((export_index >> 8U) & 0xFFU) &&
                             export_bytes[sample_offset] ==
                                 static_cast<std::uint8_t>((sample_offset * 131U + 17U) & 0xFFU),
                         "reopened export payload content", __LINE__, label, result.failures)) {
            uasset_package_release(reopened);
            return result;
        }
    }

    if (config.verify_byte_identical_roundtrip) {
        std::uint8_t* rewritten = nullptr;
        std::size_t rewritten_size = 0U;
        if (!scale_check(uasset_package_write_memory(reopened, &write_options, &rewritten,
                                                     &rewritten_size, &error) == UASSET_OK &&
                             rewritten != nullptr && rewritten_size == serialized.size() &&
                             std::memcmp(rewritten, serialized.data(), serialized.size()) == 0,
                         "byte-identical reserialization", __LINE__, label, result.failures)) {
            uasset_buffer_release(rewritten);
            uasset_package_release(reopened);
            return result;
        }
        uasset_buffer_release(rewritten);
    }

    uasset_package_release(reopened);
    const std::chrono::steady_clock::time_point finished = std::chrono::steady_clock::now();
    result.elapsed_milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
    result.rss_after_kib = peak_resident_kib();
    // The consolidated test executable and sanitizer instrumentation raise the
    // process resident baseline, so bound the probe-induced growth rather than
    // the absolute process RSS.
    result.rss_growth_kib = result.rss_after_kib > result.rss_entry_kib
                                ? result.rss_after_kib - result.rss_entry_kib
                                : 0U;
    scale_check(static_cast<std::uint64_t>(result.elapsed_milliseconds) <=
                    config.maximum_elapsed_milliseconds,
                "elapsed time bound", __LINE__, label, result.failures);
    if (config.maximum_resident_kib > 0U && result.rss_after_kib > 0U) {
        scale_check(result.rss_growth_kib <= config.maximum_resident_kib,
                    "probe resident growth bound", __LINE__, label, result.failures);
    }
    std::printf("[INFO] %s: bytes=%zu names=%u imports=%u exports=%u elapsed_ms=%lld "
                "rss_before_kib=%llu rss_entry_kib=%llu rss_after_kib=%llu rss_growth_kib=%llu\n",
                label, serialized.size(), static_cast<unsigned int>(info.name_count),
                static_cast<unsigned int>(info.import_count),
                static_cast<unsigned int>(info.export_count), result.elapsed_milliseconds,
                static_cast<unsigned long long>(result.rss_before_kib),
                static_cast<unsigned long long>(result.rss_entry_kib),
                static_cast<unsigned long long>(result.rss_after_kib),
                static_cast<unsigned long long>(result.rss_growth_kib));
    result.passed = result.failures == 0;
    return result;
}

} // namespace test_fixtures
