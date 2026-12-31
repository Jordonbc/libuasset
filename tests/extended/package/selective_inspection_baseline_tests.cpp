// SPDX-License-Identifier: MPL-2.0

#include <cstdio>

#if defined(__linux__)

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <rapidcheck.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "support/package/selective_inspection_baseline.h"

namespace {

constexpr std::uint64_t GSmallFixtureBytes = 1ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t GLargeFixtureBytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t GHugeFixtureBytes = 64ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t GNameCount = 6U;
constexpr std::uint32_t GImportCount = 2U;
constexpr std::uint32_t GExportCount = 1U;
constexpr int GWarmupIterations = 3;
constexpr int GWarmIterations = 25;
constexpr int GColdIterations = 3;
// Metadata tables for F1 live in the first ~660 bytes; this cap bounds metadata
// reads plus /proc sampling overhead and is far below every fixture payload.
constexpr std::uint64_t GMaxSelectiveRcharBytes = 64ULL * 1024ULL;
// Warm selective opens reuse allocator pages; these caps stay well below a
// single MiB of payload page faults or resident growth.
constexpr std::int64_t GMaxSelectiveRssDeltaKiB = 512;
constexpr std::uint64_t GMaxSelectiveMinorFaults = 128U;
constexpr std::uint32_t GDependencySourceFlags =
    static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORTS) |
    static_cast<std::uint32_t>(UASSET_INSPECTION_DEPENDS) |
    static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES) |
    static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES) |
    static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS) |
    static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY);

bool GBaselineExecuted = false;
bool GBaselinePassed = false;

void check(bool condition, const char* expression, int line, int& failures) {
    if (!condition) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expression);
        ++failures;
    }
}

std::string take_string(uasset_string& value) {
    std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

/** Caller-owned read-only mapping of a fixture file. */
struct CallerMapping {
    int fd = -1;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;

    bool open(const std::string& path) {
        fd = ::open(path.c_str(), O_RDONLY);
        if (fd < 0) {
            return false;
        }
        struct stat status{};
        if (::fstat(fd, &status) != 0 || status.st_size <= 0) {
            ::close(fd);
            fd = -1;
            return false;
        }
        size = static_cast<std::size_t>(status.st_size);
        void* mapped = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED) {
            ::close(fd);
            fd = -1;
            return false;
        }
        data = static_cast<std::uint8_t*>(mapped);
        return true;
    }

    void close() {
        if (data != nullptr) {
            ::munmap(data, size);
            data = nullptr;
        }
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
        size = 0U;
    }

    ~CallerMapping() {
        close();
    }
};

bool verify_opened_package(uasset_package* package, std::uint64_t expected_size, const char* label,
                           int& failures) {
    uasset_error error{};
    uasset_package_details details{};
    uasset_package_info info{};
    check(uasset_package_get_details(package, &details, &error) == UASSET_OK,
          "uasset_package_get_details", __LINE__, failures);
    check(details.file_size == expected_size, "details.file_size", __LINE__, failures);
    check(details.end_tag_offset == expected_size - test_fixtures::kSelectiveEndTagBytes,
          "details.end_tag_offset", __LINE__, failures);
    check(uasset_package_get_info(package, &info, &error) == UASSET_OK, "uasset_package_get_info",
          __LINE__, failures);
    check(info.name_count == GNameCount && info.import_count == GImportCount &&
              info.export_count == GExportCount,
          "opened table counts", __LINE__, failures);
    std::printf("[VERIFY] %s file_size=%llu names=%u imports=%u exports=%u\n", label,
                static_cast<unsigned long long>(details.file_size),
                static_cast<unsigned int>(info.name_count),
                static_cast<unsigned int>(info.import_count),
                static_cast<unsigned int>(info.export_count));
    return true;
}

bool verify_inspection(const uasset_package_inspection* inspection, uint64_t expected_size,
                       uint32_t requesting_flags, const char* label, int& failures) {
    uasset_error error{};
    uasset_package_inspection_summary summary{};
    check(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK,
          "uasset_package_inspection_get_summary", __LINE__, failures);
    check(summary.file_size == expected_size, "inspection summary file_size", __LINE__, failures);
    check(summary.name_count == GNameCount && summary.import_count == GImportCount &&
              summary.export_count == GExportCount,
          "inspection summary counts", __LINE__, failures);
    if (requesting_flags == 0U) {
        check(summary.loaded_sections == 0U, "summary-only loaded sections", __LINE__, failures);
        check(uasset_package_inspection_name_count(inspection) == 0U, "summary-only name count",
              __LINE__, failures);
        check(uasset_package_inspection_import_count(inspection) == 0U, "summary-only import count",
              __LINE__, failures);
        check(uasset_package_inspection_export_count(inspection) == 0U, "summary-only export count",
              __LINE__, failures);
    } else {
        check(summary.loaded_sections == requesting_flags, "loaded sections match request",
              __LINE__, failures);
        check(uasset_package_inspection_name_count(inspection) == GNameCount, "ALL name count",
              __LINE__, failures);
        check(uasset_package_inspection_import_count(inspection) == GImportCount,
              "ALL import count", __LINE__, failures);
        check(uasset_package_inspection_export_count(inspection) == GExportCount,
              "ALL export count", __LINE__, failures);
    }
    std::printf("[VERIFY] %s requested=%u loaded=%u summary_end=%llu\n", label,
                static_cast<unsigned int>(summary.requested_sections),
                static_cast<unsigned int>(summary.loaded_sections),
                static_cast<unsigned long long>(summary.summary_end_offset));
    return true;
}

/** Semantic object metadata reduced to comparable deterministic lines. */
struct ObjectMetadataSnapshot {
    bool valid = false;
    std::vector<std::string> imports;
    std::vector<std::string> exports;
};

std::string format_object_metadata(const uasset_object_metadata& metadata,
                                   const uasset_inspection_object_resolution& resolution) {
    std::string line = std::to_string(metadata.kind) + "|" + std::to_string(metadata.index) + "|" +
                       std::to_string(metadata.is_asset) + "|" +
                       std::to_string(resolution.object_path_state) + "|" +
                       std::to_string(resolution.class_path_state) + "|";
    line += metadata.name.data != nullptr ? metadata.name.data : "";
    line += "|";
    line += metadata.path.data != nullptr ? metadata.path.data : "";
    line += "|";
    line += metadata.class_path.data != nullptr ? metadata.class_path.data : "";
    line += "|";
    line += resolution.class_name.data != nullptr ? resolution.class_name.data : "";
    return line;
}

