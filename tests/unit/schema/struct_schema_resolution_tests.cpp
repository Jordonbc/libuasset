// SPDX-License-Identifier: MPL-2.0

#include "schema/struct_schema_resolution.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <libuasset/advanced/package/custom_versions.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::int32_t GUe4Version = 522;
constexpr std::int32_t GUe5Version = 1018;
constexpr std::int32_t GCurrentCorePropertiesVersion = 4;
constexpr std::int32_t GLegacyCorePropertiesVersion = 3;
constexpr std::int32_t GPreUe5Version = 0;
constexpr std::int64_t GScriptNoneLength = 9;
constexpr std::int32_t GSelfStructReference = 2;
constexpr std::int32_t GParentStructReference = 2;
constexpr std::int32_t GChildStructReference = 3;
constexpr std::int32_t GNestedStructReference = 3;
constexpr std::int32_t GInheritedSuperReference = 1;
constexpr std::int32_t GOutOfRangeReference = 99;
constexpr std::int32_t GImportedStructReference = -2;
constexpr std::int32_t GDataTableClassReference = -3;
constexpr std::uint32_t GSchemaNodeCount = 3U;
constexpr std::uint32_t GSchemaRootPropertyCount = 2U;
constexpr std::uint32_t GStructFlagsWord = 0x1234U;
constexpr std::size_t GStructFlagsBytes = 4U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GStructElementSize = 0U;
constexpr std::uint32_t GSelfStructExportIndex = 1U;
constexpr std::uint32_t GChildStructExportIndex = 2U;
constexpr std::uint32_t GNestedStructExportIndex = 2U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_SCRIPT_STRUCT,
    N_ENGINE,
    N_DATATABLE,
    N_ASSET,
    N_ROW_STRUCT_ASSET,
    N_INT_PROPERTY,
    N_STRUCT_PROPERTY,
    N_FIELD_A,
    N_STRUCT_FIELD,
    N_BASE_FIELD,
    N_CHILD_FIELD,
    N_NESTED_FIELD,
    N_BASE_STRUCT,
    N_DERIVED_STRUCT,
    N_NESTED_STRUCT,
    N_COUNT
};

constexpr const char* GNames[N_COUNT] = {
    "None",           "/Script/CoreUObject", "Package",        "Class",
    "ScriptStruct",   "/Script/Engine",      "DataTable",      "Asset",
    "RowStructAsset", "IntProperty",         "StructProperty", "FieldA",
    "FieldStruct",    "BaseField",           "ChildField",     "NestedField",
    "BaseStruct",     "DerivedStruct",       "NestedStruct"};

