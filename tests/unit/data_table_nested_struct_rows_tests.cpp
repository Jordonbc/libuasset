#include <libuasset/libuasset_custom_versions.h>
#include <libuasset/libuasset_data_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "c_api_internal.h"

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
constexpr std::int64_t GScriptNoneLength = 9;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GStructElementSize = 0U;
constexpr std::uint32_t GTableExportIndex = 0U;
constexpr std::uint32_t GRootStructExportIndex = 1U;
constexpr std::uint32_t GParentStructExportIndex = 1U;
constexpr std::uint32_t GChildStructExportIndex = 2U;
constexpr std::uint32_t GNestedStructExportIndex = 2U;
constexpr std::int32_t GRootStructReference = 2;
constexpr std::int32_t GParentStructReference = 2;
constexpr std::int32_t GChildStructReference = 3;
constexpr std::int32_t GNestedStructReference = 3;
constexpr std::int32_t GImportedStructReference = -2;
constexpr std::int32_t GDataTableClassReference = -3;
constexpr std::uint32_t GParentValue = 11U;
constexpr std::uint32_t GChildValue = 22U;
constexpr std::uint32_t GRowIntValue = 42U;
constexpr std::uint32_t GNestedValue = 77U;
constexpr std::uint32_t GSelfNestedValue = 9U;
constexpr std::uint32_t GRowFieldCount = 2U;
constexpr std::uint32_t GInheritedFieldCount = 2U;
constexpr std::uint32_t GSchemaIntNode = 1U;
constexpr std::uint32_t GSchemaStructNode = 2U;
constexpr std::uint32_t GNestedSchemaNode = 1U;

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
    N_UINT32_PROPERTY,
    N_STRUCT_PROPERTY,
    N_ROW1,
    N_FIELD_INT,
    N_FIELD_STRUCT,
    N_PARENT_FIELD,
    N_CHILD_FIELD,
    N_NESTED_FIELD,
    N_BASE_STRUCT,
    N_DERIVED_STRUCT,
    N_NESTED_STRUCT,
    N_COUNT
};

constexpr const char* GNames[N_COUNT] = {
    "None",           "/Script/CoreUObject", "Package",        "Class",
    "ScriptStruct",   "/Script/Engine",      "DataTable",      "MyTable",
    "MyRowStruct",    "RowStruct",           "ObjectProperty", "IntProperty",
    "UInt32Property", "StructProperty",      "Row1",           "FieldInt",
    "FieldStruct",    "ParentField",         "ChildField",     "NestedField",
    "BaseStruct",     "DerivedStruct",       "NestedStruct"};

enum class TableFieldKind {
    integer,
    struct_reference
};

struct TableFieldSpec {
    TableFieldKind kind = TableFieldKind::integer;
    std::uint32_t name = N_NONE;
    std::int32_t struct_reference = 0;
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
                              std::uint32_t element_size) {
    put_name_order(out, field_name, swapped);
    put_u32_order(out, 0U, swapped); // FlagsPrivateDummy.
    put_u32_order(out, 0U, swapped); // Metadata presence.
    put_i32_order(out, static_cast<std::int32_t>(GSchemaArrayDim), swapped);
    put_i32_order(out, static_cast<std::int32_t>(element_size), swapped);
    put_u64_order(out, 0U, swapped);      // PropertyFlags.
    put_u16_order(out, 0U, swapped);      // DefaultRepIndex.
    put_name_order(out, N_NONE, swapped); // RepNotifyFunc.
    out.push_back(0U);                    // BlueprintReplicationCondition.
}

Bytes make_struct_payload_with_fields(bool swapped, std::int32_t super_struct,
                                      const std::vector<TableFieldSpec>& fields) {
    Bytes out;
    out.push_back(0U); // Root class-control byte.
    put_name_order(out, N_NONE, swapped);
    put_i32_order(out, 0, swapped);            // Lazy GUID marker: false.
    put_i32_order(out, super_struct, swapped); // SuperStruct.
    put_i32_order(out, 0, swapped);            // Children count.
    put_i32_order(out, static_cast<std::int32_t>(fields.size()), swapped);
    for (const TableFieldSpec& field : fields) {
        if (field.kind == TableFieldKind::integer) {
            put_name_order(out, N_INT_PROPERTY, swapped);
            append_schema_field_body(out, swapped, field.name, GIntElementSize);
        } else {
            put_name_order(out, N_STRUCT_PROPERTY, swapped);
            append_schema_field_body(out, swapped, field.name, GStructElementSize);
            put_i32_order(out, field.struct_reference, swapped);
        }
    }
    put_i32_order(out, 0, swapped); // Script bytecode buffer size.
    put_i32_order(out, 0, swapped); // Serialized script size.
    put_i32_order(out, 0, swapped); // StructFlags.
    return out;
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
                    std::uint32_t value) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_u32_order(out, value, swapped);
}

