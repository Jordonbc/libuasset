// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/validation_report.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t GSourceSize = 4096U;
constexpr std::int32_t GTotalHeaderSize = 2048;
constexpr std::uint64_t GEndTagOffset = 4092U;
constexpr std::uint64_t GSavedHashOffset = 44U;
constexpr std::int32_t GMetadataOffset = 100;
constexpr std::uint64_t GFindingOffset = 50U;

void init_valid_package(uasset_package& handle) {
    handle = uasset_package{};
    libuasset::Package& package = handle.package;
    package.loaded_from_source = true;
    package.original_bytes = libuasset::ByteStorage(std::vector<std::uint8_t>(GSourceSize, 0U));
    package.summary = libuasset::make_default_summary();
    package.summary.total_header_size = GTotalHeaderSize;
    package.summary.saved_hash_offset = GSavedHashOffset;
    package.end_tag_offset = GEndTagOffset;
}

uasset_validation_report* make_report(uasset_package& handle, bool& ok) {
    uasset_validation_report* report = nullptr;
    uasset_error error = {};
    const uasset_status status = uasset_package_validate_layers(&handle, &report, &error);
    ok = status == UASSET_OK && report != nullptr;
    return report;
}

void test_valid_report() {
    uasset_package handle{};
    init_valid_package(handle);
    bool ok = false;
    uasset_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_validation_report_count(report) == 0U);
    for (std::uint32_t layer = 0U; layer < 3U; ++layer) {
        uasset_validation_layer_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_validation_report_layer_info(report, layer, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
        CHECK(info.layer == layer);
        CHECK(info.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_PASS));
        CHECK(info.finding_count == 0U);
    }
    uasset_validation_report_release(report);
}

void test_structural_layer() {
    uasset_package handle{};
    init_valid_package(handle);
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.outer_index = 0;
    entry.object_name = {0, 0};
    entry.serial_size = 10;
    entry.serial_offset = 0;
    entry.first_export_dependency = -1;
    handle.package.exports.push_back(entry);
    const std::size_t diagnostics_before = handle.package.diagnostics.items().size();

    bool ok = false;
    uasset_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    CHECK(handle.package.diagnostics.items().size() == diagnostics_before);
    uasset_validation_layer_info structural{};
    uasset_validation_layer_info semantic{};
    uasset_validation_layer_info compatibility{};
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                              &structural, nullptr) == UASSET_OK);
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                              &semantic, nullptr) == UASSET_OK);
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                              &compatibility, nullptr) == UASSET_OK);
    CHECK(structural.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
    CHECK(structural.finding_count >= 1U);
    CHECK(semantic.finding_count == 0U &&
          semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_PASS));
    CHECK(compatibility.finding_count == 0U);

    bool found = false;
    for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
        uasset_validation_finding_info info;
        std::memset(&info, 0x5A, sizeof(info));
        uasset_string message{};
        CHECK(uasset_validation_report_get(report, index, &info, &message, nullptr) == UASSET_OK);
        if (info.layer == UASSET_VALIDATION_LAYER_STRUCTURAL &&
            info.severity == UASSET_SEVERITY_ERROR &&
            std::string(info.category) == "malformed-structure" &&
            std::string(message.data, message.length).find("overlaps the package header") !=
                std::string::npos) {
            found = true;
        }
        uasset_string_release(&message);
    }
    CHECK(found);
    uasset_validation_report_release(report);
}

void test_semantic_layer() {
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(
            libuasset::Severity::warning, libuasset::ErrorCategory::malformed_property,
            "Duplicate map key preserved in property 'Map'", "property-values", true,
            GFindingOffset, "export[0].Map", "unique-map-key");
        bool ok = false;
        uasset_validation_report* report = make_report(handle, ok);
        CHECK(ok);
        if (report == nullptr) {
            return;
        }
        uasset_validation_layer_info structural{};
        uasset_validation_layer_info semantic{};
        uasset_validation_layer_info compatibility{};
        CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                                  &structural, nullptr) == UASSET_OK);
        CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == UASSET_OK);
        CHECK(uasset_validation_report_layer_info(report,
                                                  UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                  &compatibility, nullptr) == UASSET_OK);
        CHECK(structural.finding_count == 0U);
        CHECK(semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_WARNING));
        CHECK(semantic.finding_count >= 1U);
        CHECK(compatibility.finding_count == 0U);

        uasset_validation_finding_info info;
        std::memset(&info, 0x5A, sizeof(info));
        uasset_string message{};
        CHECK(uasset_validation_report_get(report, 0U, &info, &message, nullptr) == UASSET_OK);
        CHECK(info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
        CHECK(info.severity == UASSET_SEVERITY_WARNING);
        CHECK(info.has_offset == 1U && info.offset == GFindingOffset);
        CHECK(info.no_output == 0U);
        CHECK(std::string(info.category) == "malformed-property");
        CHECK(std::string(info.section) == "property-values");
        CHECK(std::string(info.path) == "export[0].Map");
        CHECK(std::string(info.limit) == "unique-map-key");
        CHECK(message.data != nullptr &&
              std::string(message.data, message.length).find("Duplicate map key") !=
                  std::string::npos);
        uasset_string_release(&message);
        uasset_validation_report_release(report);
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.metadata.present = true;
        handle.package.metadata.offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.metadata.end_offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.summary.metadata_offset = GMetadataOffset;
        bool ok = false;
        uasset_validation_report* report = make_report(handle, ok);
        CHECK(ok);
        if (report == nullptr) {
            return;
        }
        bool found = false;
        for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
            uasset_validation_finding_info info;
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, index, &info, &message, nullptr) ==
                  UASSET_OK);
            if (info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA &&
                std::string(message.data, message.length).find("contains no object or root") !=
                    std::string::npos) {
                found = true;
            }
            uasset_string_release(&message);
        }
        CHECK(found);
        uasset_validation_report_release(report);
    }
}