ObjectMetadataSnapshot capture_object_metadata_handle(const uasset_package_inspection* inspection) {
    ObjectMetadataSnapshot snapshot{};
    if (inspection == nullptr) {
        return snapshot;
    }
    uasset_error error{};
    const auto capture_table = [&](uasset_object_kind kind, std::uint32_t count,
                                   std::vector<std::string>& lines) {
        for (std::uint32_t index = 0U; index < count; ++index) {
            uasset_object_metadata metadata{};
            uasset_inspection_object_resolution resolution{};
            if (uasset_package_inspection_get_object_metadata(inspection, kind, index, nullptr,
                                                              &metadata, &resolution,
                                                              &error) != UASSET_OK) {
                uasset_string_release(&metadata.name);
                uasset_string_release(&metadata.path);
                uasset_string_release(&metadata.class_path);
                uasset_string_release(&resolution.class_name);
                return false;
            }
            lines.push_back(format_object_metadata(metadata, resolution));
            uasset_string_release(&metadata.name);
            uasset_string_release(&metadata.path);
            uasset_string_release(&metadata.class_path);
            uasset_string_release(&resolution.class_name);
        }
        return true;
    };
    const bool imports_ok = capture_table(
        UASSET_OBJECT_IMPORT, uasset_package_inspection_import_count(inspection), snapshot.imports);
    const bool exports_ok = capture_table(
        UASSET_OBJECT_EXPORT, uasset_package_inspection_export_count(inspection), snapshot.exports);
    snapshot.valid = imports_ok && exports_ok;
    return snapshot;
}

/** Dependency snapshot reduced to comparable deterministic lines. */
struct DependencySnapshotView {
    bool valid = false;
    uasset_inspection_dependency_scope scope{};
    std::vector<std::string> classes;
    std::vector<std::string> records;
};

DependencySnapshotView
capture_dependency_snapshot(const uasset_dependency_snapshot* snapshot,
                            const uasset_inspection_dependency_scope& scope) {
    DependencySnapshotView view{};
    view.scope = scope;
    if (snapshot == nullptr) {
        return view;
    }
    uasset_error error{};
    for (std::uint32_t cls = 0U; cls < 6U; ++cls) {
        const uasset_dependency_class kind = static_cast<uasset_dependency_class>(cls);
        const std::uint32_t count = uasset_dependency_snapshot_class_count(snapshot, kind);
        for (std::uint32_t index = 0U; index < count; ++index) {
            uasset_string name{};
            if (uasset_dependency_snapshot_get_class(snapshot, kind, index, &name, &error) !=
                UASSET_OK) {
                uasset_string_release(&name);
                return view;
            }
            view.classes.push_back(std::to_string(cls) + "|" + take_string(name));
        }
    }
    const std::uint32_t record_count = uasset_dependency_snapshot_record_count(snapshot);
    for (std::uint32_t index = 0U; index < record_count; ++index) {
        uasset_dependency_record_info info{};
        uasset_string target_package{};
        uasset_string target_object_path{};
        if (uasset_dependency_snapshot_get_record(snapshot, index, &info, &target_package,
                                                  &target_object_path, &error) != UASSET_OK ||
            info.struct_size != sizeof(uasset_dependency_record_info)) {
            uasset_string_release(&target_package);
            uasset_string_release(&target_object_path);
            return view;
        }
        std::string line = std::to_string(info.source) + "|" + std::to_string(info.source_index) +
                           "|" + std::to_string(info.target_package_index) + "|" +
                           std::to_string(info.preload_category) + "|" +
                           std::to_string(info.registry_extra_flags) + "|";
        line += take_string(target_package) + "|" + take_string(target_object_path);
        view.records.push_back(std::move(line));
    }
    view.valid = true;
    return view;
}

DependencySnapshotView capture_dependencies_handle(const uasset_package_inspection* inspection,
                                                   std::uint32_t source_flags) {
    if (inspection == nullptr) {
        return {};
    }
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    uasset_error error{};
    if (uasset_package_inspection_read_dependencies(inspection, source_flags, &snapshot, &scope,
                                                    &error) != UASSET_OK ||
        snapshot == nullptr) {
        uasset_dependency_snapshot_release(snapshot);
        return {};
    }
    DependencySnapshotView view = capture_dependency_snapshot(snapshot, scope);
    uasset_dependency_snapshot_release(snapshot);
    return view;
}

bool equivalent_object_metadata(const ObjectMetadataSnapshot& left,
                                const ObjectMetadataSnapshot& right, int& failures) {
    check(left.valid && right.valid, "object metadata snapshots valid", __LINE__, failures);
    if (!left.valid || !right.valid) {
        return false;
    }
    check(left.imports.size() == GImportCount && left.exports.size() == GExportCount,
          "object metadata table counts", __LINE__, failures);
    check(left.imports == right.imports, "equivalent import object metadata", __LINE__, failures);
    check(left.exports == right.exports, "equivalent export object metadata", __LINE__, failures);
    return true;
}

bool equivalent_dependencies(const DependencySnapshotView& left,
                             const DependencySnapshotView& right, int& failures) {
    check(left.valid && right.valid, "dependency snapshots valid", __LINE__, failures);
    if (!left.valid || !right.valid) {
        return false;
    }
    check(left.scope.requested_sources == right.scope.requested_sources &&
              left.scope.present_sources == right.scope.present_sources &&
              left.scope.not_in_layout_sources == right.scope.not_in_layout_sources,
          "equivalent dependency scope", __LINE__, failures);
    check(!left.records.empty(), "dependency records present", __LINE__, failures);
    check(left.classes == right.classes, "equivalent dependency classes", __LINE__, failures);
    check(left.records == right.records, "equivalent dependency records", __LINE__, failures);
    return true;
}

/** Summary metadata and table entries reduced to comparable deterministic values. */
struct MetadataSnapshot {
    bool valid = false;
    uasset_package_inspection_summary summary{};
    std::vector<std::string> names;
    std::vector<uasset_import_info> imports;
    std::vector<uasset_export_info> exports;
    ObjectMetadataSnapshot objects;
    DependencySnapshotView dependencies;
};

