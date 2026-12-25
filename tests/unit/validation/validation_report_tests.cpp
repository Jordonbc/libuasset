#include <libuasset/advanced/validation/validation_report.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "property/values_internal.h"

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

void init_valid_package(lu_package& handle) {
    handle = lu_package{};
    libuasset::Package& package = handle.package;
    package.loaded_from_source = true;
    package.original_bytes = libuasset::ByteStorage(std::vector<std::uint8_t>(GSourceSize, 0U));
    package.summary = libuasset::make_default_summary();
    package.summary.total_header_size = GTotalHeaderSize;
    package.summary.saved_hash_offset = GSavedHashOffset;
    package.end_tag_offset = GEndTagOffset;
}

lu_validation_report* make_report(lu_package& handle, bool& ok) {
    lu_validation_report* report = nullptr;
    lu_error error = {};
    const lu_status status = lu_package_validate_layers(&handle, &report, &error);
    ok = status == LU_OK && report != nullptr;
    return report;
}

void test_valid_report() {
    lu_package handle{};
    init_valid_package(handle);
    bool ok = false;
    lu_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_validation_report_count(report) == 0U);
    for (std::uint32_t layer = 0U; layer < 3U; ++layer) {
        lu_validation_layer_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(lu_validation_report_layer_info(report, layer, &info, nullptr) == LU_OK);
        CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
        CHECK(info.layer == layer);
        CHECK(info.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
        CHECK(info.finding_count == 0U);
    }
    lu_validation_report_release(report);
}

void test_structural_layer() {
    lu_package handle{};
    init_valid_package(handle);
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.outer_index = 0;
    entry.object_name = {0, 0};
    entry.serial_size = 10;
    entry.serial_offset = 0;
    entry.first_export_dependency = -1;
    handle.package.exports.entries().push_back(entry);
    const std::size_t diagnostics_before = handle.package.diagnostics.items().size();

    bool ok = false;
    lu_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    CHECK(handle.package.diagnostics.items().size() == diagnostics_before);
    lu_validation_layer_info structural{};
    lu_validation_layer_info semantic{};
    lu_validation_layer_info compatibility{};
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_STRUCTURAL, &structural,
                                          nullptr) == LU_OK);
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA, &semantic,
                                          nullptr) == LU_OK);
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                          &compatibility, nullptr) == LU_OK);
    CHECK(structural.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_ERROR));
    CHECK(structural.finding_count >= 1U);
    CHECK(semantic.finding_count == 0U &&
          semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
    CHECK(compatibility.finding_count == 0U);

    bool found = false;
    for (std::uint32_t index = 0U; index < lu_validation_report_count(report); ++index) {
        lu_validation_finding_info info;
        std::memset(&info, 0x5A, sizeof(info));
        lu_string message{};
        CHECK(lu_validation_report_get(report, index, &info, &message, nullptr) == LU_OK);
        if (info.layer == LU_VALIDATION_LAYER_STRUCTURAL && info.severity == LU_SEVERITY_ERROR &&
            std::string(info.category) == "malformed-structure" &&
            std::string(message.data, message.length).find("overlaps the package header") !=
                std::string::npos) {
            found = true;
        }
        lu_string_release(&message);
    }
    CHECK(found);
    lu_validation_report_release(report);
}