void put_u16_order(Bytes& out, std::uint16_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (1U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_u32_order(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_i32_order(Bytes& out, std::int32_t value, bool swapped) {
    put_u32_order(out, static_cast<std::uint32_t>(value), swapped);
}

void put_u64_order(Bytes& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (7U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_name_order(Bytes& out, std::uint32_t index, bool swapped, std::uint32_t number = 0U) {
    put_u32_order(out, index, swapped);
    put_u32_order(out, number, swapped);
}

void append_schema_field_body(Bytes& out, bool swapped, std::uint32_t field_name,
                              std::uint32_t array_dim, std::uint32_t element_size) {
    put_name_order(out, field_name, swapped);
    put_u32_order(out, 0U, swapped); // FlagsPrivateDummy.
    put_u32_order(out, 0U, swapped); // Metadata presence.
    put_i32_order(out, static_cast<std::int32_t>(array_dim), swapped);
    put_i32_order(out, static_cast<std::int32_t>(element_size), swapped);
    put_u64_order(out, 0U, swapped);      // PropertyFlags.
    put_u16_order(out, 0U, swapped);      // DefaultRepIndex.
    put_name_order(out, N_NONE, swapped); // RepNotifyFunc.
    out.push_back(0U);                    // BlueprintReplicationCondition.
}

enum class SchemaFieldKind { integer, struct_reference };

struct SchemaFieldSpec {
    SchemaFieldKind kind = SchemaFieldKind::integer;
    std::uint32_t name = N_NONE;
    std::int32_t struct_reference = 0;
};

void append_schema_field(Bytes& out, bool swapped, const SchemaFieldSpec& field) {
    if (field.kind == SchemaFieldKind::integer) {
        put_name_order(out, N_INT_PROPERTY, swapped);
        append_schema_field_body(out, swapped, field.name, GSchemaArrayDim, GIntElementSize);
        return;
    }
    put_name_order(out, N_STRUCT_PROPERTY, swapped);
    append_schema_field_body(out, swapped, field.name, GSchemaArrayDim, GStructElementSize);
    put_i32_order(out, field.struct_reference, swapped);
}

Bytes make_struct_payload_with_fields(bool swapped, std::int32_t super_struct,
                                      const std::vector<SchemaFieldSpec>& fields) {
    Bytes out;
    out.push_back(0U); // Root class-control byte.
    put_name_order(out, N_NONE, swapped);
    put_i32_order(out, 0, swapped);            // Lazy GUID marker: false.
    put_i32_order(out, super_struct, swapped); // SuperStruct.
    put_i32_order(out, 0, swapped);            // Children count.
    put_i32_order(out, static_cast<std::int32_t>(fields.size()), swapped);
    for (const SchemaFieldSpec& field : fields) {
        append_schema_field(out, swapped, field);
    }
    put_i32_order(out, 0, swapped); // Script bytecode buffer size.
    put_i32_order(out, 0, swapped); // Serialized script size.
    put_u32_order(out, GStructFlagsWord, swapped);
    return out;
}

Bytes make_struct_payload(bool swapped, std::int32_t super_struct = 0) {
    std::vector<SchemaFieldSpec> fields;
    fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_FIELD_A, 0});
    fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, GSelfStructReference});
    return make_struct_payload_with_fields(swapped, super_struct, fields);
}

bool add_import(uasset_package* package, std::uint32_t class_package, std::uint32_t class_name,
                std::uint32_t object_name, std::int32_t outer_index, std::uint32_t package_name,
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

bool add_export(uasset_package* package, std::int32_t class_index, std::uint32_t object_name,
                const Bytes& payload, std::int64_t script_end, std::uint32_t* out_index) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    const bool stores_offsets = package->package.summary.versions.ue5_at_least(
        libuasset::ue5_version::kScriptSerializationOffset);
    entry.script_serialization_end_offset = stores_offsets ? script_end : 0;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                     nullptr) == UASSET_OK;
}