MetadataSnapshot capture_metadata_handle(const uasset_package_inspection* inspection) {
    MetadataSnapshot snapshot{};
    if (inspection == nullptr) {
        return snapshot;
    }
    uasset_error error{};
    if (uasset_package_inspection_get_summary(inspection, &snapshot.summary, &error) != UASSET_OK) {
        return snapshot;
    }
    for (std::uint32_t index = 0U; index < snapshot.summary.name_count; ++index) {
        uasset_string name{};
        if (uasset_package_inspection_get_name(inspection, index, &name, &error) != UASSET_OK) {
            return snapshot;
        }
        snapshot.names.emplace_back(name.data != nullptr ? name.data : "");
        uasset_string_release(&name);
    }
    for (std::uint32_t index = 0U; index < snapshot.summary.import_count; ++index) {
        uasset_import_info info{};
        if (uasset_package_inspection_get_import(inspection, index, &info, &error) != UASSET_OK) {
            return snapshot;
        }
        snapshot.imports.push_back(info);
    }
    for (std::uint32_t index = 0U; index < snapshot.summary.export_count; ++index) {
        uasset_export_info info{};
        if (uasset_package_inspection_get_export(inspection, index, &info, &error) != UASSET_OK) {
            return snapshot;
        }
        snapshot.exports.push_back(info);
    }
    snapshot.objects = capture_object_metadata_handle(inspection);
    snapshot.dependencies = capture_dependencies_handle(inspection, GDependencySourceFlags);
    snapshot.valid = snapshot.objects.valid && snapshot.dependencies.valid;
    return snapshot;
}

MetadataSnapshot capture_metadata(const std::string& path) {
    CallerMapping mapping;
    if (!mapping.open(path)) {
        return {};
    }
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        mapping.data, mapping.size, UASSET_INSPECTION_ALL, nullptr, &error);
    if (inspection == nullptr) {
        return {};
    }
    const MetadataSnapshot snapshot = capture_metadata_handle(inspection);
    uasset_package_inspection_release(inspection);
    return snapshot;
}

bool same_name_ref(const uasset_name_ref& left, const uasset_name_ref& right) {
    return left.index == right.index && left.number == right.number;
}

bool equivalent_metadata(const MetadataSnapshot& left, const MetadataSnapshot& right,
                         int& failures) {
    check(left.valid && right.valid, "metadata snapshots valid", __LINE__, failures);
    if (!left.valid || !right.valid) {
        return false;
    }
    check(left.summary.name_count == right.summary.name_count &&
              left.summary.import_count == right.summary.import_count &&
              left.summary.export_count == right.summary.export_count &&
              left.summary.summary_end_offset == right.summary.summary_end_offset &&
              left.summary.total_header_size == right.summary.total_header_size &&
              left.summary.bulk_data_start_offset == right.summary.bulk_data_start_offset,
          "equivalent summary metadata", __LINE__, failures);
    check(left.names == right.names, "equivalent names", __LINE__, failures);
    check(left.imports.size() == right.imports.size() &&
              left.exports.size() == right.exports.size(),
          "equivalent table sizes", __LINE__, failures);
    for (std::size_t index = 0U; index < left.imports.size() && index < right.imports.size();
         ++index) {
        check(
            same_name_ref(left.imports[index].class_package, right.imports[index].class_package) &&
                same_name_ref(left.imports[index].class_name, right.imports[index].class_name) &&
                same_name_ref(left.imports[index].object_name, right.imports[index].object_name) &&
                left.imports[index].outer_index == right.imports[index].outer_index,
            "equivalent import entry", __LINE__, failures);
    }
    for (std::size_t index = 0U; index < left.exports.size() && index < right.exports.size();
         ++index) {
        check(same_name_ref(left.exports[index].object_name, right.exports[index].object_name) &&
                  left.exports[index].serial_size == right.exports[index].serial_size &&
                  left.exports[index].serial_offset == right.exports[index].serial_offset &&
                  left.exports[index].class_index == right.exports[index].class_index,
              "equivalent export entry", __LINE__, failures);
    }
    equivalent_object_metadata(left.objects, right.objects, failures);
    equivalent_dependencies(left.dependencies, right.dependencies, failures);
    return true;
}

std::uint64_t median_u64(std::vector<std::uint64_t> values) {
    if (values.empty()) {
        return 0U;
    }
    std::sort(values.begin(), values.end());
    return values[values.size() / 2U];
}

