#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/custom_versions.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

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
constexpr std::int64_t GScriptNoneLength = 9;
constexpr std::uint32_t GSchemaFieldCount = 2U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GArrayElementSize = 0U;
constexpr std::uint32_t GSchemaIntNode = 1U;
constexpr std::uint32_t GSchemaArrayNode = 2U;
constexpr std::uint32_t GRowFieldCount = 2U;
constexpr std::uint32_t GArrayElementCount = 2U;
constexpr std::int32_t GRowIntValue = 42;
constexpr std::int32_t GArrayFirstValue = 7;
constexpr std::int32_t GArraySecondValue = 9;
constexpr std::int32_t GStructExportReference = 2;
constexpr std::uint8_t GTagFlagHasArrayIndex = 0x01U;
constexpr std::int32_t GOutOfRangeArrayIndex = 1;
constexpr std::int32_t GImportedStructReference = -2;
constexpr std::int32_t GDataTableClassReference = -3;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_SCRIPT_STRUCT,
    N_ENGINE,
    N_DATATABLE,
    N_DATA_TABLE_ASSET,
    N_ROW_STRUCT_ASSET,
    N_ROW_STRUCT,
    N_OBJECT_PROPERTY,
    N_INT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_ROW1,
    N_FIELD_INT,
    N_FIELD_ARRAY,
    N_INNER_INT,
    N_UINT16_PROPERTY,
    N_FIELD_EXTRA,
    N_COUNT
};

constexpr const char* GNames[N_COUNT] = {"None",           "/Script/CoreUObject",
                                         "Package",        "Class",
                                         "ScriptStruct",   "/Script/Engine",
                                         "DataTable",      "MyTable",
                                         "MyRowStruct",    "RowStruct",
                                         "ObjectProperty", "IntProperty",
                                         "ArrayProperty",  "Row1",
                                         "FieldInt",       "FieldArray",
                                         "InnerInt",       "UInt16Property",
                                         "FieldExtra"};

enum FixtureMode {
    FIXTURE_VALID = 0,
    FIXTURE_NO_ROW_STRUCT_PROPERTY = 1,
    FIXTURE_NULL_ROW_STRUCT = 2,
    FIXTURE_IMPORTED_ROW_STRUCT = 3,
    FIXTURE_NON_STRUCT_ROW_STRUCT = 4,
    FIXTURE_INHERITED_ROW_STRUCT = 5
};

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

void append_tag_leaf(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                     std::uint32_t value_size) {
    put_name_order(out, name, swapped);
    put_name_order(out, type, swapped);
    put_i32_order(out, 0, swapped); // Modern inner count.
    put_i32_order(out, static_cast<std::int32_t>(value_size), swapped);
    out.push_back(0U); // Flags.
}

void append_tag_int(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                    std::int32_t value) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_i32_order(out, value, swapped);
}

void append_tag_object(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                       std::int32_t reference) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_i32_order(out, reference, swapped);
}

void append_tag_int_array(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t array_type,
                          std::uint32_t child_type, std::int32_t first, std::int32_t second) {
    const std::uint32_t value_size = (GArrayElementCount + 1U) * GIntElementSize;
    put_name_order(out, name, swapped);
    put_name_order(out, array_type, swapped);
    put_i32_order(out, 1, swapped); // One child type.
    put_name_order(out, child_type, swapped);
    put_i32_order(out, 0, swapped); // Child inner count.
    put_i32_order(out, static_cast<std::int32_t>(value_size), swapped);
    out.push_back(0U); // Flags.
    put_i32_order(out, static_cast<std::int32_t>(GArrayElementCount), swapped);
    put_i32_order(out, first, swapped);
    put_i32_order(out, second, swapped);
}

Bytes make_struct_payload(bool swapped, std::int32_t super_struct = 0) {
    Bytes out;
    out.push_back(0U); // Root class-control byte.
    put_name_order(out, N_NONE, swapped);
    put_i32_order(out, 0, swapped);            // Lazy GUID marker: false.
    put_i32_order(out, super_struct, swapped); // SuperStruct.
    put_i32_order(out, 0, swapped);            // Children count.
    put_i32_order(out, static_cast<std::int32_t>(GSchemaFieldCount), swapped);
    put_name_order(out, N_INT_PROPERTY, swapped);
    append_schema_field_body(out, swapped, N_FIELD_INT, GSchemaArrayDim, GIntElementSize);
    put_name_order(out, N_ARRAY_PROPERTY, swapped);
    append_schema_field_body(out, swapped, N_FIELD_ARRAY, GSchemaArrayDim, GArrayElementSize);
    put_name_order(out, N_INT_PROPERTY, swapped);
    append_schema_field_body(out, swapped, N_INNER_INT, GSchemaArrayDim, GIntElementSize);
    put_i32_order(out, 0, swapped); // Script bytecode buffer size.
    put_i32_order(out, 0, swapped); // Serialized script size.
    put_i32_order(out, 0, swapped); // StructFlags.
    return out;
}

