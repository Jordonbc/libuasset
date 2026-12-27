// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_AI_TABLE_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_AI_TABLE_FIXTURES_H

/**
 * Synthetic AI/input field and resolved DataTable row fixtures for allocation sweeps.
 *
 * These packages provide non-empty object-reference arrays, opaque key spans,
 * synchronized-keys booleans and schema-backed row streams reaching successful
 * decode paths without real assets.
 */

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <string>
#include <vector>

#include "support/allocation/allocation_assets_fixtures.h"

namespace allocation_ai_table_fixtures {

using Bytes = allocation_assets_fixtures::Bytes;
using PackageOwner = allocation_assets_fixtures::PackageOwner;

constexpr std::uint32_t GBehaviorTargetName = 12U;
constexpr std::uint32_t GBlackboardTargetName = 13U;
constexpr std::uint32_t GMappingContextTargetName = 10U;
constexpr std::int32_t GUe4Version = 522;
constexpr std::int32_t GUe5Version = 1018;

/** Builds a BehaviorTree package with RootNode and BlackboardAsset fields. */
inline PackageOwner make_behavior_tree_package() {
    Bytes tags;
    world_asset_fixture::tag_object(tags, 5U, 7U, 1);
    world_asset_fixture::tag_object(tags, 6U, 7U, 0);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    PackageOwner package = world_asset_fixture::make_class_package(
        "/Script/AIModule", "BehaviorTree", payload, static_cast<std::int64_t>(script_end),
        {"RootNode", "BlackboardAsset", "ObjectProperty", "ArrayProperty", "BoolProperty",
         "StructProperty", "IntProperty", "Target"});
    if (package) {
        package->package.summary.versions.ue4 = GUe4Version;
        package->package.summary.versions.ue5 = GUe5Version;
    }
    if (package &&
        !allocation_assets_fixtures::add_target_export(package.get(), GBehaviorTargetName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Builds a BlackboardData package with Parent, Keys and synchronized-keys fields. */
inline PackageOwner make_blackboard_data_package() {
    Bytes tags;
    world_asset_fixture::tag_object(tags, 5U, 8U, 1);
    Bytes keys_value;
    world_asset_fixture::put32(keys_value, 2U);
    const std::uint8_t key_bytes[8] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    keys_value.insert(keys_value.end(), key_bytes, key_bytes + sizeof(key_bytes));
    world_asset_fixture::tag_array(tags, 6U, 9U, 11U, keys_value);
    world_asset_fixture::tag_bool(tags, 7U, 10U, true);
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    PackageOwner package = world_asset_fixture::make_class_package(
        "/Script/AIModule", "BlackboardData", payload, static_cast<std::int64_t>(script_end),
        {"Parent", "Keys", "bHasSynchronizedKeys", "ObjectProperty", "ArrayProperty",
         "BoolProperty", "StructProperty", "IntProperty", "Target"});
    if (package) {
        package->package.summary.versions.ue4 = GUe4Version;
        package->package.summary.versions.ue5 = GUe5Version;
    }
    if (package &&
        !allocation_assets_fixtures::add_target_export(package.get(), GBlackboardTargetName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Builds an InputMappingContext package with Mappings and DefaultKeyMappings fields. */
inline PackageOwner make_input_mapping_context_package() {
    Bytes tags;
    Bytes mappings_value;
    world_asset_fixture::put32(mappings_value, 2U);
    const std::uint8_t mapping_bytes[5] = {0x10U, 0x11U, 0x12U, 0x13U, 0x14U};
    mappings_value.insert(mappings_value.end(), mapping_bytes,
                          mapping_bytes + sizeof(mapping_bytes));
    world_asset_fixture::tag_array(tags, 5U, 8U, 9U, mappings_value);
    const std::uint8_t default_bytes[7] = {0x20U, 0x21U, 0x22U, 0x23U, 0x24U, 0x25U, 0x26U};
    world_asset_fixture::tag_leaf(tags, 6U, 9U, sizeof(default_bytes), 0U);
    tags.insert(tags.end(), default_bytes, default_bytes + sizeof(default_bytes));
    std::size_t script_end = 0U;
    const Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    PackageOwner package =
        world_asset_fixture::make_class_package("/Script/EnhancedInput", "InputMappingContext",
                                                payload, static_cast<std::int64_t>(script_end),
                                                {"Mappings", "DefaultKeyMappings", "ObjectProperty",
                                                 "ArrayProperty", "StructProperty", "Target"});
    if (package) {
        package->package.summary.versions.ue4 = GUe4Version;
        package->package.summary.versions.ue5 = GUe5Version;
    }
    if (package &&
        !allocation_assets_fixtures::add_target_export(package.get(), GMappingContextTargetName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::int32_t GCurrentCorePropertiesVersion = 4;
constexpr std::int64_t GScriptNoneLength = 9;
constexpr std::uint32_t GSchemaFieldCount = 2U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GArrayElementSize = 0U;
constexpr std::uint32_t GSchemaIntNode = 1U;
constexpr std::uint32_t GArrayElementCount = 2U;
constexpr std::int32_t GRowIntValue = 42;
constexpr std::int32_t GArrayFirstValue = 7;
constexpr std::int32_t GArraySecondValue = 9;
constexpr std::int32_t GStructExportReference = 2;
constexpr std::int32_t GImportedStructReference = -2;
constexpr std::int32_t GDataTableClassReference = -3;

enum ResolvedNameIndex : std::uint32_t {
    RT_NONE = 0,
    RT_CORE = 1,
    RT_PACKAGE = 2,
    RT_CLASS = 3,
    RT_SCRIPT_STRUCT = 4,
    RT_ENGINE = 5,
    RT_DATATABLE = 6,
    RT_DATA_TABLE_ASSET = 7,
    RT_ROW_STRUCT_ASSET = 8,
    RT_ROW_STRUCT = 9,
    RT_OBJECT_PROPERTY = 10,
    RT_INT_PROPERTY = 11,
    RT_ARRAY_PROPERTY = 12,
    RT_ROW1 = 13,
    RT_FIELD_INT = 14,
    RT_FIELD_ARRAY = 15,
    RT_INNER_INT = 16,
    RT_UINT16_PROPERTY = 17,
    RT_FIELD_EXTRA = 18,
    RT_COUNT = 19
};

inline const char* resolved_name(std::uint32_t index) {
    static const char* const names[RT_COUNT] = {"None",           "/Script/CoreUObject",
                                                "Package",        "Class",
                                                "ScriptStruct",   "/Script/Engine",
                                                "DataTable",      "MyTable",
                                                "MyRowStruct",    "RowStruct",
                                                "ObjectProperty", "IntProperty",
                                                "ArrayProperty",  "Row1",
                                                "FieldInt",       "FieldArray",
                                                "InnerInt",       "UInt16Property",
                                                "FieldExtra"};
    return names[index];
}

/** Appends one 16-bit little-endian value. */
inline void put_u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

/** Appends one modern schema field body. */
inline void append_schema_field_body(Bytes& out, std::uint32_t field_name, std::uint32_t array_dim,
                                     std::uint32_t element_size) {
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(field_name));
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, array_dim);
    world_asset_fixture::put32(out, element_size);
    world_asset_fixture::put64(out, 0U);
    put_u16(out, 0U);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(RT_NONE));
    out.push_back(0U);
}

/** Appends one modern leaf tag header. */
inline void append_tag_leaf(Bytes& out, std::uint32_t name, std::uint32_t type,
                            std::uint32_t value_size) {
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(name));
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(type));
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, value_size);
    out.push_back(0U);
}

/** Appends one modern int tag. */
inline void append_tag_int(Bytes& out, std::uint32_t name, std::uint32_t type, std::int32_t value) {
    append_tag_leaf(out, name, type, GIntElementSize);
    world_asset_fixture::put32(out, static_cast<std::uint32_t>(value));
}

/** Appends one modern object-reference tag. */
inline void append_tag_object(Bytes& out, std::uint32_t name, std::uint32_t type,
                              std::int32_t reference) {
    append_tag_leaf(out, name, type, GIntElementSize);
    world_asset_fixture::put32(out, static_cast<std::uint32_t>(reference));
}

/** Appends one modern int-array tag with two elements. */
inline void append_tag_int_array(Bytes& out, std::uint32_t name, std::uint32_t array_type,
                                 std::uint32_t child_type, std::int32_t first,
                                 std::int32_t second) {
    const std::uint32_t value_size = (GArrayElementCount + 1U) * GIntElementSize;
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(name));
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(array_type));
    world_asset_fixture::put32(out, 1U);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(child_type));
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, value_size);
    out.push_back(0U);
    world_asset_fixture::put32(out, GArrayElementCount);
    world_asset_fixture::put32(out, static_cast<std::uint32_t>(first));
    world_asset_fixture::put32(out, static_cast<std::uint32_t>(second));
}

