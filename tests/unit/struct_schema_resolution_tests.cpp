#include "struct_schema_resolution.h"

#include <libuasset/libuasset_custom_versions.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "c_api_internal.h"
#include "versioning.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

const lu_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::int32_t GUe4Version = 522;
constexpr std::int32_t GUe5Version = 1018;
constexpr std::int32_t GCurrentCorePropertiesVersion = 4;
constexpr std::int32_t GLegacyCorePropertiesVersion = 3;
constexpr std::int32_t GPreUe5Version = 0;
constexpr std::int64_t GScriptNoneLength = 9;
constexpr std::int32_t GSelfStructReference = 2;
constexpr std::int32_t GInheritedSuperReference = 1;
constexpr std::int32_t GOutOfRangeReference = 99;
constexpr std::int32_t GImportedStructReference = -2;
constexpr std::int32_t GDataTableClassReference = -3;
constexpr std::uint32_t GSchemaFieldCount = 2U;
constexpr std::uint32_t GSchemaNodeCount = 3U;
constexpr std::uint32_t GSchemaRootPropertyCount = 2U;
constexpr std::uint32_t GStructFlagsWord = 0x1234U;
constexpr std::size_t GStructFlagsBytes = 4U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GStructElementSize = 0U;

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
    N_COUNT
};

constexpr const char* GNames[N_COUNT] = {
    "None",             "/Script/CoreUObject", "Package",       "Class",
    "ScriptStruct",     "/Script/Engine",      "DataTable",     "Asset",
    "RowStructAsset",   "IntProperty",         "StructProperty", "FieldA",
    "FieldStruct"};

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
    put_u64_order(out, 0U, swapped); // PropertyFlags.
    put_u16_order(out, 0U, swapped); // DefaultRepIndex.
    put_name_order(out, N_NONE, swapped); // RepNotifyFunc.
    out.push_back(0U); // BlueprintReplicationCondition.
}

void append_int_schema_field(Bytes& out, bool swapped) {
    put_name_order(out, N_INT_PROPERTY, swapped);
    append_schema_field_body(out, swapped, N_FIELD_A, GSchemaArrayDim, GIntElementSize);
}

void append_struct_schema_field(Bytes& out, bool swapped) {
    put_name_order(out, N_STRUCT_PROPERTY, swapped);
    append_schema_field_body(out, swapped, N_STRUCT_FIELD, GSchemaArrayDim, GStructElementSize);
    put_i32_order(out, GSelfStructReference, swapped); // Struct ref points back to this export.
}

Bytes make_struct_payload(bool swapped, std::int32_t super_struct = 0) {
    Bytes out;
    out.push_back(0U); // Root class-control byte.
    put_name_order(out, N_NONE, swapped);
    put_i32_order(out, 0, swapped); // Lazy GUID marker: false.
    put_i32_order(out, super_struct, swapped); // SuperStruct.
    put_i32_order(out, 0, swapped); // Children count.
    put_i32_order(out, static_cast<std::int32_t>(GSchemaFieldCount), swapped);
    append_int_schema_field(out, swapped);
    append_struct_schema_field(out, swapped);
    put_i32_order(out, 0, swapped); // Script bytecode buffer size.
    put_i32_order(out, 0, swapped); // Serialized script size.
    put_u32_order(out, GStructFlagsWord, swapped);
    return out;
}

bool add_import(lu_package* package, std::uint32_t class_package, std::uint32_t class_name,
                std::uint32_t object_name, std::int32_t outer_index, std::uint32_t package_name,
                bool has_package_name) {
    lu_import_info import;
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
    return lu_package_add_import(package, &import, &added, nullptr) == LU_OK;
}

bool add_export(lu_package* package, std::int32_t class_index, std::uint32_t object_name,
                const Bytes& payload, std::int64_t script_end, std::uint32_t* out_index) {
    lu_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    const bool stores_offsets =
        package->package.summary.versions.ue5_at_least(
            libuasset::ue5_version::kScriptSerializationOffset);
    entry.script_serialization_end_offset = stores_offsets ? script_end : 0;
    return lu_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                 nullptr) == LU_OK;
}

PackageOwner make_package(const Bytes& struct_payload, bool swapped,
                          std::int32_t core_properties_version = GCurrentCorePropertiesVersion,
                          std::int32_t ue5_version = GUe5Version) {
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = ue5_version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (lu_package_declare_custom_version(package.get(), GCoreKey, core_properties_version,
                                          nullptr) != LU_OK) {
        return PackageOwner(nullptr, lu_package_release);
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (lu_package_add_name(package.get(), GNames[index], &added, nullptr) != LU_OK ||
            added != index) {
            return PackageOwner(nullptr, lu_package_release);
        }
    }
    if (!add_import(package.get(), N_CORE, N_PACKAGE, N_CORE, 0, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_SCRIPT_STRUCT, -1, 0U, false) ||
        !add_import(package.get(), N_CORE, N_CLASS, N_DATATABLE, 0, N_ENGINE, true)) {
        return PackageOwner(nullptr, lu_package_release);
    }
    Bytes table_payload;
    table_payload.push_back(0U);
    put_name_order(table_payload, N_NONE, swapped);
    const std::int64_t table_script_end = static_cast<std::int64_t>(table_payload.size());
    put_i32_order(table_payload, 0, swapped);
    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, N_ASSET, table_payload,
                    table_script_end, &export_index) ||
        export_index != 0U ||
        !add_export(package.get(), GImportedStructReference, N_ROW_STRUCT_ASSET, struct_payload,
                    GScriptNoneLength, &export_index) ||
        export_index != 1U) {
        return PackageOwner(nullptr, lu_package_release);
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
        CHECK(resolved.schema.nodes[1].info.property_kind == LU_SCHEMA_PROPERTY_INT32);
        CHECK(resolved.schema.nodes[1].info.name.index == static_cast<std::int32_t>(N_FIELD_A));
        CHECK(resolved.schema.nodes[2].info.property_kind == LU_SCHEMA_PROPERTY_STRUCT);
        CHECK(resolved.schema.nodes[2].info.has_object_ref == 1U);
        CHECK(resolved.schema.nodes[2].info.object_ref == GSelfStructReference);
    }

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
    PackageOwner legacy = make_package(payload, false, GLegacyCorePropertiesVersion);
    CHECK(legacy != nullptr);
    if (legacy) {
        const libuasset::StructSchemaResolution result =
            libuasset::resolve_local_script_struct_schema(legacy->package, GSelfStructReference);
        CHECK(result.status == libuasset::StructSchemaResolutionStatus::unsupported_layout);
        CHECK(result.error.category == libuasset::ErrorCategory::unsupported_operation);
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
            libuasset::resolve_local_script_struct_schema(malformed->package,
                                                          GSelfStructReference);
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

} // namespace

int main() {
    test_resolution_roundtrip(false);
    test_resolution_roundtrip(true);
    test_legacy_and_malformed();
    test_inherited_schema(false);
    test_inherited_schema(true);
    return GFailures == 0 ? 0 : 1;
}