Bytes make_valid_row_stream(bool swapped) {
    Bytes stream;
    append_tag_int(stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    append_tag_int_array(stream, swapped, N_FIELD_ARRAY, N_ARRAY_PROPERTY, N_INT_PROPERTY,
                         GArrayFirstValue, GArraySecondValue);
    put_name_order(stream, N_NONE, swapped);
    return stream;
}

Bytes make_mismatched_row_stream(bool swapped) {
    Bytes stream;
    append_tag_int(stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    append_tag_int_array(stream, swapped, N_FIELD_ARRAY, N_ARRAY_PROPERTY, N_UINT16_PROPERTY,
                         GArrayFirstValue, GArraySecondValue);
    put_name_order(stream, N_NONE, swapped);
    return stream;
}

Bytes make_array_index_mismatch_row_stream(bool swapped) {
    Bytes stream;
    put_name_order(stream, N_FIELD_INT, swapped);
    put_name_order(stream, N_INT_PROPERTY, swapped);
    put_i32_order(stream, 0, swapped); // Modern inner count.
    put_i32_order(stream, static_cast<std::int32_t>(GIntElementSize), swapped);
    stream.push_back(GTagFlagHasArrayIndex);
    put_i32_order(stream, GOutOfRangeArrayIndex, swapped); // Outside ArrayDim=1.
    put_i32_order(stream, GRowIntValue, swapped);
    put_name_order(stream, N_NONE, swapped);
    return stream;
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
    entry.script_serialization_end_offset = script_end;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                 nullptr) == UASSET_OK;
}

std::int32_t row_struct_reference(FixtureMode mode) {
    switch (mode) {
    case FIXTURE_VALID:
        return GStructExportReference;
    case FIXTURE_NULL_ROW_STRUCT:
        return 0;
    case FIXTURE_IMPORTED_ROW_STRUCT:
        return GImportedStructReference;
    case FIXTURE_NON_STRUCT_ROW_STRUCT:
        return 1;
    case FIXTURE_INHERITED_ROW_STRUCT:
        return GStructExportReference;
    case FIXTURE_NO_ROW_STRUCT_PROPERTY:
    default:
        return 0;
    }
}

PackageOwner make_package(const Bytes& row_stream, FixtureMode mode, bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (uasset_package_declare_custom_version(package.get(), GCoreKey, GCurrentCorePropertiesVersion,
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

    Bytes table_tags;
    if (mode != FIXTURE_NO_ROW_STRUCT_PROPERTY) {
        append_tag_object(table_tags, swapped, N_ROW_STRUCT, N_OBJECT_PROPERTY,
                          row_struct_reference(mode));
    }
    Bytes table_payload;
    table_payload.push_back(0U); // Root class-control byte.
    table_payload.insert(table_payload.end(), table_tags.begin(), table_tags.end());
    put_name_order(table_payload, N_NONE, swapped);
    const std::int64_t table_script_end = static_cast<std::int64_t>(table_payload.size());
    put_i32_order(table_payload, 0, swapped); // Lazy GUID marker: false.
    put_i32_order(table_payload, 1, swapped); // NumRows.
    put_name_order(table_payload, N_ROW1, swapped);
    table_payload.insert(table_payload.end(), row_stream.begin(), row_stream.end());

    const std::int32_t super_struct = mode == FIXTURE_INHERITED_ROW_STRUCT ? 1 : 0;
    const Bytes struct_payload = make_struct_payload(swapped, super_struct);
    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, N_DATA_TABLE_ASSET, table_payload,
                    table_script_end, &export_index) ||
        export_index != 0U ||
        !add_export(package.get(), GImportedStructReference, N_ROW_STRUCT_ASSET, struct_payload,
                    GScriptNoneLength, &export_index) ||
        export_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void test_auto_row_decode(bool swapped) {
    const Bytes row_stream = make_valid_row_stream(swapped);
    PackageOwner package = make_package(row_stream, FIXTURE_VALID, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, &error) == UASSET_OK);
    CHECK(rows != nullptr && uasset_data_table_rows_count(rows) == 1U);
    if (rows == nullptr) {
        return;
    }
    uasset_data_table_row_values* values = nullptr;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &values,
                                                           &error) == UASSET_OK);
    CHECK(values != nullptr && uasset_data_table_row_values_count(values) == GRowFieldCount);
    if (values != nullptr) {
        std::uint32_t schema_node = 0U;
        std::uint32_t tag_ordinal = 0U;
        uasset_property_value* value = nullptr;
        CHECK(uasset_data_table_row_values_get(values, 0U, &schema_node, &tag_ordinal, &value,
                                           nullptr) == UASSET_OK);
        CHECK(value != nullptr && schema_node == GSchemaIntNode && tag_ordinal == 0U);
        if (value != nullptr) {
            uasset_value_node_info node;
            std::memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == GRowIntValue &&
                  node.property_name.index == static_cast<std::int32_t>(N_FIELD_INT));
            uasset_property_value_release(value);
        }
        schema_node = 0U;
        tag_ordinal = 0U;
        value = nullptr;
        CHECK(uasset_data_table_row_values_get(values, 1U, &schema_node, &tag_ordinal, &value,
                                           nullptr) == UASSET_OK);
        CHECK(value != nullptr && schema_node == GSchemaArrayNode && tag_ordinal == 1U);
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == GArrayElementCount);
            uasset_value_node_info first;
            std::memset(&first, 0, sizeof(first));
            CHECK(uasset_property_value_get_node(value, root.first_child, &first, nullptr) == UASSET_OK);
            CHECK(first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == GArrayFirstValue);
            uasset_value_node_info second;
            std::memset(&second, 0, sizeof(second));
            CHECK(uasset_property_value_get_node(value, first.next_sibling, &second, nullptr) == UASSET_OK);
            CHECK(second.kind == UASSET_VALUE_INT32 && second.numeric.value.i32 == GArraySecondValue);
            uasset_property_value_release(value);
        }
        uasset_data_table_row_values_release(values);
    }
    CHECK(uasset_package_decode_data_table_row_values_resolved(nullptr, rows, 0U, &values, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* unchanged = sentinel;
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 1U, &unchanged,
                                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel);
    uasset_data_table_rows_release(rows);
}