void append_tag_object(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t type,
                       std::int32_t reference) {
    append_tag_leaf(out, swapped, name, type, GIntElementSize);
    put_i32_order(out, reference, swapped);
}

void append_tag_struct(Bytes& out, bool swapped, std::uint32_t name, std::uint32_t struct_name,
                       const Bytes& value) {
    put_name_order(out, name, swapped);
    put_name_order(out, N_STRUCT_PROPERTY, swapped);
    put_i32_order(out, 1, swapped); // One struct type child.
    put_name_order(out, struct_name, swapped);
    put_i32_order(out, 1, swapped); // One owner path child.
    put_name_order(out, N_PACKAGE, swapped);
    put_i32_order(out, 0, swapped); // Owner inner count.
    put_i32_order(out, static_cast<std::int32_t>(value.size()), swapped);
    out.push_back(0U); // Flags.
    out.insert(out.end(), value.begin(), value.end());
}

void append_terminator(Bytes& out, bool swapped) {
    put_name_order(out, N_NONE, swapped);
}

Bytes make_nested_stream(bool swapped, std::uint32_t type_name, std::uint32_t value) {
    Bytes stream;
    append_tag_int(stream, swapped, N_NESTED_FIELD, type_name, value);
    append_terminator(stream, swapped);
    return stream;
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
    entry.script_serialization_end_offset = script_end;
    return lu_package_add_export(package, &entry, payload.data(), payload.size(), out_index,
                                 nullptr) == LU_OK;
}

PackageOwner make_package(const Bytes& row_stream, const std::vector<Bytes>& struct_payloads,
                          const std::vector<std::uint32_t>& struct_names, bool swapped,
                          std::int32_t row_struct_reference) {
    if (struct_payloads.size() != struct_names.size() || struct_payloads.empty()) {
        return PackageOwner(nullptr, lu_package_release);
    }
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (lu_package_declare_custom_version(package.get(), GCoreKey, GCurrentCorePropertiesVersion,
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
    table_payload.push_back(0U); // Root class-control byte.
    append_tag_object(table_payload, swapped, N_ROW_STRUCT, N_OBJECT_PROPERTY,
                      row_struct_reference);
    append_terminator(table_payload, swapped);
    const std::int64_t table_script_end = static_cast<std::int64_t>(table_payload.size());
    put_i32_order(table_payload, 0, swapped); // Lazy GUID marker: false.
    put_i32_order(table_payload, 1, swapped); // NumRows.
    put_name_order(table_payload, N_ROW1, swapped);
    table_payload.insert(table_payload.end(), row_stream.begin(), row_stream.end());

    std::uint32_t export_index = 0U;
    if (!add_export(package.get(), GDataTableClassReference, N_DATA_TABLE_ASSET, table_payload,
                    table_script_end, &export_index) ||
        export_index != GTableExportIndex) {
        return PackageOwner(nullptr, lu_package_release);
    }
    for (std::size_t index = 0U; index < struct_payloads.size(); ++index) {
        if (!add_export(package.get(), GImportedStructReference, struct_names[index],
                        struct_payloads[index], GScriptNoneLength, &export_index)) {
            return PackageOwner(nullptr, lu_package_release);
        }
    }
    return package;
}

bool decode_resolved_row(const lu_package* package, lu_data_table_row_values** out_values,
                         lu_error* error) {
    lu_data_table_rows* rows = nullptr;
    lu_error rows_error;
    std::memset(&rows_error, 0, sizeof(rows_error));
    const lu_status rows_status =
        lu_package_decode_data_table_rows(package, GTableExportIndex, &rows, &rows_error);
    if (rows_status != LU_OK) {
        return false;
    }
    const lu_status value_status = lu_package_decode_data_table_row_values_resolved(
        package, rows, 0U, out_values, error);
    lu_data_table_rows_release(rows);
    return value_status == LU_OK;
}

void test_inherited_row_decode(bool swapped) {
    std::vector<TableFieldSpec> parent_fields;
    parent_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_PARENT_FIELD, 0});
    std::vector<TableFieldSpec> child_fields;
    child_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_CHILD_FIELD, 0});
    const Bytes parent_payload = make_struct_payload_with_fields(swapped, 0, parent_fields);
    const Bytes child_payload =
        make_struct_payload_with_fields(swapped, GParentStructReference, child_fields);
    const std::vector<Bytes> payloads{parent_payload, child_payload};
    const std::vector<std::uint32_t> names{N_BASE_STRUCT, N_DERIVED_STRUCT};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_PARENT_FIELD, N_INT_PROPERTY, GParentValue);
    append_tag_int(row_stream, swapped, N_CHILD_FIELD, N_INT_PROPERTY, GChildValue);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GChildStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* values = nullptr;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(decode_resolved_row(package.get(), &values, &error));
    CHECK(values != nullptr && lu_data_table_row_values_count(values) == GInheritedFieldCount);
    if (values != nullptr) {
        for (std::uint32_t index = 0U; index < GInheritedFieldCount; ++index) {
            std::uint32_t schema_node = 0U;
            std::uint32_t tag_ordinal = 0U;
            lu_property_value* value = nullptr;
            CHECK(lu_data_table_row_values_get(values, index, &schema_node, &tag_ordinal, &value,
                                               nullptr) == LU_OK);
            CHECK(schema_node == index + 1U);
            CHECK(tag_ordinal == index);
            if (value != nullptr) {
                lu_value_node_info node;
                std::memset(&node, 0, sizeof(node));
                CHECK(lu_property_value_get_node(value, 0U, &node, nullptr) == LU_OK);
                const std::uint32_t expected_value =
                    index == 0U ? GParentValue : GChildValue;
                CHECK(node.kind == LU_VALUE_INT32 && node.numeric.value.u32 == expected_value);
                lu_property_value_release(value);
            }
        }
        lu_data_table_row_values_release(values);
    }
}