std::int64_t median_i64(std::vector<std::int64_t> values) {
    if (values.empty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    return values[values.size() / 2U];
}

double mean_u64(const std::vector<std::uint64_t>& values) {
    if (values.empty()) {
        return 0.0;
    }
    double total = 0.0;
    for (const std::uint64_t value : values) {
        total += static_cast<double>(value);
    }
    return total / static_cast<double>(values.size());
}

void report_operation(const char* operation, const char* cache,
                      const std::vector<test_fixtures::OperationMeasurement>& samples,
                      std::uint64_t logical_bytes) {
    std::vector<std::uint64_t> wall;
    std::vector<std::uint64_t> cpu;
    std::vector<std::int64_t> rss_delta;
    std::vector<std::uint64_t> rss_after;
    std::vector<std::uint64_t> peak_delta;
    std::vector<std::uint64_t> peak_after;
    std::vector<std::uint64_t> minor;
    std::vector<std::uint64_t> major;
    std::vector<std::uint64_t> rchar;
    std::vector<std::uint64_t> read_bytes;
    bool io_available = true;
    for (const test_fixtures::OperationMeasurement& sample : samples) {
        wall.push_back(sample.wall_ns);
        cpu.push_back(sample.cpu_ns);
        rss_delta.push_back(sample.rss_delta_kib);
        rss_after.push_back(sample.rss_after_kib);
        peak_delta.push_back(sample.peak_rss_delta_kib);
        peak_after.push_back(sample.peak_rss_after_kib);
        minor.push_back(sample.minor_faults);
        major.push_back(sample.major_faults);
        rchar.push_back(sample.rchar_bytes);
        read_bytes.push_back(sample.read_bytes);
        io_available = io_available && sample.io_available;
    }
    const std::uint64_t rss_after_max =
        rss_after.empty() ? 0U : *std::max_element(rss_after.begin(), rss_after.end());
    const std::uint64_t peak_delta_max =
        peak_delta.empty() ? 0U : *std::max_element(peak_delta.begin(), peak_delta.end());
    const std::uint64_t peak_after_max =
        peak_after.empty() ? 0U : *std::max_element(peak_after.begin(), peak_after.end());
    std::printf(
        "[BASELINE] operation=%s cache=%s iterations=%zu wall_us_median=%.2f wall_us_mean=%.2f "
        "cpu_us_median=%.2f cpu_us_mean=%.2f rss_delta_kib_median=%lld rss_kib_after_max=%llu "
        "peak_rss_delta_kib_max=%llu peak_rss_kib_after_max=%llu minor_faults_median=%llu "
        "minor_faults_mean=%.1f major_faults_median=%llu major_faults_mean=%.1f "
        "rchar_bytes_median=%llu rchar_bytes_max=%llu read_bytes_median=%llu "
        "read_bytes_max=%llu io_available=%d logical_bytes=%llu\n",
        operation, cache, samples.size(), static_cast<double>(median_u64(wall)) / 1000.0,
        mean_u64(wall) / 1000.0, static_cast<double>(median_u64(cpu)) / 1000.0,
        mean_u64(cpu) / 1000.0, static_cast<long long>(median_i64(rss_delta)),
        static_cast<unsigned long long>(rss_after_max),
        static_cast<unsigned long long>(peak_delta_max),
        static_cast<unsigned long long>(peak_after_max),
        static_cast<unsigned long long>(median_u64(minor)), mean_u64(minor),
        static_cast<unsigned long long>(median_u64(major)), mean_u64(major),
        static_cast<unsigned long long>(median_u64(rchar)),
        static_cast<unsigned long long>(
            rchar.empty() ? 0U : *std::max_element(rchar.begin(), rchar.end())),
        static_cast<unsigned long long>(median_u64(read_bytes)),
        static_cast<unsigned long long>(
            read_bytes.empty() ? 0U : *std::max_element(read_bytes.begin(), read_bytes.end())),
        io_available ? 1 : 0, static_cast<unsigned long long>(logical_bytes));
}

enum class BaselineOperation {
    OpenFile,
    OpenFileMapped,
    MmapInspectionSummary,
    MmapInspectionAll,
    InspectionOpenFileSummary,
    InspectionOpenFileMappedSummary,
    InspectionOpenFileNames,
    InspectionOpenFileAll,
    InspectionOpenFileMappedAll,
    InspectionOpenFileMetadata,
    InspectionOpenFileMappedMetadata,
    InspectionOpenFileDependencies,
    InspectionOpenFileMappedDependencies,
};

const char* operation_name(BaselineOperation operation) {
    switch (operation) {
    case BaselineOperation::OpenFile:
        return "open_file";
    case BaselineOperation::OpenFileMapped:
        return "open_file_mapped";
    case BaselineOperation::MmapInspectionSummary:
        return "mmap_inspection_summary";
    case BaselineOperation::MmapInspectionAll:
        return "mmap_inspection_all";
    case BaselineOperation::InspectionOpenFileSummary:
        return "inspection_open_file_summary";
    case BaselineOperation::InspectionOpenFileMappedSummary:
        return "inspection_open_file_mapped_summary";
    case BaselineOperation::InspectionOpenFileNames:
        return "inspection_open_file_names";
    case BaselineOperation::InspectionOpenFileAll:
        return "inspection_open_file_all";
    case BaselineOperation::InspectionOpenFileMappedAll:
        return "inspection_open_file_mapped_all";
    case BaselineOperation::InspectionOpenFileMetadata:
        return "inspection_open_file_metadata_open_query";
    case BaselineOperation::InspectionOpenFileMappedMetadata:
        return "inspection_open_file_mapped_metadata_open_query";
    case BaselineOperation::InspectionOpenFileDependencies:
        return "inspection_open_file_dependencies_open_read_query";
    case BaselineOperation::InspectionOpenFileMappedDependencies:
        return "inspection_open_file_mapped_dependencies_open_read_query";
    }
    return "unknown";
}

bool is_inspection_operation(BaselineOperation operation) {
    return operation == BaselineOperation::MmapInspectionSummary ||
           operation == BaselineOperation::MmapInspectionAll ||
           operation == BaselineOperation::InspectionOpenFileSummary ||
           operation == BaselineOperation::InspectionOpenFileMappedSummary ||
           operation == BaselineOperation::InspectionOpenFileNames ||
           operation == BaselineOperation::InspectionOpenFileAll ||
           operation == BaselineOperation::InspectionOpenFileMappedAll ||
           operation == BaselineOperation::InspectionOpenFileMetadata ||
           operation == BaselineOperation::InspectionOpenFileMappedMetadata ||
           operation == BaselineOperation::InspectionOpenFileDependencies ||
           operation == BaselineOperation::InspectionOpenFileMappedDependencies;
}

uint32_t inspection_flags(BaselineOperation operation) {
    switch (operation) {
    case BaselineOperation::MmapInspectionSummary:
    case BaselineOperation::InspectionOpenFileSummary:
    case BaselineOperation::InspectionOpenFileMappedSummary:
        return 0U;
    case BaselineOperation::InspectionOpenFileNames:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES);
    case BaselineOperation::InspectionOpenFileMetadata:
    case BaselineOperation::InspectionOpenFileMappedMetadata:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS);
    case BaselineOperation::InspectionOpenFileDependencies:
    case BaselineOperation::InspectionOpenFileMappedDependencies:
        return GDependencySourceFlags;
    default:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
    }
}

