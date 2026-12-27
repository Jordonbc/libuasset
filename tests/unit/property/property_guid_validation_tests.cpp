// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package.h"
#include "package/package_validation.h"
#include "validation/semantic_consistency_validation.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint8_t kTagFlagHasArrayIndex = 0x01U;
constexpr std::uint8_t kTagFlagHasPropertyGuid = 0x02U;
constexpr std::uint32_t kClassDefaultObjectFlag = 0x00000010U;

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

std::uint32_t ensure_name(libuasset::Package& package, std::string_view text) {
    for (std::size_t index = 0U; index < package.names.entries().size(); ++index) {
        if (package.names.entries()[index].name.to_utf8() == text) {
            return static_cast<std::uint32_t>(index);
        }
    }
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(std::string(text));
    const std::uint32_t index = static_cast<std::uint32_t>(package.names.entries().size());
    package.names.entries().push_back(std::move(entry));
    return index;
}

std::int32_t add_import(libuasset::Package& package, uint32_t class_package, uint32_t class_name,
                        uint32_t object_name, std::int32_t outer_index) {
    libuasset::ImportEntry entry;
    entry.class_package = libuasset::NameRef{static_cast<std::int32_t>(class_package), 0};
    entry.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    entry.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    entry.outer_index = outer_index;
    const std::int32_t reference = -static_cast<std::int32_t>(package.imports.entries().size()) - 1;
    package.imports.entries().push_back(entry);
    return reference;
}

void initialize_package(libuasset::Package& package, std::int32_t& out_object_class,
                        std::int32_t& out_generated_class) {
    package.programmatic = false;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    libuasset::NameEntry none_entry;
    none_entry.name = libuasset::FString::from_ascii("None");
    package.names.entries().push_back(std::move(none_entry));
    const std::uint32_t core = ensure_name(package, "/Script/CoreUObject");
    const std::uint32_t engine = ensure_name(package, "/Script/Engine");
    const std::uint32_t package_kind = ensure_name(package, "Package");
    const std::uint32_t class_kind = ensure_name(package, "Class");
    const std::uint32_t object_name = ensure_name(package, "Object");
    const std::uint32_t bgc_name = ensure_name(package, "BlueprintGeneratedClass");
    const std::int32_t core_package = add_import(package, core, package_kind, core, 0);
    const std::int32_t engine_package = add_import(package, core, package_kind, engine, 0);
    out_object_class = add_import(package, core, class_kind, object_name, core_package);
    out_generated_class = add_import(package, core, class_kind, bgc_name, engine_package);
}

std::size_t append_export(libuasset::Package& package, std::int32_t class_index,
                          std::vector<std::uint8_t> payload, std::uint32_t object_flags) {
    libuasset::ExportEntry entry;
    entry.class_index = class_index;
    entry.object_name =
        libuasset::NameRef{static_cast<std::int32_t>(ensure_name(package, "Asset")), 0};
    entry.object_flags = object_flags;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(payload.size());
    const std::size_t index = package.exports.entries().size();
    package.exports.entries().push_back(entry);
    if (package.export_payload_overrides.size() < package.exports.entries().size()) {
        package.export_payload_overrides.resize(package.exports.entries().size());
    }
    package.export_payload_overrides[index] = std::move(payload);
    return index;
}

void append_guid_tag(libuasset::Package& package, std::vector<std::uint8_t>& out,
                     std::uint32_t name_index, std::uint32_t guid_seed, std::int32_t array_index,
                     bool has_array_index) {
    put_name(out, name_index);
    put_type(out, ensure_name(package, "IntProperty"), 0U);
    put_i32(out, 4);
    std::uint8_t flags = kTagFlagHasPropertyGuid;
    if (has_array_index) {
        flags |= kTagFlagHasArrayIndex;
    }
    out.push_back(flags);
    if (has_array_index) {
        put_i32(out, array_index);
    }
    put_guid(out, guid_seed);
    put_i32(out, 1);
}

std::vector<std::uint8_t> make_guid_stream(libuasset::Package& package, std::uint32_t name_index,
                                           std::uint32_t guid_seed, std::int32_t array_index = 0,
                                           bool has_array_index = false) {
    std::vector<std::uint8_t> out;
    out.push_back(0U);
    append_guid_tag(package, out, name_index, guid_seed, array_index, has_array_index);
    put_name(out, 0U);
    return out;
}

