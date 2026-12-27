// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_validation.h"
#include "support/schema/class_import_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    put_u32(out, static_cast<std::uint32_t>(value));
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_u32(out, index);
    put_u32(out, 0U);
}

void put_type(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t child_count) {
    put_name(out, name);
    put_u32(out, child_count);
}

void put_guid(std::vector<std::uint8_t>& out, std::uint32_t seed) {
    for (std::uint32_t word = 0; word < 4U; ++word) {
        put_u32(out, seed + word);
    }
}

/** Appends the canonical CoreUObject Object class import to an in-memory package. */
void add_object_class_import(libuasset::Package& package, std::int32_t& out_class_index) {
    const char* added_names[] = {"/Script/CoreUObject", "Package", "Class", "Object"};
    std::uint32_t name_indices[4] = {0U, 0U, 0U, 0U};
    for (std::size_t position = 0U; position < 4U; ++position) {
        libuasset::NameEntry name_entry;
        name_entry.name = libuasset::FString::from_ascii(added_names[position]);
        name_indices[position] = static_cast<std::uint32_t>(package.names.entries().size());
        package.names.entries().push_back(std::move(name_entry));
    }
    libuasset::ImportEntry package_import;
    package_import.class_package =
        libuasset::NameRef{static_cast<std::int32_t>(name_indices[0]), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(name_indices[1]), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(name_indices[0]), 0};
    package.imports.entries().push_back(package_import);
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(name_indices[0]), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(name_indices[2]), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(name_indices[3]), 0};
    object_import.outer_index = -1;
    package.imports.entries().push_back(object_import);
    out_class_index = -static_cast<std::int32_t>(package.imports.entries().size());
}

libuasset::Package make_package(std::vector<std::uint8_t> payload, std::uint32_t name_count = 9U,
                                bool set_script = true) {
    libuasset::Package package;
    package.programmatic = false;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    const char* const fixed_names[9] = {"None",  "MapProperty", "IntProperty", "Map",        "Set",
                                        "Asset", "Prop6",       "Prop7",       "SetProperty"};
    for (std::uint32_t index = 0U; index < name_count; ++index) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(
            index < 9U ? fixed_names[index] : ("N" + std::to_string(index)).c_str());
        package.names.entries().push_back(std::move(entry));
    }
    libuasset::ExportEntry export_entry;
    std::int32_t class_index = 0;
    add_object_class_import(package, class_index);
    export_entry.class_index = class_index;
    export_entry.object_name = libuasset::NameRef{5, 0};
    export_entry.first_export_dependency = -1;
    export_entry.has_script_offsets = set_script;
    export_entry.script_serialization_start_offset = 0;
    export_entry.script_serialization_end_offset =
        set_script ? static_cast<std::int64_t>(payload.size()) : 0;
    package.exports.entries().push_back(export_entry);
    package.export_payload_overrides.resize(1U);
    package.export_payload_overrides[0] = std::move(payload);
    return package;
}

void add_duplicate_map_stream(std::vector<std::uint8_t>& out) {
    out.push_back(0U);     // root control
    put_name(out, 3U);     // property Map
    put_type(out, 1U, 2U); // MapProperty, two children
    put_type(out, 2U, 0U); // IntProperty
    put_type(out, 2U, 0U); // IntProperty
    put_i32(out, 24);      // value size
    out.push_back(0U);     // flags
    put_i32(out, 0);       // removals 0
    put_i32(out, 2);       // entries 2
    put_i32(out, 1);       // key 1
    put_i32(out, 2);       // value 2
    put_i32(out, 1);       // duplicate key 1
    put_i32(out, 3);       // value 3
    put_name(out, 0U);     // terminator
}