/** Checks payload-independence invariants for selective inspection samples. */
void check_operation_invariants(BaselineOperation operation, bool cold,
                                const std::vector<test_fixtures::OperationMeasurement>& samples,
                                std::uint64_t logical_bytes, int& failures) {
    if (samples.empty() || !is_inspection_operation(operation)) {
        return;
    }
    bool io_available = true;
    std::uint64_t rchar_max = 0U;
    std::uint64_t read_bytes_max = 0U;
    std::vector<std::uint64_t> rchar;
    for (const test_fixtures::OperationMeasurement& sample : samples) {
        io_available = io_available && sample.io_available;
        rchar.push_back(sample.rchar_bytes);
        if (sample.rchar_bytes > rchar_max) {
            rchar_max = sample.rchar_bytes;
        }
        if (sample.read_bytes > read_bytes_max) {
            read_bytes_max = sample.read_bytes;
        }
    }
    if (io_available) {
        check(rchar_max <= GMaxSelectiveRcharBytes, "selective rchar bounded by metadata size",
              __LINE__, failures);
        check(rchar_max < logical_bytes / 8U, "selective rchar far below fixture payload", __LINE__,
              failures);
        std::printf("[CONSTRAINT] operation=%s cache=%s rchar_max=%llu rchar_median=%llu "
                    "logical_bytes=%llu read_bytes_max=%llu io_available=1\n",
                    operation_name(operation), cold ? "cold" : "warm",
                    static_cast<unsigned long long>(rchar_max),
                    static_cast<unsigned long long>(median_u64(rchar)),
                    static_cast<unsigned long long>(logical_bytes),
                    static_cast<unsigned long long>(read_bytes_max));
    } else {
        std::printf("[CONSTRAINT] operation=%s cache=%s io_available=0 rchar_invariant=skipped\n",
                    operation_name(operation), cold ? "cold" : "warm");
    }
    if (!cold) {
        std::vector<std::int64_t> rss_delta;
        std::vector<std::uint64_t> minor_faults;
        for (const test_fixtures::OperationMeasurement& sample : samples) {
            rss_delta.push_back(sample.rss_delta_kib);
            minor_faults.push_back(sample.minor_faults);
        }
        const std::int64_t rss_delta_median = median_i64(rss_delta);
        const std::uint64_t minor_median = median_u64(minor_faults);
        check(rss_delta_median <= GMaxSelectiveRssDeltaKiB, "warm selective rss growth bounded",
              __LINE__, failures);
        check(minor_median <= GMaxSelectiveMinorFaults, "warm selective minor faults bounded",
              __LINE__, failures);
        std::printf("[CONSTRAINT] operation=%s cache=warm rss_delta_median=%lld "
                    "minor_faults_median=%llu\n",
                    operation_name(operation), static_cast<long long>(rss_delta_median),
                    static_cast<unsigned long long>(minor_median));
    }
}

/** Runs one operation/cache case in the current process and reports its samples. */
bool measure_operation(const std::string& path, BaselineOperation operation, bool cold,
                       std::uint64_t logical_bytes, int& failures) {
    const int iterations = cold ? GColdIterations : GWarmIterations;
    const int warmup = cold ? 0 : GWarmupIterations;
    std::vector<test_fixtures::OperationMeasurement> samples;
    uasset_error error{};
    for (int iteration = 0; iteration < warmup + iterations; ++iteration) {
        if (cold) {
            test_fixtures::evict_file_cache(path);
        }
        const test_fixtures::MeasurementStart start = test_fixtures::begin_measurement();
        bool succeeded = false;
        if (operation == BaselineOperation::OpenFile) {
            uasset_package* package = uasset_package_open_file(path.c_str(), nullptr, &error);
            const test_fixtures::OperationMeasurement measurement =
                test_fixtures::finish_measurement(start);
            if (package == nullptr) {
                check(false, "measured uasset_package_open_file", __LINE__, failures);
                break;
            }
            succeeded = true;
            if (iteration >= warmup) {
                samples.push_back(measurement);
            }
            uasset_package_release(package);
        } else if (operation == BaselineOperation::OpenFileMapped) {
            uasset_package* package =
                uasset_package_open_file_mapped(path.c_str(), nullptr, &error);
            const test_fixtures::OperationMeasurement measurement =
                test_fixtures::finish_measurement(start);
            if (package == nullptr) {
                check(false, "measured uasset_package_open_file_mapped", __LINE__, failures);
                break;
            }
            succeeded = true;
            if (iteration >= warmup) {
                samples.push_back(measurement);
            }
            uasset_package_release(package);
        } else if (operation == BaselineOperation::MmapInspectionSummary ||
                   operation == BaselineOperation::MmapInspectionAll) {
            const std::uint32_t flags = inspection_flags(operation);
            CallerMapping mapping;
            uasset_package_inspection* inspection = nullptr;
            if (mapping.open(path)) {
                inspection = uasset_package_inspection_open_memory(mapping.data, mapping.size,
                                                                   flags, nullptr, &error);
            }
            const test_fixtures::OperationMeasurement measurement =
                test_fixtures::finish_measurement(start);
            if (inspection == nullptr) {
                check(false, "measured inspection open", __LINE__, failures);
                mapping.close();
                break;
            }
            succeeded = true;
            if (iteration >= warmup) {
                samples.push_back(measurement);
            }
            uasset_package_inspection_release(inspection);
            mapping.close();
        } else {
            const std::uint32_t flags = inspection_flags(operation);
            const bool mapped =
                operation == BaselineOperation::InspectionOpenFileMappedSummary ||
                operation == BaselineOperation::InspectionOpenFileMappedAll ||
                operation == BaselineOperation::InspectionOpenFileMappedMetadata ||
                operation == BaselineOperation::InspectionOpenFileMappedDependencies;
            uasset_package_inspection* inspection =
                mapped ? uasset_package_inspection_open_file_mapped(path.c_str(), flags, nullptr,
                                                                    &error)
                       : uasset_package_inspection_open_file(path.c_str(), flags, nullptr, &error);
            if (inspection == nullptr) {
                check(false, "measured file inspection open", __LINE__, failures);
                break;
            }
            bool query_ok = true;
            const bool metadata_operation =
                operation == BaselineOperation::InspectionOpenFileMetadata ||
                operation == BaselineOperation::InspectionOpenFileMappedMetadata;
            const bool dependency_operation =
                operation == BaselineOperation::InspectionOpenFileDependencies ||
                operation == BaselineOperation::InspectionOpenFileMappedDependencies;
            uasset_error query_error{};
            if (metadata_operation) {
                const auto query_table = [&](uasset_object_kind kind, std::uint32_t count) {
                    for (std::uint32_t index = 0U; index < count; ++index) {
                        uasset_object_metadata metadata{};
                        uasset_inspection_object_resolution resolution{};
                        if (uasset_package_inspection_get_object_metadata(
                                inspection, kind, index, nullptr, &metadata, &resolution,
                                &query_error) != UASSET_OK) {
                            uasset_string_release(&metadata.name);
                            uasset_string_release(&metadata.path);
                            uasset_string_release(&metadata.class_path);
                            uasset_string_release(&resolution.class_name);
                            return false;
                        }
                        uasset_string_release(&metadata.name);
                        uasset_string_release(&metadata.path);
                        uasset_string_release(&metadata.class_path);
                        uasset_string_release(&resolution.class_name);
                    }
                    return true;
                };
                query_ok = query_table(UASSET_OBJECT_IMPORT,
                                       uasset_package_inspection_import_count(inspection)) &&
                           query_table(UASSET_OBJECT_EXPORT,
                                       uasset_package_inspection_export_count(inspection));
            } else if (dependency_operation) {
                uasset_dependency_snapshot* snapshot = nullptr;
                uasset_inspection_dependency_scope scope{};
                if (uasset_package_inspection_read_dependencies(inspection, GDependencySourceFlags,
                                                                &snapshot, &scope,
                                                                &query_error) != UASSET_OK ||
                    snapshot == nullptr) {
                    query_ok = false;
                } else {
                    for (std::uint32_t cls = 0U; cls < 6U && query_ok; ++cls) {
                        const uasset_dependency_class kind =
                            static_cast<uasset_dependency_class>(cls);
                        const std::uint32_t count =
                            uasset_dependency_snapshot_class_count(snapshot, kind);
                        for (std::uint32_t index = 0U; index < count; ++index) {
                            uasset_string name{};
                            if (uasset_dependency_snapshot_get_class(snapshot, kind, index, &name,
                                                                     &query_error) != UASSET_OK) {
                                uasset_string_release(&name);
                                query_ok = false;
                                break;
                            }
                            uasset_string_release(&name);
                        }
                    }
                    const std::uint32_t record_count =
                        uasset_dependency_snapshot_record_count(snapshot);
                    for (std::uint32_t index = 0U; index < record_count && query_ok; ++index) {
                        uasset_dependency_record_info info{};
                        uasset_string target_package{};
                        uasset_string target_object_path{};
                        if (uasset_dependency_snapshot_get_record(
                                snapshot, index, &info, &target_package, &target_object_path,
                                &query_error) != UASSET_OK) {
                            uasset_string_release(&target_package);
                            uasset_string_release(&target_object_path);
                            query_ok = false;
                            break;
                        }
                        uasset_string_release(&target_package);
                        uasset_string_release(&target_object_path);
                    }
                    uasset_dependency_snapshot_release(snapshot);
                }
            }
            const test_fixtures::OperationMeasurement measurement =
                test_fixtures::finish_measurement(start);
            if (!query_ok) {
                check(false, "measured inspection query", __LINE__, failures);
                uasset_package_inspection_release(inspection);
                break;
            }
            succeeded = true;
            if (iteration >= warmup) {
                samples.push_back(measurement);
            }
            uasset_package_inspection_release(inspection);
        }
        if (!succeeded) {
            break;
        }
    }
    report_operation(operation_name(operation), cold ? "cold" : "warm", samples, logical_bytes);
    check_operation_invariants(operation, cold, samples, logical_bytes, failures);
    return failures == 0 && static_cast<int>(samples.size()) == iterations;
}

