// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_writer.h"
#include "validation/validation_report.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kTableOffset = 8U;
constexpr std::uint32_t kWordBytes = 4U;

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (std::uint32_t index = 0U; index < kWordBytes; ++index) {
        const std::uint32_t shift = swapped ? (kWordBytes - 1U - index) : index;
        out.push_back(static_cast<std::uint8_t>((raw >> (8U * shift)) & 0xFFU));
    }
}

void patch_i32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value,
               bool swapped) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (std::uint32_t index = 0U; index < kWordBytes; ++index) {
        const std::uint32_t shift = swapped ? (kWordBytes - 1U - index) : index;
        bytes[offset + index] = static_cast<std::uint8_t>((raw >> (8U * shift)) & 0xFFU);
    }
}

bool add_object_class_import(libuasset::Package& package, std::int32_t& out_class_index) {
    std::uint32_t core_name = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_name = 0U;
    std::uint32_t object_name = 0U;
    if (!package.add_name("/Script/CoreUObject", core_name) ||
        !package.add_name("Package", package_name) || !package.add_name("Class", class_name) ||
        !package.add_name("Object", object_name)) {
        return false;
    }
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    std::uint32_t import_index = 0U;
    if (!package.add_import(package_import, import_index)) {
        return false;
    }
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    object_import.outer_index = -1;
    if (!package.add_import(object_import, import_index)) {
        return false;
    }
    out_class_index = -static_cast<std::int32_t>(import_index + 1U);
    return true;
}

libuasset::ValueResult<libuasset::Package>
make_package(bool swapped, const std::vector<std::vector<std::int32_t>>& depends_rows) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    if (!created) {
        return created;
    }
    created->byte_swapped = swapped;
    created->summary.byte_swapped = swapped;
    created->summary.versions.legacy_file_version = -7;
    created->summary.versions.ue4 = 507;
    created->summary.versions.ue5 = 0;
    created->summary.versions.licensee = 0;
    std::uint32_t name_index = 0U;
    if (!created->add_name("DependencyAsset", name_index) ||
        !created->add_name("DependencyOther", name_index)) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::malformed_structure, "add_name"));
    }
    std::int32_t class_index = 0;
    if (!add_object_class_import(*created, class_index)) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::malformed_structure, "add_import"));
    }
    libuasset::ExportEntry entry;
    entry.class_index = class_index;
    entry.object_name.index = 1;
    entry.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    if (!created->add_export(entry, {}, export_index)) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::malformed_structure, "add_export"));
    }
    created->depends_map.present = true;
    created->depends_map.export_dependencies = depends_rows;
    return created;
}

void test_read_lenient_warning_and_out_of_range() {
    for (const bool swapped : {false, true}) {
        {
            std::vector<std::uint8_t> bytes(kTableOffset, 0U);
            append_i32(bytes, 1, swapped);
            append_i32(bytes, 0, swapped);
            libuasset::BinaryReader reader(bytes, swapped);
            libuasset::DependsMap map;
            libuasset::Diagnostics diagnostics;
            std::uint64_t end = 0U;
            const libuasset::Status status =
                map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 1, bytes.size(),
                         libuasset::ParseLimits{}, diagnostics, end);
            CHECK(status.has_value());
            bool saw_null_warning = false;
            for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
                if (diagnostic.severity == libuasset::Severity::warning &&
                    diagnostic.section == "depends-map" &&
                    diagnostic.message.find("null package index") != std::string::npos) {
                    saw_null_warning = true;
                }
            }
            CHECK(saw_null_warning);
        }
        {
            std::vector<std::uint8_t> bytes(kTableOffset, 0U);
            append_i32(bytes, 0, swapped);
            libuasset::BinaryReader reader(bytes, swapped);
            libuasset::DependsMap map;
            libuasset::Diagnostics diagnostics;
            std::uint64_t end = 0U;
            const libuasset::Status status =
                map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 1, bytes.size(),
                         libuasset::ParseLimits{}, diagnostics, end);
            CHECK(status.has_value() && diagnostics.items().empty());
        }
        {
            std::vector<std::uint8_t> bytes(kTableOffset, 0U);
            append_i32(bytes, 1, swapped);
            append_i32(bytes, 2, swapped); // export_count 1 -> out of range
            libuasset::BinaryReader reader(bytes, swapped);
            libuasset::DependsMap map;
            libuasset::Diagnostics diagnostics;
            std::uint64_t end = 0U;
            const libuasset::Status status =
                map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 1, bytes.size(),
                         libuasset::ParseLimits{}, diagnostics, end);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            }
        }
    }
}