void check_compatibility_case(uasset_package& handle, const char* expected_category) {
    bool ok = false;
    uasset_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    uasset_validation_layer_info structural{};
    uasset_validation_layer_info semantic{};
    uasset_validation_layer_info compatibility{};
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                              &structural, nullptr) == UASSET_OK);
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                              &semantic, nullptr) == UASSET_OK);
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                              &compatibility, nullptr) == UASSET_OK);
    CHECK(structural.finding_count == 0U &&
          structural.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_PASS));
    CHECK(semantic.finding_count == 0U &&
          semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_PASS));
    CHECK(compatibility.finding_count >= 1U);
    CHECK(compatibility.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));

    bool found = false;
    for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
        uasset_validation_finding_info info;
        uasset_string message{};
        CHECK(uasset_validation_report_get(report, index, &info, &message, nullptr) == UASSET_OK);
        if (info.layer == UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE &&
            info.severity == UASSET_SEVERITY_ERROR &&
            std::string(info.category) == expected_category) {
            found = true;
        }
        uasset_string_release(&message);
    }
    CHECK(found);
    uasset_validation_report_release(report);
}

void test_compatibility_layer() {
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.package_flags = libuasset::package_flags::kCooked;
        check_compatibility_case(handle, "unsupported-cooked");
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.versions.ue4 = 213;
        check_compatibility_case(handle, "unsupported-version");
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.cell_export_count = 1;
        check_compatibility_case(handle, "unsupported-operation");
    }
}

uasset_validation_report* make_report_with_mode(uasset_package& handle, std::uint8_t mode, bool& ok,
                                                const uasset_property_value* value = nullptr) {
    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    options.validation_mode = mode;
    uasset_validation_report* report = nullptr;
    uasset_error error{};
    const uasset_status status =
        uasset_package_validate_layers_with_options(&handle, value, &options, &report, &error);
    ok = status == UASSET_OK && report != nullptr;
    return report;
}