/** Runs one case in a child process so allocator and RSS baselines stay isolated. */
bool measure_isolated(const std::string& path, BaselineOperation operation, bool cold,
                      std::uint64_t logical_bytes, int& failures) {
    std::fflush(stdout);
    const pid_t child = ::fork();
    if (child < 0) {
        check(false, "fork measurement child", __LINE__, failures);
        return false;
    }
    if (child == 0) {
        int child_failures = 0;
        const bool ok = measure_operation(path, operation, cold, logical_bytes, child_failures);
        std::fflush(stdout);
        ::_exit(ok ? 0 : 1);
    }
    int status = 0;
    pid_t waited = ::waitpid(child, &status, 0);
    while (waited < 0 && errno == EINTR) {
        waited = ::waitpid(child, &status, 0);
    }
    const bool ok = waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    check(ok, "measurement child exit", __LINE__, failures);
    return ok;
}

/** Validates that all baseline paths open the fixture and expose F1 metadata. */
void validate_fixture(const std::string& path, const char* label, std::uint64_t expected_size,
                      int& failures) {
    uasset_error error{};
    uasset_package* file_package = uasset_package_open_file(path.c_str(), nullptr, &error);
    check(file_package != nullptr, "uasset_package_open_file fixture", __LINE__, failures);
    if (file_package != nullptr) {
        check(uasset_package_is_memory_mapped(file_package) == 0U, "open_file is not memory mapped",
              __LINE__, failures);
        verify_opened_package(file_package, expected_size, "open_file", failures);
        uasset_package_release(file_package);
    }
    uasset_package* mapped_package = uasset_package_open_file_mapped(path.c_str(), nullptr, &error);
    check(mapped_package != nullptr, "uasset_package_open_file_mapped fixture", __LINE__, failures);
    if (mapped_package != nullptr) {
        check(uasset_package_is_memory_mapped(mapped_package) == 1U,
              "open_file_mapped is memory mapped", __LINE__, failures);
        verify_opened_package(mapped_package, expected_size, "open_file_mapped", failures);
        uasset_package_release(mapped_package);
    }
    const MetadataSnapshot reference = capture_metadata(path);
    check(reference.valid, "reference memory ALL metadata", __LINE__, failures);
    check(reference.objects.valid && reference.objects.imports.size() == GImportCount &&
              reference.objects.exports.size() == GExportCount,
          "reference semantic object metadata", __LINE__, failures);
    check(reference.dependencies.valid && !reference.dependencies.records.empty(),
          "reference dependency snapshot", __LINE__, failures);
    std::printf("[VERIFY] %s reference_objects imports=%zu exports=%zu dependency_classes=%zu "
                "dependency_records=%zu requested=%u present=%u not_in_layout=%u\n",
                label, reference.objects.imports.size(), reference.objects.exports.size(),
                reference.dependencies.classes.size(), reference.dependencies.records.size(),
                static_cast<unsigned int>(reference.dependencies.scope.requested_sources),
                static_cast<unsigned int>(reference.dependencies.scope.present_sources),
                static_cast<unsigned int>(reference.dependencies.scope.not_in_layout_sources));
    CallerMapping validation_mapping;
    const bool validation_mapping_open = validation_mapping.open(path);
    check(validation_mapping_open, "validation mapping open", __LINE__, failures);
    if (validation_mapping_open) {
        uasset_package_inspection* memory_summary = uasset_package_inspection_open_memory(
            validation_mapping.data, validation_mapping.size, 0U, nullptr, &error);
        check(memory_summary != nullptr, "summary-only inspection fixture", __LINE__, failures);
        if (memory_summary != nullptr) {
            verify_inspection(memory_summary, expected_size, 0U, "inspection_summary_only",
                              failures);
            uasset_package_inspection_release(memory_summary);
        }
        uasset_package_inspection* memory_all =
            uasset_package_inspection_open_memory(validation_mapping.data, validation_mapping.size,
                                                  UASSET_INSPECTION_ALL, nullptr, &error);
        check(memory_all != nullptr, "ALL inspection fixture", __LINE__, failures);
        if (memory_all != nullptr) {
            verify_inspection(memory_all, expected_size, UASSET_INSPECTION_ALL, "inspection_all",
                              failures);
            const MetadataSnapshot snapshot = capture_metadata_handle(memory_all);
            equivalent_metadata(reference, snapshot, failures);
            uasset_package_inspection_release(memory_all);
        }
    }
    validation_mapping.close();

    // File and mapped selective opens must match the memory ALL metadata.
    for (int mapped_index = 0; mapped_index < 2; ++mapped_index) {
        const bool mapped = mapped_index != 0;
        uasset_package_inspection* summary =
            mapped ? uasset_package_inspection_open_file_mapped(path.c_str(), 0U, nullptr, &error)
                   : uasset_package_inspection_open_file(path.c_str(), 0U, nullptr, &error);
        check(summary != nullptr, "file summary inspection fixture", __LINE__, failures);
        if (summary != nullptr) {
            verify_inspection(summary, expected_size, 0U,
                              mapped ? "inspection_file_mapped_summary" : "inspection_file_summary",
                              failures);
            uasset_package_inspection_release(summary);
        }
        uasset_package_inspection* names =
            mapped ? uasset_package_inspection_open_file_mapped(
                         path.c_str(), UASSET_INSPECTION_NAMES, nullptr, &error)
                   : uasset_package_inspection_open_file(path.c_str(), UASSET_INSPECTION_NAMES,
                                                         nullptr, &error);
        check(names != nullptr, "file names inspection fixture", __LINE__, failures);
        if (names != nullptr) {
            uasset_package_inspection_summary summary_info{};
            check(uasset_package_inspection_get_summary(names, &summary_info, &error) == UASSET_OK,
                  "get names summary", __LINE__, failures);
            check(summary_info.file_size == expected_size, "names summary file_size", __LINE__,
                  failures);
            check(summary_info.loaded_sections == UASSET_INSPECTION_NAMES, "names loaded sections",
                  __LINE__, failures);
            check(uasset_package_inspection_name_count(names) == GNameCount, "names count",
                  __LINE__, failures);
            check(uasset_package_inspection_import_count(names) == 0U,
                  "names does not load imports", __LINE__, failures);
            check(uasset_package_inspection_export_count(names) == 0U,
                  "names does not load exports", __LINE__, failures);
            for (std::uint32_t index = 0U; index < GNameCount; ++index) {
                uasset_string name{};
                check(uasset_package_inspection_get_name(names, index, &name, &error) == UASSET_OK,
                      "get names entry", __LINE__, failures);
                if (index < reference.names.size()) {
                    check(std::string(name.data != nullptr ? name.data : "") ==
                              reference.names[index],
                          "names entry matches reference", __LINE__, failures);
                }
                uasset_string_release(&name);
            }
            std::printf("[VERIFY] %s names loaded=%u\n", label,
                        static_cast<unsigned int>(summary_info.loaded_sections));
            uasset_package_inspection_release(names);
        }
        uasset_package_inspection* all =
            mapped ? uasset_package_inspection_open_file_mapped(path.c_str(), UASSET_INSPECTION_ALL,
                                                                nullptr, &error)
                   : uasset_package_inspection_open_file(path.c_str(), UASSET_INSPECTION_ALL,
                                                         nullptr, &error);
        check(all != nullptr, "file ALL inspection fixture", __LINE__, failures);
        if (all != nullptr) {
            verify_inspection(all, expected_size, UASSET_INSPECTION_ALL,
                              mapped ? "inspection_file_mapped_all" : "inspection_file_all",
                              failures);
            const MetadataSnapshot snapshot = capture_metadata_handle(all);
            equivalent_metadata(reference, snapshot, failures);
            uasset_package_inspection_release(all);
        }
        const char* backing = mapped ? "mapped" : "file";
        const std::uint32_t metadata_sections =
            static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS);
        uasset_package_inspection* metadata_inspection =
            mapped ? uasset_package_inspection_open_file_mapped(path.c_str(), metadata_sections,
                                                                nullptr, &error)
                   : uasset_package_inspection_open_file(path.c_str(), metadata_sections, nullptr,
                                                         &error);
        check(metadata_inspection != nullptr, "metadata inspection fixture", __LINE__, failures);
        if (metadata_inspection != nullptr) {
            const ObjectMetadataSnapshot metadata =
                capture_object_metadata_handle(metadata_inspection);
            check(metadata.valid, "file metadata snapshot valid", __LINE__, failures);
            equivalent_object_metadata(reference.objects, metadata, failures);
            std::printf("[VERIFY] %s inspection_%s_metadata imports=%zu exports=%zu\n", label,
                        backing, metadata.imports.size(), metadata.exports.size());
            uasset_package_inspection_release(metadata_inspection);
        }
        uasset_package_inspection* dependency_inspection =
            mapped ? uasset_package_inspection_open_file_mapped(
                         path.c_str(), GDependencySourceFlags, nullptr, &error)
                   : uasset_package_inspection_open_file(path.c_str(), GDependencySourceFlags,
                                                         nullptr, &error);
        check(dependency_inspection != nullptr, "dependency inspection fixture", __LINE__,
              failures);
        if (dependency_inspection != nullptr) {
            const DependencySnapshotView dependencies =
                capture_dependencies_handle(dependency_inspection, GDependencySourceFlags);
            check(dependencies.valid, "file dependency snapshot valid", __LINE__, failures);
            equivalent_dependencies(reference.dependencies, dependencies, failures);
            std::printf("[VERIFY] %s inspection_%s_dependencies classes=%zu records=%zu\n", label,
                        backing, dependencies.classes.size(), dependencies.records.size());
            uasset_package_inspection_release(dependency_inspection);
        }
        // The decoded snapshot must remain usable after its inspection handle is released.
        {
            const std::uint32_t dependency_sections =
                static_cast<std::uint32_t>(GDependencySourceFlags);
            uasset_package_inspection* lifetime_inspection =
                mapped ? uasset_package_inspection_open_file_mapped(
                             path.c_str(), dependency_sections, nullptr, &error)
                       : uasset_package_inspection_open_file(path.c_str(), dependency_sections,
                                                             nullptr, &error);
            check(lifetime_inspection != nullptr, "lifetime inspection fixture", __LINE__,
                  failures);
            if (lifetime_inspection != nullptr) {
                uasset_dependency_snapshot* survivor = nullptr;
                uasset_inspection_dependency_scope scope{};
                check(uasset_package_inspection_read_dependencies(lifetime_inspection,
                                                                  GDependencySourceFlags, &survivor,
                                                                  &scope, &error) == UASSET_OK &&
                          survivor != nullptr,
                      "read dependency survivor", __LINE__, failures);
                uasset_package_inspection_release(lifetime_inspection);
                if (survivor != nullptr) {
                    const DependencySnapshotView survivor_view =
                        capture_dependency_snapshot(survivor, scope);
                    check(survivor_view.valid, "survivor snapshot usable", __LINE__, failures);
                    equivalent_dependencies(reference.dependencies, survivor_view, failures);
                    uasset_dependency_snapshot_release(survivor);
                    std::printf("[VERIFY] %s inspection_%s_dependency_lifetime records=%zu\n",
                                label, backing, survivor_view.records.size());
                }
                uasset_dependency_snapshot_release(nullptr);
            }
        }
    }
}