void test_semantic_layer() {
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(
            libuasset::Severity::warning, libuasset::ErrorCategory::malformed_property,
            "Duplicate map key preserved in property 'Map'", "property-values", true,
            GFindingOffset, "export[0].Map", "unique-map-key");
        bool ok = false;
        lu_validation_report* report = make_report(handle, ok);
        CHECK(ok);
        if (report == nullptr) {
            return;
        }
        lu_validation_layer_info structural{};
        lu_validation_layer_info semantic{};
        lu_validation_layer_info compatibility{};
        CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_STRUCTURAL, &structural,
                                              nullptr) == LU_OK);
        CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                              &semantic, nullptr) == LU_OK);
        CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                              &compatibility, nullptr) == LU_OK);
        CHECK(structural.finding_count == 0U);
        CHECK(semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_WARNING));
        CHECK(semantic.finding_count >= 1U);
        CHECK(compatibility.finding_count == 0U);

        lu_validation_finding_info info;
        std::memset(&info, 0x5A, sizeof(info));
        lu_string message{};
        CHECK(lu_validation_report_get(report, 0U, &info, &message, nullptr) == LU_OK);
        CHECK(info.layer == LU_VALIDATION_LAYER_SEMANTIC_SCHEMA);
        CHECK(info.severity == LU_SEVERITY_WARNING);
        CHECK(info.has_offset == 1U && info.offset == GFindingOffset);
        CHECK(info.no_output == 0U);
        CHECK(std::string(info.category) == "malformed-property");
        CHECK(std::string(info.section) == "property-values");
        CHECK(std::string(info.path) == "export[0].Map");
        CHECK(std::string(info.limit) == "unique-map-key");
        CHECK(message.data != nullptr &&
              std::string(message.data, message.length).find("Duplicate map key") !=
                  std::string::npos);
        lu_string_release(&message);
        lu_validation_report_release(report);
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.metadata.present = true;
        handle.package.metadata.offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.metadata.end_offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.summary.metadata_offset = GMetadataOffset;
        bool ok = false;
        lu_validation_report* report = make_report(handle, ok);
        CHECK(ok);
        if (report == nullptr) {
            return;
        }
        bool found = false;
        for (std::uint32_t index = 0U; index < lu_validation_report_count(report); ++index) {
            lu_validation_finding_info info;
            lu_string message{};
            CHECK(lu_validation_report_get(report, index, &info, &message, nullptr) == LU_OK);
            if (info.layer == LU_VALIDATION_LAYER_SEMANTIC_SCHEMA &&
                std::string(message.data, message.length).find("contains no object or root") !=
                    std::string::npos) {
                found = true;
            }
            lu_string_release(&message);
        }
        CHECK(found);
        lu_validation_report_release(report);
    }
}

void check_compatibility_case(lu_package& handle, const char* expected_category) {
    bool ok = false;
    lu_validation_report* report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    lu_validation_layer_info structural{};
    lu_validation_layer_info semantic{};
    lu_validation_layer_info compatibility{};
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_STRUCTURAL, &structural,
                                          nullptr) == LU_OK);
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA, &semantic,
                                          nullptr) == LU_OK);
    CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                          &compatibility, nullptr) == LU_OK);
    CHECK(structural.finding_count == 0U &&
          structural.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
    CHECK(semantic.finding_count == 0U &&
          semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
    CHECK(compatibility.finding_count >= 1U);
    CHECK(compatibility.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_ERROR));

    bool found = false;
    for (std::uint32_t index = 0U; index < lu_validation_report_count(report); ++index) {
        lu_validation_finding_info info;
        lu_string message{};
        CHECK(lu_validation_report_get(report, index, &info, &message, nullptr) == LU_OK);
        if (info.layer == LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE &&
            info.severity == LU_SEVERITY_ERROR && std::string(info.category) == expected_category) {
            found = true;
        }
        lu_string_release(&message);
    }
    CHECK(found);
    lu_validation_report_release(report);
}

void test_compatibility_layer() {
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.package_flags = libuasset::package_flags::kCooked;
        check_compatibility_case(handle, "unsupported-cooked");
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.versions.ue4 = 213;
        check_compatibility_case(handle, "unsupported-version");
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.cell_export_count = 1;
        check_compatibility_case(handle, "unsupported-operation");
    }
}

lu_validation_report* make_report_with_mode(lu_package& handle, std::uint8_t mode, bool& ok,
                                            const lu_property_value* value = nullptr) {
    lu_validation_report_options options;
    lu_validation_report_options_init(&options);
    options.validation_mode = mode;
    lu_validation_report* report = nullptr;
    lu_error error{};
    const lu_status status =
        lu_package_validate_layers_with_options(&handle, value, &options, &report, &error);
    ok = status == LU_OK && report != nullptr;
    return report;
}