/** Builds the resolved row-struct export payload. */
inline Bytes make_struct_payload(std::int32_t super_struct) {
    Bytes out;
    out.push_back(0U);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(RT_NONE));
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, static_cast<std::uint32_t>(super_struct));
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, GSchemaFieldCount);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(RT_INT_PROPERTY));
    append_schema_field_body(out, RT_FIELD_INT, GSchemaArrayDim, GIntElementSize);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(RT_ARRAY_PROPERTY));
    append_schema_field_body(out, RT_FIELD_ARRAY, GSchemaArrayDim, GArrayElementSize);
    world_asset_fixture::put_name(out, static_cast<std::int32_t>(RT_INT_PROPERTY));
    append_schema_field_body(out, RT_INNER_INT, GSchemaArrayDim, GIntElementSize);
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, 0U);
    world_asset_fixture::put32(out, 0U);
    return out;
}

/** Builds one valid row tagged stream with int and int-array fields. */
inline Bytes make_valid_row_stream() {
    Bytes stream;
    append_tag_int(stream, RT_FIELD_INT, RT_INT_PROPERTY, GRowIntValue);
    append_tag_int_array(stream, RT_FIELD_ARRAY, RT_ARRAY_PROPERTY, RT_INT_PROPERTY,
                         GArrayFirstValue, GArraySecondValue);
    world_asset_fixture::put_name(stream, static_cast<std::int32_t>(RT_NONE));
    return stream;
}