void test_row_struct_failures(bool swapped) {
    const Bytes row_stream = make_valid_row_stream(swapped);
    const FixtureMode modes[] = {FIXTURE_NO_ROW_STRUCT_PROPERTY, FIXTURE_NULL_ROW_STRUCT,
                                 FIXTURE_IMPORTED_ROW_STRUCT, FIXTURE_NON_STRUCT_ROW_STRUCT};
    for (std::size_t index = 0U; index < sizeof(modes) / sizeof(modes[0]); ++index) {
        PackageOwner package = make_package(row_stream, modes[index], swapped);
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        uasset_data_table_rows* rows = nullptr;
        CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
        CHECK(rows != nullptr);
        if (rows == nullptr) {
            continue;
        }
        uasset_data_table_row_values* sentinel =
            reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
        uasset_data_table_row_values* unchanged = sentinel;
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_decode_data_table_row_values_resolved(
                  package.get(), rows, 0U, &unchanged, &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
        CHECK(unchanged == sentinel && error.code == UASSET_ERROR_SCHEMA_UNRESOLVED);
        uasset_data_table_rows_release(rows);
    }
}

void test_mismatched_schema(bool swapped) {
    const Bytes row_stream = make_mismatched_row_stream(swapped);
    PackageOwner package = make_package(row_stream, FIXTURE_VALID, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr);
    if (rows == nullptr) {
        return;
    }
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* unchanged = sentinel;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &unchanged,
                                                           &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_SCHEMA_UNRESOLVED);
    uasset_data_table_rows_release(rows);
}

void test_array_index_mismatch(bool swapped) {
    const Bytes row_stream = make_array_index_mismatch_row_stream(swapped);
    PackageOwner package = make_package(row_stream, FIXTURE_VALID, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr);
    if (rows == nullptr) {
        return;
    }
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* unchanged = sentinel;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &unchanged,
                                                           &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::strcmp(error.category, "malformed-property") == 0);
    CHECK(std::strcmp(error.section, "schema-match") == 0);
    CHECK(std::strcmp(error.path, "property.array_index") == 0);
    CHECK(std::strcmp(error.limit, "schema.array_dim[1]") == 0);
    uasset_data_table_rows_release(rows);
}

void test_inherited_row_struct(bool swapped) {
    const Bytes row_stream = make_valid_row_stream(swapped);
    PackageOwner package = make_package(row_stream, FIXTURE_INHERITED_ROW_STRUCT, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr);
    if (rows == nullptr) {
        return;
    }
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* unchanged = sentinel;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &unchanged,
                                                           &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          std::strstr(error.message, "SuperStruct") != nullptr);
    uasset_data_table_rows_release(rows);
}

void test_malformed_stream_bounds(bool swapped) {
    const Bytes row_stream = make_valid_row_stream(swapped);
    PackageOwner package = make_package(row_stream, FIXTURE_VALID, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr);
    if (rows == nullptr) {
        return;
    }
    const Bytes short_payload{0U};
    CHECK(uasset_package_set_export_payload(package.get(), 0U, short_payload.data(),
                                        short_payload.size(), 0, 0, nullptr) == UASSET_OK);
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* unchanged = sentinel;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &unchanged,
                                                           &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_data_table_rows_release(rows);
}

} // namespace

int main() {
    test_auto_row_decode(false);
    test_auto_row_decode(true);
    test_row_struct_failures(false);
    test_row_struct_failures(true);
    test_mismatched_schema(false);
    test_mismatched_schema(true);
    test_array_index_mismatch(false);
    test_array_index_mismatch(true);
    test_inherited_row_struct(false);
    test_inherited_row_struct(true);
    test_malformed_stream_bounds(false);
    test_malformed_stream_bounds(true);
    return GFailures == 0 ? 0 : 1;
}