void test_semantic_validation_modes() {
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(
            libuasset::Severity::warning, libuasset::ErrorCategory::malformed_property,
            "Duplicate map key preserved in property 'Map'", "property-values", true,
            GFindingOffset, "export[0].Map", "unique-map-key");
        bool lenient_ok = false;
        lu_validation_report* lenient = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_LENIENT), lenient_ok);
        CHECK(lenient_ok);
        if (lenient != nullptr) {
            lu_validation_layer_info semantic{};
            CHECK(lu_validation_report_layer_info(lenient, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == LU_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_WARNING));
            lu_validation_finding_info info{};
            lu_string message{};
            CHECK(lu_validation_report_get(lenient, 0U, &info, &message, nullptr) == LU_OK);
            CHECK(info.severity == LU_SEVERITY_WARNING && info.no_output == 0U);
            lu_string_release(&message);
            lu_validation_report_release(lenient);
        }

        bool strict_ok = false;
        lu_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT), strict_ok);
        CHECK(strict_ok);
        if (strict != nullptr) {
            lu_validation_layer_info semantic{};
            CHECK(lu_validation_report_layer_info(strict, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == LU_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_ERROR));
            lu_validation_finding_info info{};
            lu_string message{};
            CHECK(lu_validation_report_get(strict, 0U, &info, &message, nullptr) == LU_OK);
            CHECK(info.layer == LU_VALIDATION_LAYER_SEMANTIC_SCHEMA);
            CHECK(info.severity == LU_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(info.has_offset == 1U && info.offset == GFindingOffset);
            CHECK(std::string(info.category) == "malformed-property");
            CHECK(std::string(info.section) == "property-values");
            CHECK(std::string(info.path) == "export[0].Map");
            CHECK(std::string(info.limit) == "unique-map-key");
            CHECK(message.data != nullptr &&
                  std::string(message.data, message.length).find("Duplicate map key") !=
                      std::string::npos);
            lu_string_release(&message);
            lu_validation_report_release(strict);
        }

        bool suppress_ok = false;
        lu_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_SUPPRESS_WARNINGS), suppress_ok);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(lu_validation_report_count(suppressed) == 0U);
            lu_validation_layer_info semantic{};
            CHECK(lu_validation_report_layer_info(suppressed, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == LU_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
            CHECK(semantic.finding_count == 0U);
            lu_validation_report_release(suppressed);
        }
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.metadata.present = true;
        handle.package.metadata.offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.metadata.end_offset = static_cast<std::uint64_t>(GMetadataOffset);
        handle.package.summary.metadata_offset = GMetadataOffset;

        bool strict_ok = false;
        lu_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT), strict_ok);
        CHECK(strict_ok);
        if (strict != nullptr) {
            bool found_error = false;
            for (std::uint32_t index = 0U; index < lu_validation_report_count(strict); ++index) {
                lu_validation_finding_info info{};
                lu_string message{};
                CHECK(lu_validation_report_get(strict, index, &info, &message, nullptr) == LU_OK);
                if (info.layer == LU_VALIDATION_LAYER_SEMANTIC_SCHEMA &&
                    info.severity == LU_SEVERITY_ERROR &&
                    std::string(message.data, message.length).find("contains no object or root") !=
                        std::string::npos) {
                    found_error = true;
                    CHECK(info.no_output == 1U);
                    CHECK(std::string(info.category) == "malformed-structure");
                    CHECK(std::string(info.section) == "package-metadata");
                    CHECK(std::string(info.path) == "package-metadata");
                    CHECK(std::string(info.limit) == "strict-semantic");
                }
                lu_string_release(&message);
            }
            CHECK(found_error);
            lu_validation_layer_info semantic{};
            CHECK(lu_validation_report_layer_info(strict, LU_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == LU_OK);
            CHECK(semantic.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_ERROR));
            lu_validation_report_release(strict);
        }

        bool suppress_ok = false;
        lu_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_SUPPRESS_WARNINGS), suppress_ok);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(lu_validation_report_count(suppressed) == 0U);
            lu_validation_report_release(suppressed);
        }
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        lu_property_value value{};
        libuasset::Diagnostic conversion;
        conversion.severity = libuasset::Severity::warning;
        conversion.category = libuasset::ErrorCategory::none;
        conversion.message = "Lossy numeric conversion truncated value";
        conversion.section = "property-convert";
        conversion.has_offset = true;
        conversion.offset = GFindingOffset;
        value.document.diagnostics.push_back(std::move(conversion));
        bool strict_ok = false;
        lu_validation_report* strict = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT), strict_ok, &value);
        CHECK(strict_ok);
        if (strict != nullptr) {
            lu_validation_finding_info info{};
            lu_string message{};
            CHECK(lu_validation_report_get(strict, 0U, &info, &message, nullptr) == LU_OK);
            CHECK(info.layer == LU_VALIDATION_LAYER_SEMANTIC_SCHEMA);
            CHECK(info.severity == LU_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(std::string(info.category) == "malformed-property");
            CHECK(std::string(info.section) == "property-convert");
            CHECK(std::string(info.path) == "property-convert");
            CHECK(std::string(info.limit) == "strict-semantic");
            lu_string_release(&message);
            lu_validation_report_release(strict);
        }
        bool suppress_ok = false;
        lu_validation_report* suppressed = make_report_with_mode(
            handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_SUPPRESS_WARNINGS), suppress_ok,
            &value);
        CHECK(suppress_ok);
        if (suppressed != nullptr) {
            CHECK(lu_validation_report_count(suppressed) == 0U);
            lu_validation_report_release(suppressed);
        }
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.diagnostics.add(libuasset::Severity::warning, libuasset::ErrorCategory::none,
                                       "Unknown custom version GUID preserved", "custom-versions",
                                       true, 24U);
        for (std::uint8_t mode :
             {static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT),
              static_cast<std::uint8_t>(LU_VALIDATION_MODE_SUPPRESS_WARNINGS)}) {
            bool ok = false;
            lu_validation_report* report = make_report_with_mode(handle, mode, ok);
            CHECK(ok);
            if (report == nullptr) {
                continue;
            }
            lu_validation_layer_info compatibility{};
            CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                  &compatibility, nullptr) == LU_OK);
            CHECK(compatibility.finding_count == 1U);
            CHECK(compatibility.outcome ==
                  static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_WARNING));
            lu_validation_finding_info info{};
            lu_string message{};
            CHECK(lu_validation_report_get(report, 0U, &info, &message, nullptr) == LU_OK);
            CHECK(info.severity == LU_SEVERITY_WARNING && info.no_output == 0U);
            lu_string_release(&message);
            lu_validation_report_release(report);
        }
    }
}