bool run_baseline(const std::string& base_path) {
    int failures = 0;
    struct Fixture {
        std::string path;
        const char* label;
        std::uint64_t bytes;
    };
    const Fixture fixtures[3] = {
        {base_path + ".selective_baseline_1mib.uasset", "1mib", GSmallFixtureBytes},
        {base_path + ".selective_baseline.uasset", "16mib", GLargeFixtureBytes},
        {base_path + ".selective_baseline_64mib.uasset", "64mib", GHugeFixtureBytes},
    };
    for (const Fixture& fixture : fixtures) {
        check(test_fixtures::write_padded_f1_package(fixture.path, fixture.bytes),
              "write padded fixture", __LINE__, failures);
    }
    if (failures != 0) {
        for (const Fixture& fixture : fixtures) {
            std::remove(fixture.path.c_str());
        }
        return false;
    }

    const MetadataSnapshot small_metadata = capture_metadata(fixtures[0].path);
    const MetadataSnapshot large_metadata = capture_metadata(fixtures[1].path);
    const MetadataSnapshot huge_metadata = capture_metadata(fixtures[2].path);
    equivalent_metadata(small_metadata, large_metadata, failures);
    equivalent_metadata(large_metadata, huge_metadata, failures);
    if (failures != 0) {
        for (const Fixture& fixture : fixtures) {
            std::remove(fixture.path.c_str());
        }
        return false;
    }

    const BaselineOperation operations[13] = {
        BaselineOperation::OpenFile,
        BaselineOperation::OpenFileMapped,
        BaselineOperation::MmapInspectionSummary,
        BaselineOperation::MmapInspectionAll,
        BaselineOperation::InspectionOpenFileSummary,
        BaselineOperation::InspectionOpenFileMappedSummary,
        BaselineOperation::InspectionOpenFileNames,
        BaselineOperation::InspectionOpenFileAll,
        BaselineOperation::InspectionOpenFileMappedAll,
        BaselineOperation::InspectionOpenFileMetadata,
        BaselineOperation::InspectionOpenFileMappedMetadata,
        BaselineOperation::InspectionOpenFileDependencies,
        BaselineOperation::InspectionOpenFileMappedDependencies,
    };
    for (const Fixture& fixture : fixtures) {
        std::printf("[FIXTURE] label=%s path=%s bytes=%llu names=%u imports=%u exports=%u\n",
                    fixture.label, fixture.path.c_str(),
                    static_cast<unsigned long long>(fixture.bytes), GNameCount, GImportCount,
                    GExportCount);
        validate_fixture(fixture.path, fixture.label, fixture.bytes, failures);
        for (int cache_index = 0; cache_index < 2; ++cache_index) {
            const bool cold = cache_index == 1;
            for (const BaselineOperation operation : operations) {
                measure_isolated(fixture.path, operation, cold, fixture.bytes, failures);
            }
        }
        std::remove(fixture.path.c_str());
    }
    std::printf("[INFO] cold cache uses fsync + posix_fadvise(POSIX_FADV_DONTNEED): best effort "
                "page-cache eviction, not root-level drop_caches; rchar is syscall volume, "
                "read_bytes is block-layer accounting; logical_bytes is fixture bytes available "
                "to the operation; mapped inspection reports fault/read_bytes effects without "
                "whole-file explicit reads; metadata/dependency operations measure inspection "
                "open plus semantic query output traversal and query output release, excluding "
                "inspection handle release; metric assertions are fixed metadata bounds rather "
                "than timing thresholds\n");
    return failures == 0;
}

bool run_once(const std::string& base_path) {
    if (!GBaselineExecuted) {
        GBaselinePassed = run_baseline(base_path);
        GBaselineExecuted = true;
    }
    return GBaselinePassed;
}

} // namespace

#endif

int main(int argc, char** argv) {
#if defined(__linux__)
    const std::string base_path = argc > 1 ? argv[1] : "/tmp/opencode/libuasset_selective_baseline";
    const bool passed = rc::check("extended.package.selective_inspection_baseline",
                                  [&base_path] { RC_ASSERT(run_once(base_path)); });
    return passed ? 0 : 1;
#else
    (void)argc;
    (void)argv;
    std::printf("[SKIP] extended.package.selective_inspection_baseline requires Linux metrics\n");
    return 0;
#endif
}