PackageOwner make_package_with_structs(const std::vector<Bytes>& struct_payloads,
                                       const std::vector<std::uint32_t>& struct_names, bool swapped,
                                       std::int32_t core_properties_version,
                                       std::int32_t ue5_version) {
    if (struct_payloads.size() != struct_names.size() || struct_payloads.empty()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = ue5_version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (uasset_package_declare_custom_version(package.get(), GCoreKey, core_properties_version,
                                              nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), GNames[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (!add_import(package.get(), N_CORE, N_PACKAGE, N_CORE, 0, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_SCRIPT_STRUCT, -1, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_DATATABLE, 0, N_ENGINE, true)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    Bytes table_payload;
    table_payload.push_back(0U);
    put_name_order(table_payload, N_NONE, swapped);
    const std::int64_t table_script_end = static_cast<std::int64_t>(table_payload.size());
    put_i32_order(table_payload, 0, swapped);
    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, N_ASSET, table_payload,
                    table_script_end, &export_index) ||
        export_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (std::size_t index = 0U; index < struct_payloads.size(); ++index) {
        if (!add_export(package.get(), GImportedStructReference, struct_names[index],
                        struct_payloads[index], GScriptNoneLength, &export_index) ||
            export_index != static_cast<std::uint32_t>(index) + 1U) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    return package;
}

PackageOwner make_package(const Bytes& struct_payload, bool swapped,
                          std::int32_t core_properties_version = GCurrentCorePropertiesVersion,
                          std::int32_t ue5_version = GUe5Version) {
    const std::vector<Bytes> payloads{struct_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET};
    return make_package_with_structs(payloads, names, swapped, core_properties_version,
                                     ue5_version);
}

/** Builds a legacy pre-FProperties struct whose Children list references one UIntProperty. */
PackageOwner make_legacy_struct_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (uasset_package_declare_custom_version(package.get(), GCoreKey, GLegacyCorePropertiesVersion,
                                              nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), GNames[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    std::uint32_t uint_property_name = 0U;
    if (uasset_package_add_name(package.get(), "UIntProperty", &uint_property_name, nullptr) !=
        UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (!add_import(package.get(), N_CORE, N_PACKAGE, N_CORE, 0, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_SCRIPT_STRUCT, -1, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_DATATABLE, 0, N_ENGINE, true)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const std::uint32_t property_import = uasset_package_import_count(package.get());
    if (!add_import(package.get(), N_CORE, N_CLASS, uint_property_name, -1, 0U, false)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const std::int32_t uint_property_class = -static_cast<std::int32_t>(property_import) - 1;

    Bytes table_payload;
    table_payload.push_back(0U);
    put_name_order(table_payload, N_NONE, swapped);
    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, N_ASSET, table_payload,
                    static_cast<std::int64_t>(table_payload.size()), &export_index) ||
        export_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }

    Bytes struct_payload;
    struct_payload.push_back(0U);
    put_name_order(struct_payload, N_NONE, swapped);
    put_i32_order(struct_payload, 0, swapped); // Lazy GUID marker: false.
    put_i32_order(struct_payload, 0, swapped); // SuperStruct.
    put_i32_order(struct_payload, 1, swapped); // Children count.
    put_i32_order(struct_payload, 3, swapped); // Child export index 2 (reference 3).
    put_i32_order(struct_payload, 0, swapped); // Script bytecode size.
    put_i32_order(struct_payload, 0, swapped); // Serialized script size.
    put_u32_order(struct_payload, GStructFlagsWord, swapped);
    if (!add_export(package.get(), GImportedStructReference, N_ROW_STRUCT_ASSET, struct_payload,
                    GScriptNoneLength, &export_index) ||
        export_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }

    Bytes property_payload;
    property_payload.push_back(0U);
    put_name_order(property_payload, N_NONE, swapped);
    put_i32_order(property_payload, 0, swapped); // Lazy GUID marker: false.
    put_i32_order(property_payload, static_cast<std::int32_t>(GSchemaArrayDim), swapped);
    put_u64_order(property_payload, 0U, swapped);      // PropertyFlags.
    put_name_order(property_payload, N_NONE, swapped); // RepNotifyFunc.
    if (!add_export(package.get(), uint_property_class, N_FIELD_A, property_payload,
                    GScriptNoneLength, &export_index) ||
        export_index != 2U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void test_resolution_roundtrip(bool swapped) {
    const Bytes payload = make_struct_payload(swapped);
    PackageOwner package = make_package(payload, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution resolved =
        libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
    CHECK(resolved.status == libuasset::StructSchemaResolutionStatus::resolved);
    CHECK(resolved.export_index == 1U);
    CHECK(resolved.error.empty());
    CHECK(resolved.schema.nodes.size() == GSchemaNodeCount);
    if (resolved.schema.nodes.size() == GSchemaNodeCount) {
        CHECK(resolved.schema.nodes[0].info.property_count == GSchemaRootPropertyCount);
        CHECK(resolved.schema.nodes[1].info.property_kind == libuasset::GSchemaPropertyInt32);
        CHECK(resolved.schema.nodes[1].info.name.index == static_cast<std::int32_t>(N_FIELD_A));
        CHECK(resolved.schema.nodes[2].info.property_kind == libuasset::GSchemaPropertyStruct);
        CHECK(resolved.schema.nodes[2].info.has_object_ref == 1U);
        CHECK(resolved.schema.nodes[2].info.object_ref == GSelfStructReference);
    }
    CHECK(resolved.export_index == GSelfStructExportIndex);
    CHECK(resolved.nested_bindings.size() == 1U);
    if (resolved.nested_bindings.size() == 1U) {
        CHECK(resolved.nested_bindings[0].schema_node_index == 2U);
        CHECK(resolved.nested_bindings[0].target_export_index == GSelfStructExportIndex);
    }
    CHECK(resolved.nested_structs.empty());

    const libuasset::StructSchemaResolution null_result =
        libuasset::resolve_local_script_struct_schema(package->package, 0);
    CHECK(null_result.status == libuasset::StructSchemaResolutionStatus::null_reference);
    CHECK(null_result.error.category == libuasset::ErrorCategory::schema_unresolved);

    const libuasset::StructSchemaResolution out_of_range =
        libuasset::resolve_local_script_struct_schema(package->package, GOutOfRangeReference);
    CHECK(out_of_range.status == libuasset::StructSchemaResolutionStatus::out_of_range);
    CHECK(out_of_range.error.category == libuasset::ErrorCategory::malformed_structure);

    const libuasset::StructSchemaResolution imported =
        libuasset::resolve_local_script_struct_schema(package->package, GImportedStructReference);
    CHECK(imported.status == libuasset::StructSchemaResolutionStatus::imported_reference);
    CHECK(imported.error.category == libuasset::ErrorCategory::schema_unresolved);

    const libuasset::StructSchemaResolution non_struct =
        libuasset::resolve_local_script_struct_schema(package->package, 1);
    CHECK(non_struct.status == libuasset::StructSchemaResolutionStatus::not_script_struct);
    CHECK(non_struct.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(non_struct.export_index == 0U);
}

void test_legacy_and_malformed() {
    const Bytes payload = make_struct_payload(false);
    PackageOwner legacy = make_legacy_struct_package(false);
    CHECK(legacy != nullptr);
    if (legacy) {
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(legacy->package, GSelfStructReference);
        CHECK(result.status == libuasset::StructSchemaResolutionStatus::resolved);
        CHECK(result.schema.nodes.size() == 2U);
        if (result.schema.nodes.size() == 2U) {
            CHECK(result.schema.nodes[0].info.property_count == 1U);
            CHECK(result.schema.nodes[1].info.property_kind == libuasset::GSchemaPropertyInt32);
            CHECK(result.schema.nodes[1].info.array_dim ==
                  static_cast<std::int32_t>(GSchemaArrayDim));
        }
    }
    PackageOwner pre_ue5 =
        make_package(payload, false, GCurrentCorePropertiesVersion, GPreUe5Version);
    CHECK(pre_ue5 != nullptr);
    if (pre_ue5) {
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(pre_ue5->package, GSelfStructReference);
        CHECK(result.status == libuasset::StructSchemaResolutionStatus::unsupported_layout);
        CHECK(result.error.category == libuasset::ErrorCategory::unsupported_operation);
    }
    Bytes truncated = payload;
    truncated.resize(truncated.size() - GStructFlagsBytes);
    PackageOwner malformed = make_package(truncated, false);
    CHECK(malformed != nullptr);
    if (malformed) {
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(malformed->package, GSelfStructReference);
        CHECK(result.status == libuasset::StructSchemaResolutionStatus::malformed);
        CHECK(result.error.category == libuasset::ErrorCategory::malformed_property ||
              result.error.category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_inherited_schema(bool swapped) {
    const Bytes payload = make_struct_payload(swapped, GInheritedSuperReference);
    PackageOwner package = make_package(payload, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution result =
        libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
    CHECK(result.status == libuasset::StructSchemaResolutionStatus::inherited_schema);
    CHECK(result.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(std::strstr(result.error.message.c_str(), "SuperStruct") != nullptr);
}

void test_local_inheritance(bool swapped) {
    std::vector<SchemaFieldSpec> parent_fields;
    parent_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    std::vector<SchemaFieldSpec> child_fields;
    child_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_CHILD_FIELD, 0});
    const Bytes parent_payload = make_struct_payload_with_fields(swapped, 0, parent_fields);
    const Bytes child_payload =
        make_struct_payload_with_fields(swapped, GParentStructReference, child_fields);
    const std::vector<Bytes> payloads{parent_payload, child_payload};
    const std::vector<std::uint32_t> names{N_BASE_STRUCT, N_DERIVED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution parent =
        libuasset::resolve_local_script_struct_schema(package->package, GParentStructReference);
    CHECK(parent.status == libuasset::StructSchemaResolutionStatus::resolved);
    const libuasset::StructSchemaResolution child =
        libuasset::resolve_local_script_struct_schema(package->package, GChildStructReference);
    CHECK(child.status == libuasset::StructSchemaResolutionStatus::resolved);
    CHECK(child.export_index == GChildStructExportIndex);
    CHECK(child.schema.nodes.size() == 3U);
    if (child.schema.nodes.size() == 3U && parent.schema.nodes.size() == 2U) {
        CHECK(child.schema.nodes[0].info.property_count == 2U);
        CHECK(child.schema.nodes[0].info.child_count == 2U);
        CHECK(child.schema.nodes[0].info.first_child == 1U);
        CHECK(child.schema.nodes[1].info.name.index == static_cast<std::int32_t>(N_BASE_FIELD));
        CHECK(child.schema.nodes[1].info.parent_index == 0U);
        CHECK(child.schema.nodes[1].info.next_sibling == 2U);
        CHECK(child.schema.nodes[1].info.byte_offset == parent.schema.nodes[1].info.byte_offset);
        CHECK(child.schema.nodes[2].info.name.index == static_cast<std::int32_t>(N_CHILD_FIELD));
        CHECK(child.schema.nodes[2].info.parent_index == 0U);
        CHECK(child.schema.nodes[2].info.next_sibling == libuasset::GSchemaNoIndex);
    }
    const std::vector<std::uint32_t> standalone_names{N_DERIVED_STRUCT};
    const Bytes child_without_super = make_struct_payload_with_fields(swapped, 0, child_fields);
    const std::vector<Bytes> standalone_payloads_without_super{child_without_super};
    PackageOwner standalone =
        make_package_with_structs(standalone_payloads_without_super, standalone_names, swapped,
                                  GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(standalone != nullptr);
    if (standalone && child.schema.nodes.size() == 3U) {
        const libuasset::StructSchemaResolution child_base =
            libuasset::resolve_local_script_struct_schema(standalone->package,
                                                          GParentStructReference);
        CHECK(child_base.status == libuasset::StructSchemaResolutionStatus::resolved);
        if (child_base.status == libuasset::StructSchemaResolutionStatus::resolved &&
            !parent.schema.nodes.empty()) {
            CHECK(child.schema.nodes[0].info.byte_size ==
                  parent.schema.nodes[0].info.byte_size +
                      child_base.schema.nodes[0].info.byte_size);
            CHECK(child.schema.nodes[2].info.byte_offset ==
                  child_base.schema.nodes[1].info.byte_offset);
        }
    }
}

void test_inheritance_cycle(bool swapped) {
    std::vector<SchemaFieldSpec> fields;
    fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    const Bytes first_payload =
        make_struct_payload_with_fields(swapped, GChildStructReference, fields);
    const Bytes second_payload =
        make_struct_payload_with_fields(swapped, GParentStructReference, fields);
    const std::vector<Bytes> payloads{first_payload, second_payload};
    const std::vector<std::uint32_t> names{N_BASE_STRUCT, N_DERIVED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution result =
        libuasset::resolve_local_script_struct_schema(package->package, GParentStructReference);
    CHECK(result.status == libuasset::StructSchemaResolutionStatus::inheritance_cycle);
    CHECK(result.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(std::strstr(result.error.message.c_str(), "cycle") != nullptr);
}

void test_duplicate_field_identity(bool swapped) {
    std::vector<SchemaFieldSpec> parent_fields;
    parent_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    std::vector<SchemaFieldSpec> child_fields;
    child_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    const Bytes parent_payload = make_struct_payload_with_fields(swapped, 0, parent_fields);
    const Bytes child_payload =
        make_struct_payload_with_fields(swapped, GParentStructReference, child_fields);
    const std::vector<Bytes> payloads{parent_payload, child_payload};
    const std::vector<std::uint32_t> names{N_BASE_STRUCT, N_DERIVED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution inherited =
        libuasset::resolve_local_script_struct_schema(package->package, GChildStructReference);
    CHECK(inherited.status == libuasset::StructSchemaResolutionStatus::duplicate_field_identity);
    CHECK(inherited.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(std::strstr(inherited.error.message.c_str(), "duplicate") != nullptr);

    std::vector<SchemaFieldSpec> duplicate_fields;
    duplicate_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    duplicate_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_BASE_FIELD, 0});
    const Bytes duplicate_payload = make_struct_payload_with_fields(swapped, 0, duplicate_fields);
    const std::vector<Bytes> duplicate_payloads{duplicate_payload};
    const std::vector<std::uint32_t> duplicate_names{N_BASE_STRUCT};
    PackageOwner duplicate_package = make_package_with_structs(
        duplicate_payloads, duplicate_names, swapped, GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(duplicate_package != nullptr);
    if (duplicate_package) {
        const libuasset::StructSchemaResolution duplicate =
            libuasset::resolve_local_script_struct_schema(duplicate_package->package,
                                                          GParentStructReference);
        CHECK(duplicate.status ==
              libuasset::StructSchemaResolutionStatus::duplicate_field_identity);
        CHECK(duplicate.error.category == libuasset::ErrorCategory::schema_unresolved);
    }
}

void test_invalid_inherited_parents(bool swapped) {
    const std::int32_t parent_references[] = {GImportedStructReference, GOutOfRangeReference};
    for (const std::int32_t reference : parent_references) {
        std::vector<SchemaFieldSpec> fields;
        fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_CHILD_FIELD, 0});
        const Bytes payload = make_struct_payload_with_fields(swapped, reference, fields);
        const std::vector<Bytes> payloads{payload};
        const std::vector<std::uint32_t> names{N_DERIVED_STRUCT};
        PackageOwner package = make_package_with_structs(
            payloads, names, swapped, GCurrentCorePropertiesVersion, GUe5Version);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(package->package, GParentStructReference);
        CHECK(result.status == libuasset::StructSchemaResolutionStatus::inherited_schema);
        CHECK(result.error.category == libuasset::ErrorCategory::schema_unresolved);
        CHECK(std::strstr(result.error.message.c_str(), "SuperStruct") != nullptr);
    }
}

void test_nested_struct_resolution(bool swapped) {
    std::vector<SchemaFieldSpec> root_fields;
    root_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_FIELD_A, 0});
    root_fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, GNestedStructReference});
    std::vector<SchemaFieldSpec> nested_fields;
    nested_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_NESTED_FIELD, 0});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution result =
        libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
    CHECK(result.status == libuasset::StructSchemaResolutionStatus::resolved);
    CHECK(result.export_index == GSelfStructExportIndex);
    CHECK(result.nested_bindings.size() == 1U);
    if (result.nested_bindings.size() == 1U) {
        CHECK(result.nested_bindings[0].schema_node_index == 2U);
        CHECK(result.nested_bindings[0].target_export_index == GNestedStructExportIndex);
    }
    CHECK(result.nested_structs.size() == 1U);
    if (result.nested_structs.size() == 1U) {
        const libuasset::ResolvedNestedStructSchema& nested = result.nested_structs[0];
        CHECK(nested.export_index == GNestedStructExportIndex);
        CHECK(nested.schema.nodes.size() == 2U);
        if (nested.schema.nodes.size() == 2U) {
            CHECK(nested.schema.nodes[0].info.property_count == 1U);
            CHECK(nested.schema.nodes[1].info.name.index ==
                  static_cast<std::int32_t>(N_NESTED_FIELD));
        }
        CHECK(nested.nested_bindings.empty());
    }
}

void test_repeated_nested_reference_reuse(bool swapped) {
    std::vector<SchemaFieldSpec> root_fields;
    root_fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, GNestedStructReference});
    root_fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_NESTED_FIELD, GNestedStructReference});
    std::vector<SchemaFieldSpec> nested_fields;
    nested_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_FIELD_A, 0});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution result =
        libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
    CHECK(result.status == libuasset::StructSchemaResolutionStatus::resolved);
    CHECK(result.nested_bindings.size() == 2U);
    if (result.nested_bindings.size() == 2U) {
        CHECK(result.nested_bindings[0].schema_node_index == 1U);
        CHECK(result.nested_bindings[1].schema_node_index == 2U);
        CHECK(result.nested_bindings[0].target_export_index == GNestedStructExportIndex);
        CHECK(result.nested_bindings[1].target_export_index == GNestedStructExportIndex);
    }
    CHECK(result.nested_structs.size() == 1U);
    if (result.nested_structs.size() == 1U) {
        CHECK(result.nested_structs[0].export_index == GNestedStructExportIndex);
        CHECK(result.nested_structs[0].schema.nodes.size() == 2U);
    }
}

void test_nested_cyclic_references(bool swapped) {
    std::vector<SchemaFieldSpec> root_fields;
    root_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_FIELD_A, 0});
    root_fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, GNestedStructReference});
    std::vector<SchemaFieldSpec> nested_fields;
    nested_fields.push_back(SchemaFieldSpec{SchemaFieldKind::integer, N_NESTED_FIELD, 0});
    nested_fields.push_back(
        SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, GParentStructReference});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};
    PackageOwner package = make_package_with_structs(payloads, names, swapped,
                                                     GCurrentCorePropertiesVersion, GUe5Version);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const libuasset::StructSchemaResolution result =
        libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
    CHECK(result.status == libuasset::StructSchemaResolutionStatus::resolved);
    CHECK(result.nested_structs.size() == 1U);
    if (result.nested_structs.size() == 1U) {
        const libuasset::ResolvedNestedStructSchema& nested = result.nested_structs[0];
        CHECK(nested.export_index == GNestedStructExportIndex);
        CHECK(nested.nested_bindings.size() == 1U);
        if (nested.nested_bindings.size() == 1U) {
            CHECK(nested.nested_bindings[0].schema_node_index == 2U);
            CHECK(nested.nested_bindings[0].target_export_index == GSelfStructExportIndex);
        }
    }
}