void test_data_resource_offset_validation_policy() {
    constexpr std::uint64_t kDataResourceFieldOffset = 304U;
    constexpr std::uint64_t kSummaryEndOffset = 308U;
    for (std::uint8_t mode : {static_cast<std::uint8_t>(LU_VALIDATION_MODE_LENIENT),
                              static_cast<std::uint8_t>(LU_VALIDATION_MODE_SUPPRESS_WARNINGS)}) {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = 0;
        handle.package.summary.summary_end_offset = kSummaryEndOffset;
        bool ok = false;
        lu_validation_report* report = make_report_with_mode(handle, mode, ok);
        CHECK(ok);
        if (report != nullptr) {
            CHECK(lu_validation_report_count(report) == 0U);
            lu_validation_layer_info compatibility{};
            CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                  &compatibility, nullptr) == LU_OK);
            CHECK(compatibility.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_PASS));
            CHECK(compatibility.finding_count == 0U);
            lu_validation_report_release(report);
        }
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = 0;
        handle.package.summary.summary_end_offset = kSummaryEndOffset;
        bool ok = false;
        lu_validation_report* report =
            make_report_with_mode(handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT), ok);
        CHECK(ok);
        if (report != nullptr) {
            lu_validation_layer_info compatibility{};
            CHECK(lu_validation_report_layer_info(report, LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE,
                                                  &compatibility, nullptr) == LU_OK);
            CHECK(compatibility.outcome == static_cast<std::uint32_t>(LU_VALIDATION_OUTCOME_ERROR));
            CHECK(compatibility.finding_count == 1U);
            lu_validation_finding_info info{};
            lu_string message{};
            CHECK(lu_validation_report_get(report, 0U, &info, &message, nullptr) == LU_OK);
            CHECK(info.layer == LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE);
            CHECK(info.severity == LU_SEVERITY_ERROR && info.no_output == 1U);
            CHECK(info.has_offset == 1U && info.offset == kDataResourceFieldOffset);
            CHECK(std::string(info.category) == "unsupported-cooked");
            CHECK(std::string(info.section) == "summary");
            CHECK(std::string(info.path) == "summary.DataResourceOffset");
            CHECK(std::string(info.limit) == "strict-required=-1");
            CHECK(message.data != nullptr &&
                  std::string(message.data, message.length)
                          .find("DataResourceOffset is non-negative") != std::string::npos);
            lu_string_release(&message);
            lu_validation_report_release(report);
        }
    }
    {
        lu_package handle{};
        init_valid_package(handle);
        handle.package.summary.data_resource_offset = -1;
        bool ok = false;
        lu_validation_report* report =
            make_report_with_mode(handle, static_cast<std::uint8_t>(LU_VALIDATION_MODE_STRICT), ok);
        CHECK(ok);
        if (report != nullptr) {
            CHECK(lu_validation_report_count(report) == 0U);
            lu_validation_report_release(report);
        }
    }
}