void add_duplicate_set_stream(std::vector<std::uint8_t>& out) {
    out.push_back(0U);
    put_name(out, 4U);     // property Set
    put_type(out, 8U, 1U); // SetProperty, one child
    put_type(out, 2U, 0U); // IntProperty
    put_i32(out, 16);      // value size (4 + 4 + 8)
    out.push_back(0U);
    put_i32(out, 0); // removals 0
    put_i32(out, 2); // elements 2
    put_i32(out, 7);
    put_i32(out, 7);
    put_name(out, 0U);
}

void test_duplicate_container_diagnostics() {
    {
        std::vector<std::uint8_t> stream;
        add_duplicate_map_stream(stream);
        libuasset::Package package = make_package(stream);
        CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
        bool found = false;
        for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
            if (diagnostic.severity == libuasset::Severity::warning &&
                diagnostic.message.find("Duplicate map key preserved") != std::string::npos) {
                found = true;
                CHECK(diagnostic.section == "property-values");
                CHECK(diagnostic.path == "export[0].Map");
                CHECK(diagnostic.has_offset);
                CHECK(diagnostic.offset == 50U);
            }
        }
        CHECK(found);
    }
    {
        std::vector<std::uint8_t> stream;
        add_duplicate_set_stream(stream);
        libuasset::Package package = make_package(stream);
        CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
        bool found = false;
        for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
            if (diagnostic.severity == libuasset::Severity::warning &&
                diagnostic.message.find("Duplicate set element preserved") != std::string::npos) {
                found = true;
                CHECK(diagnostic.path == "export[0].Set");
            }
        }
        CHECK(found);
    }
}

void test_duplicate_guid_and_schema_failure_diagnostics() {
    {
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        for (int tag_index = 0; tag_index < 2; ++tag_index) {
            put_name(stream, 6U + static_cast<std::uint32_t>(tag_index));
            put_type(stream, 2U, 0U); // IntProperty
            put_i32(stream, 4);
            stream.push_back(0x02U); // HasPropertyGuid
            put_guid(stream, 0x100U);
            put_i32(stream, tag_index + 1);
        }
        put_name(stream, 0U);
        libuasset::Package package = make_package(stream);
        CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
        for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
            CHECK(diagnostic.message.find("Duplicate property GUID preserved") ==
                  std::string::npos);
        }
    }
    {
        // Malformed known value (IntProperty Size 2 with only 2 value bytes).
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        put_name(stream, 6U);
        put_type(stream, 2U, 0U);
        put_i32(stream, 2);
        stream.push_back(0U);
        stream.push_back(0xFEU);
        stream.push_back(0xFFU);
        put_name(stream, 0U);
        libuasset::Package package = make_package(stream);
        CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
        bool found = false;
        for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
            if (diagnostic.message.find("Property value semantic decode failed") !=
                std::string::npos) {
                found = true;
                CHECK(diagnostic.message.find("raw bytes preserved") != std::string::npos);
            }
        }
        CHECK(found);
    }
}

void test_duplicate_lazy_guid_annotations() {
    libuasset::Package package;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(index == 0U ? "None" : "X");
        package.names.entries().push_back(std::move(entry));
    }
    std::int32_t class_index = 0;
    add_object_class_import(package, class_index);
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, 0U); // Terminator; script ends at 9.
    const std::size_t script_end = payload.size();
    put_i32(payload, 1); // bHasGuid true
    put_guid(payload, 0x500U);
    for (int export_index = 0; export_index < 2; ++export_index) {
        libuasset::ExportEntry entry;
        entry.class_index = class_index;
        entry.object_name = libuasset::NameRef{1, 0};
        entry.first_export_dependency = -1;
        entry.has_script_offsets = true;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
        package.exports.entries().push_back(entry);
        package.export_payload_overrides.emplace_back(payload);
    }
    CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
    bool found = false;
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        if (diagnostic.message.find("Duplicate lazy-object GUID annotation preserved") !=
            std::string::npos) {
            found = true;
            CHECK(diagnostic.severity == libuasset::Severity::warning);
        }
    }
    CHECK(found);
}