void test_package_write_rejects_null_and_out_of_range() {
    for (const bool swapped : {false, true}) {
        {
            libuasset::ValueResult<libuasset::Package> package = make_package(swapped, {{}});
            CHECK(package.has_value());
            if (package) {
                libuasset::ValueResult<libuasset::WriteResult> written =
                    libuasset::serialize_package(*package);
                CHECK(written.has_value());
            }
        }
        {
            libuasset::ValueResult<libuasset::Package> package = make_package(swapped, {{0}});
            CHECK(package.has_value());
            if (package) {
                libuasset::ValueResult<libuasset::WriteResult> written =
                    libuasset::serialize_package(*package);
                CHECK(!written.has_value());
                if (!written) {
                    CHECK(written.error().category ==
                          libuasset::ErrorCategory::malformed_structure);
                    CHECK(written.error().section == "depends-map");
                    CHECK(written.error().no_output);
                }
            }
        }
        {
            libuasset::ValueResult<libuasset::Package> package = make_package(swapped, {{2}});
            CHECK(package.has_value());
            if (package) {
                libuasset::ValueResult<libuasset::WriteResult> written =
                    libuasset::serialize_package(*package);
                CHECK(!written.has_value());
                if (!written) {
                    CHECK(written.error().category ==
                          libuasset::ErrorCategory::malformed_structure);
                    CHECK(written.error().section == "depends-map");
                }
            }
        }
    }
}

void test_strict_load_and_report_surface_null_dependency() {
    for (const bool swapped : {false, true}) {
        libuasset::ValueResult<libuasset::Package> package = make_package(swapped, {{1}});
        CHECK(package.has_value());
        if (!package) {
            continue;
        }
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*package);
        CHECK(written.has_value());
        if (!written) {
            continue;
        }
        std::vector<std::uint8_t> bytes = written->bytes;
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK(loaded.has_value());
        if (!loaded) {
            continue;
        }
        CHECK(loaded->summary.depends_offset > 0);
        patch_i32(bytes, static_cast<std::size_t>(loaded->summary.depends_offset) + 4U, 0, swapped);

        libuasset::OpenOptions lenient_options;
        libuasset::ValueResult<libuasset::Package> lenient =
            libuasset::load_package_from_memory(bytes, lenient_options);
        CHECK(lenient.has_value());
        if (lenient) {
            bool saw_warning = false;
            for (const libuasset::Diagnostic& diagnostic : lenient->diagnostics.items()) {
                if (diagnostic.message.find("null package index") != std::string::npos) {
                    saw_warning = true;
                }
            }
            CHECK(saw_warning);
            libuasset::ValidationReportOptions strict_report_options;
            strict_report_options.validation_mode = libuasset::ValidationMode::strict;
            const libuasset::ValidationReport report =
                libuasset::build_validation_report(*lenient, {}, strict_report_options);
            bool saw_error = false;
            for (const libuasset::ValidationReportEntry& entry : report.entries) {
                if (entry.diagnostic.severity == libuasset::Severity::error &&
                    entry.diagnostic.section == "depends-map" &&
                    entry.diagnostic.message.find("null package index") != std::string::npos) {
                    saw_error = true;
                }
            }
            CHECK(saw_error);
        }

        libuasset::OpenOptions strict_options;
        strict_options.validation_mode = libuasset::ValidationMode::strict;
        libuasset::ValueResult<libuasset::Package> strict =
            libuasset::load_package_from_memory(bytes, strict_options);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(strict.error().section == "depends-map");
        }
    }
}

} // namespace

int main() {
    test_read_lenient_warning_and_out_of_range();
    test_package_write_rejects_null_and_out_of_range();
    test_strict_load_and_report_surface_null_dependency();
    return GFailures == 0 ? 0 : 1;
}