void test_report_validation_mode_options() {
    lu_package handle{};
    init_valid_package(handle);
    lu_validation_report_options options;
    lu_validation_report_options_init(&options);
    CHECK(options.validation_mode == static_cast<std::uint8_t>(LU_VALIDATION_MODE_LENIENT));

    lu_validation_report* report = nullptr;
    lu_error error{};
    options.validation_mode = 99U;
    CHECK(lu_package_validate_layers_with_options(&handle, nullptr, &options, &report, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr && error.code == LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::string(error.category) == "invalid-argument");

    options.validation_mode = static_cast<std::uint8_t>(LU_VALIDATION_MODE_LENIENT);
    options.reserved2[1] = 1U;
    CHECK(lu_package_validate_layers_with_options(&handle, nullptr, &options, &report, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);

    lu_validation_report_options partial;
    lu_validation_report_options_init(&partial);
    partial.struct_size = static_cast<std::uint32_t>(sizeof(lu_validation_report_options) - 1U);
    CHECK(lu_package_validate_layers_with_options(&handle, nullptr, &partial, &report, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);
}

void test_invalid_arguments() {
    lu_package handle{};
    init_valid_package(handle);
    lu_validation_report* report = nullptr;
    CHECK(lu_package_validate_layers(nullptr, &report, nullptr) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(report == nullptr);
    CHECK(lu_package_validate_layers(&handle, nullptr, nullptr) == LU_ERROR_INVALID_ARGUMENT);

    bool ok = false;
    report = make_report(handle, ok);
    CHECK(ok);
    if (report == nullptr) {
        return;
    }
    lu_validation_layer_info layer_info;
    std::memset(&layer_info, 0x5A, sizeof(layer_info));
    const lu_validation_layer_info before_layer = layer_info;
    CHECK(lu_validation_report_layer_info(report, 3U, &layer_info, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&layer_info, &before_layer, sizeof(layer_info)) == 0);
    CHECK(lu_validation_report_layer_info(nullptr, 0U, &layer_info, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&layer_info, &before_layer, sizeof(layer_info)) == 0);

    lu_validation_finding_info finding_info;
    std::memset(&finding_info, 0x5A, sizeof(finding_info));
    const lu_validation_finding_info before_finding = finding_info;
    lu_string message;
    message.data = nullptr;
    message.length = 7U;
    const lu_string before_message = message;
    CHECK(lu_validation_report_get(report, lu_validation_report_count(report), &finding_info,
                                   &message, nullptr) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&finding_info, &before_finding, sizeof(finding_info)) == 0);
    CHECK(message.data == before_message.data && message.length == before_message.length);
    CHECK(lu_validation_report_get(nullptr, 0U, &finding_info, &message, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_validation_report_get(report, 0U, &finding_info, nullptr, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_validation_report_release(report);
    lu_validation_report_release(nullptr);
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