void test_cdo_lazy_marker_is_not_scanned() {
    libuasset::Package package;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    for (std::uint32_t index = 0U; index < 3U; ++index) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(index == 0U ? "None" : "X");
        package.names.entries().push_back(std::move(entry));
    }
    std::int32_t class_index = 0;
    add_object_class_import(package, class_index);
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, 0U);
    const std::size_t script_end = payload.size();
    put_i32(payload, 1);
    put_guid(payload, 0x700U);
    libuasset::ExportEntry entry;
    entry.class_index = class_index;
    entry.object_name = libuasset::NameRef{1, 0};
    entry.first_export_dependency = -1;
    entry.object_flags = 0x00000010U;
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    package.exports.entries().push_back(entry);
    package.export_payload_overrides.emplace_back(payload);
    CHECK(libuasset::validate_semantic_property_constraints(package).has_value());
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        CHECK(diagnostic.message.find("lazy-object GUID") == std::string::npos);
    }
}

void test_semantic_validation_modes_on_property_constraints() {
    {
        std::vector<std::uint8_t> stream;
        add_duplicate_map_stream(stream);
        libuasset::Package package = make_package(stream);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().category == libuasset::ErrorCategory::malformed_property);
            CHECK(strict.error().section == "property-values");
            CHECK(strict.error().path == "export[0].Map");
            CHECK(strict.error().limit == "unique-map-key");
            CHECK(strict.error().has_offset && strict.error().offset == 50U);
            CHECK(strict.error().no_output);
        }
        CHECK(package.diagnostics.items().empty());
    }
    {
        std::vector<std::uint8_t> stream;
        add_duplicate_map_stream(stream);
        libuasset::Package package = make_package(stream);
        const libuasset::Status suppressed = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::suppress_warnings);
        CHECK(suppressed.has_value());
        CHECK(package.diagnostics.items().empty());
    }
    {
        // Different stored names sharing a GUID without authoritative schema
        // evidence are not a proven GUID-to-field collision.
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        for (int tag_index = 0; tag_index < 2; ++tag_index) {
            put_name(stream, 6U + static_cast<std::uint32_t>(tag_index));
            put_type(stream, 2U, 0U);
            put_i32(stream, 4);
            stream.push_back(0x02U);
            put_guid(stream, 0x100U);
            put_i32(stream, tag_index + 1);
        }
        put_name(stream, 0U);
        libuasset::Package package = make_package(stream);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(strict.has_value());
        CHECK(package.diagnostics.items().empty());
    }
    {
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        put_name(stream, 6U);
        put_type(stream, 2U, 0U);
        put_i32(stream, 2);
        stream.push_back(0U);
        stream.push_back(0xFEU);
        stream.push_back(0xFFU);
        put_name(stream, 0U);
        libuasset::Package package = make_package(stream);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().category == libuasset::ErrorCategory::malformed_property);
            CHECK(strict.error().path == "export[0].Prop6");
            CHECK(strict.error().limit == "semantic-decode");
            CHECK(strict.error().no_output);
        }
    }
}

bool build_duplicate_map_package_bytes(std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> stream;
    add_duplicate_map_stream(stream);
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    if (package == nullptr) {
        return false;
    }
    const char* names[] = {"MapProperty", "IntProperty", "Map"};
    std::uint32_t index = 0U;
    for (const char* name : names) {
        if (uasset_package_add_name(package, name, &index, &error) != UASSET_OK) {
            uasset_package_release(package);
            return false;
        }
    }
    std::int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        uasset_package_release(package);
        return false;
    }
    uasset_export_info export_info{};
    export_info.class_index = class_index;
    export_info.object_name.index = 0;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    if (uasset_package_add_export(package, &export_info, stream.data(), stream.size(), &index,
                                  &error) != UASSET_OK) {
        uasset_package_release(package);
        return false;
    }
    uint8_t* written = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &written, &size, &error);
    uasset_package_release(package);
    if (status != UASSET_OK || written == nullptr) {
        return false;
    }
    bytes.assign(written, written + size);
    uasset_buffer_release(written);
    return true;
}