void test_nested_struct_row_decode(bool swapped) {
    std::vector<TableFieldSpec> root_fields;
    root_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_FIELD_INT, 0});
    root_fields.push_back(TableFieldSpec{TableFieldKind::struct_reference, N_FIELD_STRUCT,
                                         GNestedStructReference});
    std::vector<TableFieldSpec> nested_fields;
    nested_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_NESTED_FIELD, 0});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};

    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    const Bytes nested_stream = make_nested_stream(swapped, N_INT_PROPERTY, GNestedValue);
    append_tag_struct(row_stream, swapped, N_FIELD_STRUCT, N_NESTED_STRUCT, nested_stream);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GRootStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* values = nullptr;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(decode_resolved_row(package.get(), &values, &error));
    CHECK(values != nullptr && lu_data_table_row_values_count(values) == GRowFieldCount);
    if (values != nullptr) {
        std::uint32_t schema_node = 0U;
        std::uint32_t tag_ordinal = 0U;
        lu_property_value* value = nullptr;
        CHECK(lu_data_table_row_values_get(values, 1U, &schema_node, &tag_ordinal, &value,
                                           nullptr) == LU_OK);
        CHECK(schema_node == GSchemaStructNode && tag_ordinal == 1U);
        if (value != nullptr) {
            lu_value_node_info struct_node;
            std::memset(&struct_node, 0, sizeof(struct_node));
            CHECK(lu_property_value_get_node(value, 0U, &struct_node, nullptr) == LU_OK);
            CHECK(struct_node.kind == LU_VALUE_STRUCT);
            lu_value_node_info nested_node;
            std::memset(&nested_node, 0, sizeof(nested_node));
            CHECK(lu_property_value_get_node(value, struct_node.first_child, &nested_node,
                                             nullptr) == LU_OK);
            CHECK(nested_node.kind == LU_VALUE_INT32 &&
                  nested_node.numeric.value.u32 == GNestedValue);
            lu_property_value_release(value);
        }
        lu_data_table_row_values_release(values);
    }
}

void test_nested_struct_mismatch(bool swapped) {
    std::vector<TableFieldSpec> root_fields;
    root_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_FIELD_INT, 0});
    root_fields.push_back(TableFieldSpec{TableFieldKind::struct_reference, N_FIELD_STRUCT,
                                         GNestedStructReference});
    std::vector<TableFieldSpec> nested_fields;
    nested_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_NESTED_FIELD, 0});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    const Bytes nested_stream = make_nested_stream(swapped, N_UINT32_PROPERTY, GNestedValue);
    append_tag_struct(row_stream, swapped, N_FIELD_STRUCT, N_NESTED_STRUCT, nested_stream);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GRootStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* sentinel =
        reinterpret_cast<lu_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    lu_data_table_row_values* output = sentinel;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(!decode_resolved_row(package.get(), &output, &error));
    CHECK(output == sentinel && error.code == LU_ERROR_SCHEMA_UNRESOLVED);
}