void test_semantic_validation_modes() {
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(
            libuasset::Severity::warning, libuasset::ErrorCategory::malformed_property,
            "Duplicate map key preserved in property 'Map'", "property-values", true,
            GFindingOffset, "export[0].Map", "unique-map-key");
        bool lenient_ok = false;
        uasset_validation_report* lenient = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT), lenient_ok);
        CHECK(lenient_ok);
        if (lenient != nullptr) {
            uasset_validation_layer_info semantic{};
            CHECK(uasset_validation_report_layer_info(lenient,
                                                      UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                      &semantic, nullptr) == UASSET_OK);
            CHECK(semantic.outcome ==
                  static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_WARNING));
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(lenient, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.severity == UASSET_SEVERITY_WARNING && info.no_output == 0U);
            uasset_string_release(&message);
            uasset_validation_report_release(lenient);
        }

        bool strict_ok = false;
        uasset_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT), strict_ok);
        CHECK(strict_ok);
        if (strict != nullptr) {
            uasset_validation_layer_info semantic{};
            CHECK(uasset_validation_report_layer_info(strict,
                                                      UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                      &semantic, nullptr) == UASSET_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(strict, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
            CHECK(info.severity == UASSET_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(info.has_offset == 1U && info.offset == GFindingOffset);
            CHECK(std::string(info.category) == "malformed-property");
            CHECK(std::string(info.section) == "property-values");
            CHECK(std::string(info.path) == "export[0].Map");
            CHECK(std::string(info.limit) == "unique-map-key");
            CHECK(message.data != nullptr &&
                  std::string(message.data, message.length).find("Duplicate map key") !=
                      std::string::npos);
            uasset_string_release(&message);
            uasset_validation_report_release(strict);
        }

        bool suppress_ok = false;
        uasset_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS),
            suppress_ok);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(uasset_validation_report_count(suppressed) == 0U);
            uasset_validation_layer_info semantic{};
            CHECK(uasset_validation_report_layer_info(suppressed,
                                                      UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                      &semantic, nullptr) == UASSET_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_PASS));
            CHECK(semantic.finding_count == 0U);
            uasset_validation_report_release(suppressed);
        }
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.metadata.present = true;
        handle.package.metadata.offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.metadata.end_offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.summary.metadata_offset = GMetadataOffset;

        bool strict_ok = false;
        uasset_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT), strict_ok);
        CHECK(strict_ok);
        if (strict != nullptr) {
            bool found_error = false;
            for (std::uint32_t index = 0U; index < uasset_validation_report_count(strict);
                 ++index) {
                uasset_validation_finding_info info{};
                uasset_string message{};
                CHECK(uasset_validation_report_get(strict, index, &info, &message, nullptr) ==
                      UASSET_OK);
                if (info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA &&
                    info.severity == UASSET_SEVERITY_ERROR &&
                    std::string(message.data, message.length).find("contains no object or root") !=
                        std::string::npos) {
                    found_error = true;
                    CHECK(info.no_output == 1U);
                    CHECK(std::string(info.category) == "malformed-structure");
                    CHECK(std::string(info.section) == "package-metadata");
                    CHECK(std::string(info.path) == "package-metadata");
                    CHECK(std::string(info.limit) == "strict-semantic");
                }
                uasset_string_release(&message);
            }
            CHECK(found_error);
            uasset_validation_layer_info semantic{};
            CHECK(uasset_validation_report_layer_info(strict,
                                                      UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                      &semantic, nullptr) == UASSET_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
            uasset_validation_report_release(strict);
        }

        bool suppress_ok = false;
        uasset_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS),
            suppress_ok);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(uasset_validation_report_count(suppressed) == 0U);
            uasset_validation_report_release(suppressed);
        }
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        uasset_property_value value{};
        libuasset::Diagnostic conversion;
        conversion.severity = libuasset::Severity::warning;
        conversion.category = libuasset::ErrorCategory::none;
        conversion.message = "Lossy numeric conversion truncated value";
        conversion.section = "property-convert";
        conversion.has_offset = true;
        conversion.offset = GFindingOffset;
        value.document.diagnostics.push_back(std::move(conversion));
        bool strict_ok = false;
        uasset_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT), strict_ok, &value);
        CHECK(strict_ok);
        if (strict != nullptr) {
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(strict, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
            CHECK(info.severity == UASSET_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(std::string(info.category) == "malformed-property");
            CHECK(std::string(info.section) == "property-convert");
            CHECK(std::string(info.path) == "property-convert");
            CHECK(std::string(info.limit) == "strict-semantic");
            uasset_string_release(&message);
            uasset_validation_report_release(strict);
        }
        bool suppress_ok = false;
        uasset_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS),
            suppress_ok, &value);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(uasset_validation_report_count(suppressed) == 0U);
            uasset_validation_report_release(suppressed);
        }
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(libuasset::Severity::warning, libuasset::ErrorCategory::none,
                                       "Unknown custom version GUID preserved", "custom-versions",
                                       true, 24U);
        for (std::uint8_t mode :
             {static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT),
              static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS)}) {
            bool ok = false;
            uasset_validation_report* report = make_report_with_mode(handle, mode, ok);
            CHECK(ok);
            if (report == nullptr) {
                continue;
            }
            uasset_validation_layer_info compatibility{};
            CHECK(uasset_validation_report_layer_info(report,
                                                      UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                      &compatibility, nullptr) == UASSET_OK);
            CHECK(compatibility.finding_count == 1U);
            CHECK(compatibility.outcome ==
                  static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_WARNING));
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.severity == UASSET_SEVERITY_WARNING && info.no_output == 0U);
            uasset_string_release(&message);
            uasset_validation_report_release(report);
        }
    }
}