void test_suppress_open_retains_findings_for_reports() {
    std::vector<std::uint8_t> bytes;
    CHECK(build_duplicate_map_package_bytes(bytes));
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.validation_mode = static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS);
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t public_count = uasset_package_diagnostic_count(package);
    uasset_package_info info{};
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.diagnostic_count == public_count);
    bool public_has_duplicate = false;
    for (std::uint32_t index = 0U; index < public_count; ++index) {
        uasset_diagnostic_info diagnostic_info{};
        uasset_string category{};
        uasset_string section{};
        uasset_string message{};
        if (uasset_package_get_diagnostic_detail(package, index, &diagnostic_info, &category,
                                                 &section, &message, &error) == UASSET_OK &&
            message.data != nullptr &&
            std::string(message.data, message.length).find("Duplicate map key") !=
                std::string::npos) {
            public_has_duplicate = true;
        }
        uasset_string_release(&category);
        uasset_string_release(&section);
        uasset_string_release(&message);
    }
    CHECK(!public_has_duplicate);

    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers(package, &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        bool found_warning = false;
        for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
            uasset_validation_finding_info finding{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, index, &finding, &message, &error) ==
                  UASSET_OK);
            if (message.data != nullptr &&
                std::string(message.data, message.length).find("Duplicate map key") !=
                    std::string::npos) {
                found_warning = true;
                CHECK(finding.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
                CHECK(finding.severity == UASSET_SEVERITY_WARNING);
                CHECK(finding.no_output == 0U);
                CHECK(std::string(finding.path) == "export[0].Map");
                CHECK(std::string(finding.limit) == "unique-map-key");
            }
            uasset_string_release(&message);
        }
        CHECK(found_warning);
        uasset_validation_report_release(report);
    }

    uasset_validation_report_options report_options;
    uasset_validation_report_options_init(&report_options);
    report_options.validation_mode = static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT);
    report = nullptr;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &report_options, &report,
                                                      &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        bool found_error = false;
        for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
            uasset_validation_finding_info finding{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, index, &finding, &message, &error) ==
                  UASSET_OK);
            if (message.data != nullptr &&
                std::string(message.data, message.length).find("Duplicate map key") !=
                    std::string::npos) {
                found_error = true;
                CHECK(finding.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA);
                CHECK(finding.severity == UASSET_SEVERITY_ERROR);
                CHECK(finding.no_output == 1U);
                CHECK(std::string(finding.category) == "malformed-property");
                CHECK(std::string(finding.path) == "export[0].Map");
                CHECK(std::string(finding.limit) == "unique-map-key");
            }
            uasset_string_release(&message);
        }
        CHECK(found_error);
        uasset_validation_layer_info semantic{};
        CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                                  &semantic, nullptr) == UASSET_OK);
        CHECK(semantic.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
        uasset_validation_report_release(report);
    }
    uasset_package_release(package);
}