std::vector<std::uint8_t>
make_schema_stream(libuasset::Package& package,
                   const std::vector<std::pair<std::string, std::uint32_t>>& entries) {
    const std::uint32_t property_guids = ensure_name(package, "PropertyGuids");
    const std::uint32_t map_property = ensure_name(package, "MapProperty");
    const std::uint32_t name_property = ensure_name(package, "NameProperty");
    const std::uint32_t struct_property = ensure_name(package, "StructProperty");
    const std::uint32_t guid_name = ensure_name(package, "Guid");
    const std::uint32_t core_uobject = ensure_name(package, "/Script/CoreUObject");
    std::vector<std::uint8_t> value;
    put_i32(value, 0);
    put_i32(value, static_cast<std::int32_t>(entries.size()));
    for (const std::pair<std::string, std::uint32_t>& entry : entries) {
        put_name(value, ensure_name(package, entry.first));
        put_guid(value, entry.second);
    }
    std::vector<std::uint8_t> out;
    out.push_back(0U);
    put_name(out, property_guids);
    put_name(out, map_property);
    put_u32(out, 2U);
    put_name(out, name_property);
    put_u32(out, 0U);
    put_name(out, struct_property);
    put_u32(out, 1U);
    put_name(out, guid_name);
    put_u32(out, 1U);
    put_name(out, core_uobject);
    put_u32(out, 0U);
    put_i32(out, static_cast<std::int32_t>(value.size()));
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
    put_name(out, 0U);
    return out;
}

std::size_t
append_generated_class(libuasset::Package& package, std::int32_t bgc_class_index,
                       const std::vector<std::pair<std::string, std::uint32_t>>& entries) {
    return append_export(package, bgc_class_index, make_schema_stream(package, entries), 0U);
}

std::size_t append_instance_of(libuasset::Package& package, std::size_t class_export_index,
                               std::vector<std::uint8_t> payload, std::uint32_t object_flags) {
    return append_export(package, static_cast<std::int32_t>(class_export_index + 1U),
                         std::move(payload), object_flags);
}

void test_two_blueprints_have_isolated_schema_maps() {
    libuasset::Package package;
    std::int32_t object_class = 0;
    std::int32_t bgc_class = 0;
    initialize_package(package, object_class, bgc_class);
    const std::uint32_t health = ensure_name(package, "Health");

    const std::size_t class_a = append_generated_class(package, bgc_class, {{"Health", 0x100U}});
    CHECK(libuasset::generated_class_schema_owner(package, class_a) == class_a);
    const std::size_t cdo_a = append_instance_of(
        package, class_a, make_guid_stream(package, health, 0x100U), kClassDefaultObjectFlag);
    CHECK(libuasset::generated_class_schema_owner(package, cdo_a) == class_a);
    append_instance_of(package, class_a, make_guid_stream(package, health, 0x100U), 0U);
    const std::size_t class_b = append_generated_class(package, bgc_class, {{"Health", 0x200U}});
    append_instance_of(package, class_b, make_guid_stream(package, health, 0x200U),
                       kClassDefaultObjectFlag);
    append_instance_of(package, class_b, make_guid_stream(package, health, 0x200U), 0U);

    const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
        package, {}, libuasset::ValidationMode::strict);
    CHECK(strict.has_value());
    CHECK(package.diagnostics.items().empty());
}

void test_generated_class_rename_redirection() {
    libuasset::Package package;
    std::int32_t object_class = 0;
    std::int32_t bgc_class = 0;
    initialize_package(package, object_class, bgc_class);
    const std::uint32_t health = ensure_name(package, "Health");
    const std::uint32_t old_health = ensure_name(package, "OldHealth");

    const std::size_t class_export =
        append_generated_class(package, bgc_class, {{"Health", 0x300U}});
    append_instance_of(package, class_export, make_guid_stream(package, health, 0x300U),
                       kClassDefaultObjectFlag);
    append_instance_of(package, class_export, make_guid_stream(package, old_health, 0x300U), 0U);

    const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
        package, {}, libuasset::ValidationMode::strict);
    CHECK(strict.has_value());
    CHECK(package.diagnostics.items().empty());

    libuasset::Package reuse_package;
    std::int32_t reuse_object_class = 0;
    std::int32_t reuse_bgc_class = 0;
    initialize_package(reuse_package, reuse_object_class, reuse_bgc_class);
    const std::uint32_t reuse_health = ensure_name(reuse_package, "Health");
    const std::uint32_t reuse_old_health = ensure_name(reuse_package, "OldHealth");
    const std::size_t reuse_class = append_generated_class(
        reuse_package, reuse_bgc_class, {{"Health", 0x350U}, {"OldHealth", 0x360U}});
    append_instance_of(reuse_package, reuse_class,
                       make_guid_stream(reuse_package, reuse_health, 0x350U),
                       kClassDefaultObjectFlag);
    append_instance_of(reuse_package, reuse_class,
                       make_guid_stream(reuse_package, reuse_old_health, 0x350U), 0U);
    append_instance_of(reuse_package, reuse_class,
                       make_guid_stream(reuse_package, reuse_old_health, 0x360U), 0U);
    const libuasset::Status reuse_strict = libuasset::validate_semantic_property_constraints(
        reuse_package, {}, libuasset::ValidationMode::strict);
    CHECK(reuse_strict.has_value());
    CHECK(reuse_package.diagnostics.items().empty());
}