void test_data_resource_offset_validation_policy() {
    constexpr std::uint64_t kDataResourceFieldOffset = 304U;
    constexpr std::uint64_t kSummaryEndOffset = 308U;
    for (std::uint8_t mode :
         {static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT),
          static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT),
          static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS)}) {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = 0;
        handle.package.summary.summary_end_offset = kSummaryEndOffset;
        bool ok = false;
        uasset_validation_report* report = make_report_with_mode(handle, mode, ok);
        CHECK(ok);
        if (report != nullptr) {
            uasset_validation_layer_info compatibility{};
            CHECK(uasset_validation_report_layer_info(report,
                                                      UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                      &compatibility, nullptr) == UASSET_OK);
            CHECK(compatibility.outcome ==
                  static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
            CHECK(compatibility.finding_count == 1U);
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.layer == UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE);
            CHECK(info.severity == UASSET_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(info.has_offset == 1U && info.offset == kDataResourceFieldOffset);
            CHECK(std::string(info.category) == "unsupported-cooked");
            CHECK(std::string(info.section) == "summary");
            CHECK(std::string(info.path) == "summary.DataResourceOffset");
            CHECK(std::string(info.limit) == "absent-sentinel=-1");
            CHECK(message.data != nullptr &&
                  std::string(message.data, message.length)
                          .find("DataResourceOffset is non-negative") != std::string::npos);
            uasset_string_release(&message);
            uasset_validation_report_release(report);
        }
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = -2;
        handle.package.summary.summary_end_offset = kSummaryEndOffset;
        bool ok = false;
        uasset_validation_report* report = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT), ok);
        CHECK(ok);
        if (report != nullptr) {
            uasset_validation_layer_info structural{};
            CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                                      &structural, nullptr) == UASSET_OK);
            CHECK(structural.outcome ==
                  static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, 0U, &info, &message, nullptr) == UASSET_OK);
            CHECK(info.layer == UASSET_VALIDATION_LAYER_STRUCTURAL);
            CHECK(std::string(info.category) == "malformed-structure");
            CHECK(std::string(info.path) == "summary.DataResourceOffset");
            uasset_string_release(&message);
            uasset_validation_report_release(report);
        }
    }
    {
        uasset_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = -1;
        bool ok = false;
        uasset_validation_report* report = make_report_with_mode(
            handle, static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT), ok);
        CHECK(ok);
        if (report != nullptr) {
            CHECK(uasset_validation_report_count(report) == 0U);
            uasset_validation_report_release(report);
        }
    }
}

void test_report_validation_mode_options() {
    uasset_package handle{};
    init_valid_package(handle);
    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    CHECK(options.validation_mode == static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT));

    uasset_validation_report* report = nullptr;
    uasset_error error{};
    options.validation_mode = 99U;
    CHECK(uasset_package_validate_layers_with_options(&handle, nullptr, &options, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr && error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::string(error.category) == "invalid-argument");

    options.validation_mode = static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT);
    options.reserved2[1] = 1U;
    CHECK(uasset_package_validate_layers_with_options(&handle, nullptr, &options, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);

    uasset_validation_report_options partial;
    uasset_validation_report_options_init(&partial);
    partial.struct_size = static_cast<std::uint32_t>(sizeof(uasset_validation_report_options) - 1U);
    CHECK(uasset_package_validate_layers_with_options(&handle, nullptr, &partial, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);
}

void test_invalid_arguments() {
    uasset_package handle{};
    init_valid_package(handle);
    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers(nullptr, &report, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);
    CHECK(uasset_package_validate_layers(&handle, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    bool ok = false;
    report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    uasset_validation_layer_info layer_info;
    std::memset(&layer_info, 0x5A, sizeof(layer_info));
    const uasset_validation_layer_info before_layer = layer_info;
    CHECK(uasset_validation_report_layer_info(report, 3U, &layer_info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&layer_info, &before_layer, sizeof(layer_info)) == 0);
    CHECK(uasset_validation_report_layer_info(nullptr, 0U, &layer_info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&layer_info, &before_layer, sizeof(layer_info)) == 0);

    uasset_validation_finding_info finding_info;
    std::memset(&finding_info, 0x5A, sizeof(finding_info));
    const uasset_validation_finding_info before_finding = finding_info;
    uasset_string message;
    message.data = nullptr;
    message.length = 7U;
    const uasset_string before_message = message;
    CHECK(uasset_validation_report_get(report, uasset_validation_report_count(report),
                                       &finding_info, &message,
                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&finding_info, &before_finding, sizeof(finding_info)) == 0);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    CHECK(uasset_validation_report_get(nullptr, 0U, &finding_info, &message, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_validation_report_get(report, 0U, &finding_info, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_validation_report_release(report);
    uasset_validation_report_release(nullptr);
}

} // namespace

int main() {
    test_valid_report();
    test_structural_layer();
    test_semantic_layer();
    test_compatibility_layer();
    test_semantic_validation_modes();
    test_data_resource_offset_validation_policy();
    test_report_validation_mode_options();
    test_invalid_arguments();
    if (GFailures == 0) {
        std::printf("[PASS] unit.validation_report\n");
        return 0;
    }
    std::fprintf(stderr, "%d validation report check(s) failed\n", GFailures);
    return 1;
}