void test_nested_struct_malformed(bool swapped) {
    std::vector<TableFieldSpec> root_fields;
    root_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_FIELD_INT, 0});
    root_fields.push_back(TableFieldSpec{TableFieldKind::struct_reference, N_FIELD_STRUCT,
                                         GNestedStructReference});
    std::vector<TableFieldSpec> nested_fields;
    nested_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_NESTED_FIELD, 0});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const Bytes nested_payload = make_struct_payload_with_fields(swapped, 0, nested_fields);
    const std::vector<Bytes> payloads{root_payload, nested_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET, N_NESTED_STRUCT};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    Bytes malformed_nested;
    append_tag_int(malformed_nested, swapped, N_NESTED_FIELD, N_INT_PROPERTY, GNestedValue);
    append_tag_struct(row_stream, swapped, N_FIELD_STRUCT, N_NESTED_STRUCT, malformed_nested);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GRootStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* sentinel =
        reinterpret_cast<lu_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    lu_data_table_row_values* output = sentinel;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(!decode_resolved_row(package.get(), &output, &error));
    CHECK(output == sentinel &&
          (error.code == LU_ERROR_MALFORMED_PROPERTY ||
           error.code == LU_ERROR_MALFORMED_STRUCTURE));
}

void test_self_referential_nested_decode(bool swapped) {
    std::vector<TableFieldSpec> root_fields;
    root_fields.push_back(TableFieldSpec{TableFieldKind::integer, N_FIELD_INT, 0});
    root_fields.push_back(TableFieldSpec{TableFieldKind::struct_reference, N_FIELD_STRUCT,
                                         GRootStructReference});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const std::vector<Bytes> payloads{root_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    Bytes nested_stream;
    append_tag_int(nested_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GSelfNestedValue);
    append_terminator(nested_stream, swapped);
    append_tag_struct(row_stream, swapped, N_FIELD_STRUCT, N_ROW_STRUCT_ASSET, nested_stream);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GRootStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* values = nullptr;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(decode_resolved_row(package.get(), &values, &error));
    CHECK(values != nullptr && lu_data_table_row_values_count(values) == GRowFieldCount);
    if (values != nullptr) {
        lu_data_table_row_values_release(values);
    }
}

void test_nested_imported_reference_failure(bool swapped) {
    std::vector<TableFieldSpec> root_fields;
    root_fields.push_back(TableFieldSpec{TableFieldKind::struct_reference, N_FIELD_STRUCT,
                                         GImportedStructReference});
    const Bytes root_payload = make_struct_payload_with_fields(swapped, 0, root_fields);
    const std::vector<Bytes> payloads{root_payload};
    const std::vector<std::uint32_t> names{N_ROW_STRUCT_ASSET};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_FIELD_INT, N_INT_PROPERTY, GRowIntValue);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GRootStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* sentinel =
        reinterpret_cast<lu_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    lu_data_table_row_values* output = sentinel;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(!decode_resolved_row(package.get(), &output, &error));
    CHECK(output == sentinel && error.code == LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::strstr(error.message, "Nested StructProperty") != nullptr);
}

void test_inheritance_cycle_failure(bool swapped) {
    std::vector<TableFieldSpec> fields;
    fields.push_back(TableFieldSpec{TableFieldKind::integer, N_PARENT_FIELD, 0});
    const Bytes first_payload =
        make_struct_payload_with_fields(swapped, GChildStructReference, fields);
    const Bytes second_payload =
        make_struct_payload_with_fields(swapped, GParentStructReference, fields);
    const std::vector<Bytes> payloads{first_payload, second_payload};
    const std::vector<std::uint32_t> names{N_BASE_STRUCT, N_DERIVED_STRUCT};
    Bytes row_stream;
    append_tag_int(row_stream, swapped, N_PARENT_FIELD, N_INT_PROPERTY, GParentValue);
    append_terminator(row_stream, swapped);
    PackageOwner package = make_package(row_stream, payloads, names, swapped,
                                        GParentStructReference);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_data_table_row_values* sentinel =
        reinterpret_cast<lu_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    lu_data_table_row_values* output = sentinel;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(!decode_resolved_row(package.get(), &output, &error));
    CHECK(output == sentinel && error.code == LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::strstr(error.message, "cycle") != nullptr);
}

} // namespace

int main() {
    test_inherited_row_decode(false);
    test_inherited_row_decode(true);
    test_nested_struct_row_decode(false);
    test_nested_struct_row_decode(true);
    test_nested_struct_mismatch(false);
    test_nested_struct_mismatch(true);
    test_nested_struct_malformed(false);
    test_nested_struct_malformed(true);
    test_self_referential_nested_decode(false);
    test_self_referential_nested_decode(true);
    test_nested_imported_reference_failure(false);
    test_nested_imported_reference_failure(true);
    test_inheritance_cycle_failure(false);
    test_inheritance_cycle_failure(true);
    return GFailures == 0 ? 0 : 1;
}