/** Adds one import record with explicit optional package-name spelling. */
inline bool add_import(uasset_package* package, std::uint32_t class_package,
                       std::uint32_t class_name, std::uint32_t object_name,
                       std::int32_t outer_index, std::uint32_t package_name,
                       bool has_package_name) {
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(class_package);
    import.class_name.index = static_cast<std::int32_t>(class_name);
    import.object_name.index = static_cast<std::int32_t>(object_name);
    import.outer_index = outer_index;
    if (has_package_name) {
        import.package_name.index = static_cast<std::int32_t>(package_name);
        import.has_package_name = 1U;
    }
    std::uint32_t added = 0U;
    return uasset_package_add_import(package, &import, &added, nullptr) == UASSET_OK;
}

/** Adds one export with explicit class and object references. */
inline bool add_export(uasset_package* package, std::int32_t class_index, std::uint32_t object_name,
                       const Bytes& payload, std::int64_t script_end, std::uint32_t* out_index) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    if (script_end > 0) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = script_end;
    }
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                     nullptr) == UASSET_OK;
}

/** Builds a resolved DataTable package with inline row schema and values. */
inline PackageOwner make_resolved_data_table_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = false;
    package->package.summary.byte_swapped = false;
    if (uasset_package_declare_custom_version(
            package.get(), GCoreKey, GCurrentCorePropertiesVersion, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (std::uint32_t index = 0U; index < RT_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), resolved_name(index), &added, nullptr) !=
                UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (!add_import(package.get(), RT_CORE, RT_PACKAGE, RT_CORE, 0, 0U, false) ||
        !add_import(package.get(), RT_CORE, RT_CLASS, RT_SCRIPT_STRUCT, -1, 0U, false) ||
        !add_import(package.get(), RT_CORE, RT_CLASS, RT_DATATABLE, 0, RT_ENGINE, true)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    Bytes table_tags;
    append_tag_object(table_tags, RT_ROW_STRUCT, RT_OBJECT_PROPERTY, GStructExportReference);
    const Bytes row_stream = make_valid_row_stream();
    Bytes table_payload;
    table_payload.push_back(0U);
    table_payload.insert(table_payload.end(), table_tags.begin(), table_tags.end());
    world_asset_fixture::put_name(table_payload, static_cast<std::int32_t>(RT_NONE));
    const std::int64_t table_script_end = static_cast<std::int64_t>(table_payload.size());
    world_asset_fixture::put32(table_payload, 0U);
    world_asset_fixture::put32(table_payload, 1U);
    world_asset_fixture::put_name(table_payload, static_cast<std::int32_t>(RT_ROW1));
    table_payload.insert(table_payload.end(), row_stream.begin(), row_stream.end());

    const Bytes struct_payload = make_struct_payload(0);
    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, RT_DATA_TABLE_ASSET, table_payload,
                    table_script_end, &export_index) ||
        export_index != 0U ||
        !add_export(package.get(), GImportedStructReference, RT_ROW_STRUCT_ASSET, struct_payload,
                    GScriptNoneLength, &export_index) ||
        export_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

} // namespace allocation_ai_table_fixtures

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_ASSETS_AI_TABLE_FIXTURES_H