void test_same_owner_schema_and_observation_conflicts() {
    {
        libuasset::Package package;
        std::int32_t object_class = 0;
        std::int32_t bgc_class = 0;
        initialize_package(package, object_class, bgc_class);
        append_generated_class(package, bgc_class, {{"Health", 0x400U}, {"Health", 0x500U}});
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().path == "export[0].PropertyGuids");
            CHECK(strict.error().limit == "schema-name-guid-conflict");
            CHECK(strict.error().no_output);
        }
    }
    {
        libuasset::Package package;
        std::int32_t object_class = 0;
        std::int32_t bgc_class = 0;
        initialize_package(package, object_class, bgc_class);
        append_generated_class(package, bgc_class, {{"Health", 0x600U}, {"Mana", 0x600U}});
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().path == "export[0].PropertyGuids");
            CHECK(strict.error().limit == "schema-guid-name-conflict");
            CHECK(strict.error().no_output);
        }
    }
    {
        libuasset::Package package;
        std::int32_t object_class = 0;
        std::int32_t bgc_class = 0;
        initialize_package(package, object_class, bgc_class);
        const std::uint32_t health = ensure_name(package, "Health");
        const std::size_t class_export =
            append_generated_class(package, bgc_class, {{"Health", 0x700U}});
        append_instance_of(package, class_export, make_guid_stream(package, health, 0x800U),
                           kClassDefaultObjectFlag);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().path == "export[1].Health");
            CHECK(strict.error().limit == "schema-property-guid");
            CHECK(strict.error().no_output);
        }
    }
}

void test_ordinary_object_property_guids_map_ignored() {
    libuasset::Package package;
    std::int32_t object_class = 0;
    std::int32_t bgc_class = 0;
    initialize_package(package, object_class, bgc_class);
    const std::uint32_t health = ensure_name(package, "Health");

    // An ordinary object's PropertyGuids-named map must not inject evidence.
    append_export(package, object_class, make_schema_stream(package, {{"Health", 0x1100U}}), 0U);
    const std::size_t class_export =
        append_generated_class(package, bgc_class, {{"Health", 0x1200U}});
    append_instance_of(package, class_export, make_guid_stream(package, health, 0x1200U),
                       kClassDefaultObjectFlag);

    const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
        package, {}, libuasset::ValidationMode::strict);
    CHECK(strict.has_value());
    CHECK(package.diagnostics.items().empty());
}

void test_static_array_slots_and_duplicate_slots() {
    {
        libuasset::Package package;
        std::int32_t object_class = 0;
        std::int32_t bgc_class = 0;
        initialize_package(package, object_class, bgc_class);
        const std::uint32_t health = ensure_name(package, "Health");
        const std::size_t class_export =
            append_generated_class(package, bgc_class, {{"Health", 0x2000U}});
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        append_guid_tag(package, stream, health, 0x2000U, 0, true);
        append_guid_tag(package, stream, health, 0x2000U, 1, true);
        put_name(stream, 0U);
        append_instance_of(package, class_export, std::move(stream), kClassDefaultObjectFlag);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(strict.has_value());
        CHECK(package.diagnostics.items().empty());
    }
    {
        libuasset::Package package;
        std::int32_t object_class = 0;
        std::int32_t bgc_class = 0;
        initialize_package(package, object_class, bgc_class);
        const std::uint32_t health = ensure_name(package, "Health");
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        for (int tag_index = 0; tag_index < 2; ++tag_index) {
            put_name(stream, health);
            put_type(stream, ensure_name(package, "IntProperty"), 0U);
            put_i32(stream, 4);
            stream.push_back(0U);
            put_i32(stream, tag_index + 1);
        }
        put_name(stream, 0U);
        append_export(package, object_class, std::move(stream), 0U);
        const libuasset::Status strict = libuasset::validate_semantic_property_constraints(
            package, {}, libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            CHECK(strict.error().path == "export[0].Health");
            CHECK(strict.error().limit == "unique-property-slot");
            CHECK(strict.error().no_output);
        }
    }
}

} // namespace

int main() {
    test_two_blueprints_have_isolated_schema_maps();
    test_generated_class_rename_redirection();
    test_same_owner_schema_and_observation_conflicts();
    test_ordinary_object_property_guids_map_ignored();
    test_static_array_slots_and_duplicate_slots();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_guid_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d property GUID validation check(s) failed\n", GFailures);
    return 1;
}