void test_public_open_validation_modes() {
    std::vector<std::uint8_t> bytes;
    CHECK(build_duplicate_map_package_bytes(bytes));
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    {
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_package_info info{};
            CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
            CHECK(info.diagnostic_count >= 1U);
            uasset_package_release(package);
        }
    }
    {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.validation_mode = static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT);
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
        CHECK(package == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(std::string(error.category) == "malformed-property");
        CHECK(std::string(error.section) == "property-values");
        CHECK(std::string(error.path) == "export[0].Map");
        CHECK(std::string(error.limit) == "unique-map-key");
        CHECK(error.has_offset == 1U && error.offset != 0U);
        CHECK(error.no_output == 1U);
        CHECK(std::string(error.message).find("Duplicate map key") != std::string::npos);
    }
    {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.validation_mode =
            static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS);
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
        CHECK(package != nullptr);
        if (package != nullptr) {
            bool found_duplicate = false;
            for (std::uint32_t diagnostic_index = 0U;
                 diagnostic_index < uasset_package_diagnostic_count(package); ++diagnostic_index) {
                uasset_diagnostic_info info{};
                uasset_string category{};
                uasset_string section{};
                uasset_string message{};
                if (uasset_package_get_diagnostic_detail(package, diagnostic_index, &info,
                                                         &category, &section, &message,
                                                         &error) == UASSET_OK &&
                    message.data != nullptr &&
                    std::string(message.data, message.length).find("Duplicate map key") !=
                        std::string::npos) {
                    found_duplicate = true;
                }
                uasset_string_release(&category);
                uasset_string_release(&section);
                uasset_string_release(&message);
            }
            CHECK(!found_duplicate);
            uasset_package_release(package);
        }
    }
    {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.validation_mode = 99U;
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
        CHECK(package == nullptr);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::string(error.category) == "invalid-argument");
        CHECK(error.no_output == 1U);
    }
    {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.struct_size = static_cast<std::uint32_t>(sizeof(uasset_open_options) - 1U);
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
        CHECK(package == nullptr);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::string(error.category) == "invalid-argument");
    }
}

void test_public_round_trip_duplicate_map_diagnostic() {
    std::vector<std::uint8_t> stream;
    add_duplicate_map_stream(stream);
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const char* names[] = {"MapProperty", "IntProperty", "Map"};
    std::uint32_t index = 0U;
    for (const char* name : names) {
        CHECK(uasset_package_add_name(package, name, &index, &error) == UASSET_OK);
    }
    std::int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(package, &class_index, &error) == UASSET_OK);
    uasset_export_info export_info{};
    export_info.class_index = class_index;
    export_info.object_name.index = 0;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    CHECK(uasset_package_add_export(package, &export_info, stream.data(), stream.size(), &index,
                                    &error) == UASSET_OK);
    uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_write_memory(package, nullptr, &bytes, &size, &error) == UASSET_OK);
    uasset_package_release(package);
    if (bytes == nullptr) {
        return;
    }
    uasset_package* reopened = uasset_package_open_memory(bytes, size, nullptr, &error);
    CHECK(reopened != nullptr);
    if (reopened != nullptr) {
        bool found = false;
        for (std::uint32_t diagnostic_index = 0U;
             diagnostic_index < uasset_package_diagnostic_count(reopened); ++diagnostic_index) {
            uasset_diagnostic_info info{};
            uasset_string category{};
            uasset_string section{};
            uasset_string message{};
            if (uasset_package_get_diagnostic_detail(reopened, diagnostic_index, &info, &category,
                                                     &section, &message, &error) == UASSET_OK &&
                message.data != nullptr &&
                std::string(message.data, message.length).find("Duplicate map key") !=
                    std::string::npos) {
                found = true;
                CHECK(info.severity == UASSET_SEVERITY_WARNING);
                CHECK(info.no_output == 0U);
                CHECK(std::string(info.path) == "export[0].Map");
            }
            uasset_string_release(&category);
            uasset_string_release(&section);
            uasset_string_release(&message);
        }
        CHECK(found);
        uasset_package_release(reopened);
    }
    uasset_buffer_release(bytes);
}

} // namespace

int main() {
    test_duplicate_container_diagnostics();
    test_duplicate_guid_and_schema_failure_diagnostics();
    test_duplicate_lazy_guid_annotations();
    test_cdo_lazy_marker_is_not_scanned();
    test_semantic_validation_modes_on_property_constraints();
    test_suppress_open_retains_findings_for_reports();
    test_public_open_validation_modes();
    test_public_round_trip_duplicate_map_diagnostic();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_semantic_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d package semantic validation check(s) failed\n", GFailures);
    return 1;
}