void test_nested_reference_failures(bool swapped) {
    struct FailureCase {
        std::int32_t reference;
        libuasset::StructSchemaResolutionStatus expected_status;
    };
    const FailureCase cases[] = {
        {0, libuasset::StructSchemaResolutionStatus::null_reference},
        {GImportedStructReference, libuasset::StructSchemaResolutionStatus::imported_reference},
        {1, libuasset::StructSchemaResolutionStatus::not_script_struct}};
    for (const FailureCase& failure : cases) {
        std::vector<SchemaFieldSpec> root_fields;
        root_fields.push_back(
            SchemaFieldSpec{SchemaFieldKind::struct_reference, N_STRUCT_FIELD, failure.reference});
        const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
        const std::vector<Bytes> payloads{root_payload};
        const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET};
        PackageOwner package = make_package_with_structs(
            payloads, names, swapped, GCurrentCorePropertiesVersion, GUe5Version);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(package->package, GSelfStructReference);
        CHECK(result.status == failure.expected_status);
        CHECK(result.error.category == libuasset::ErrorCategory::schema_unresolved);
        CHECK(std::strstr(result.error.message.c_str(), "Nested StructProperty") != nullptr);
    }
}

} // namespace

int main() {
    test_resolution_roundtrip(false);
    test_resolution_roundtrip(true);
    test_legacy_and_malformed();
    test_inherited_schema(false);
    test_inherited_schema(true);
    test_local_inheritance(false);
    test_local_inheritance(true);
    test_inheritance_cycle(false);
    test_inheritance_cycle(true);
    test_duplicate_field_identity(false);
    test_duplicate_field_identity(true);
    test_invalid_inherited_parents(false);
    test_invalid_inherited_parents(true);
    test_nested_struct_resolution(false);
    test_nested_struct_resolution(true);
    test_repeated_nested_reference_reuse(false);
    test_repeated_nested_reference_reuse(true);
    test_nested_cyclic_references(false);
    test_nested_cyclic_references(true);
    test_nested_reference_failures(false);
    test_nested_reference_failures(true);
    return GFailures == 0 ? 0 : 1;
}
