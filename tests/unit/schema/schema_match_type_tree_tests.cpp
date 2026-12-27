// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_match.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/class_import_fixture.h"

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

constexpr std::int32_t GUe4Version = 522;
constexpr std::int32_t GUe5Version = 1018;
constexpr std::uint32_t GSchemaFieldCount = 1U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GVariableElementSize = 0U;
constexpr std::uint32_t GEnumElementSize = 8U;
constexpr std::uint32_t GByteElementSize = 1U;
constexpr std::int32_t GEnumReferenceA = -1;
constexpr std::int32_t GStructReference = -3;
constexpr std::uint32_t GTopLevelNodeIndex = 1U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_FIELD,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_ASSET,
    N_INT_PROPERTY,
    N_UINT16_PROPERTY,
    N_UINT32_PROPERTY,
    N_BYTE_PROPERTY,
    N_STR_PROPERTY,
    N_ENUM_PROPERTY,
    N_ARRAY_PROPERTY,
    N_SET_PROPERTY,
    N_MAP_PROPERTY,
    N_OPTIONAL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_ESTATE,
    N_MYSTRUCT,
    N_GAME_A,
    N_GAME_B,
    N_SCRIPT_GAME_A,
    N_SCRIPT_GAME_B,
    N_COUNT
};

constexpr const char* GNames[N_COUNT] = {"None",
                                         "Field",
                                         "/Script/CoreUObject",
                                         "Package",
                                         "Class",
                                         "Asset",
                                         "IntProperty",
                                         "UInt16Property",
                                         "UInt32Property",
                                         "ByteProperty",
                                         "StrProperty",
                                         "EnumProperty",
                                         "ArrayProperty",
                                         "SetProperty",
                                         "MapProperty",
                                         "OptionalProperty",
                                         "StructProperty",
                                         "EState",
                                         "MyStruct",
                                         "GameA",
                                         "GameB",
                                         "/Script/GameA",
                                         "/Script/GameB"};

struct TypeTreeNode {
    std::uint32_t name = N_NONE;
    std::vector<TypeTreeNode> children;
};

TypeTreeNode leaf_node(std::uint32_t name) {
    TypeTreeNode node;
    node.name = name;
    return node;
}

TypeTreeNode parent_node(std::uint32_t name, std::vector<TypeTreeNode> children) {
    TypeTreeNode node;
    node.name = name;
    node.children = std::move(children);
    return node;
}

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

void put_field_body(Bytes& out, bool swapped, std::uint32_t field_name,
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

void append_scalar_field(Bytes& out, bool swapped, std::uint32_t type_name,
                         std::uint32_t field_name) {
    put_name_order(out, type_name, swapped);
    put_field_body(out, swapped, field_name, GIntElementSize);
}

void append_array_field(Bytes& out, bool swapped, std::uint32_t field_name,
                        std::uint32_t inner_type) {
    put_name_order(out, N_ARRAY_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GVariableElementSize);
    append_scalar_field(out, swapped, inner_type, N_FIELD);
}

void append_nested_array_field(Bytes& out, bool swapped, std::uint32_t field_name) {
    put_name_order(out, N_ARRAY_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GVariableElementSize);
    put_name_order(out, N_ARRAY_PROPERTY, swapped);
    put_field_body(out, swapped, N_FIELD, GVariableElementSize);
    append_scalar_field(out, swapped, N_INT_PROPERTY, N_FIELD);
}

void append_map_field(Bytes& out, bool swapped, std::uint32_t field_name) {
    put_name_order(out, N_MAP_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GVariableElementSize);
    append_scalar_field(out, swapped, N_STR_PROPERTY, N_FIELD);
    append_array_field(out, swapped, N_FIELD, N_INT_PROPERTY);
}

void append_byte_enum_field(Bytes& out, bool swapped, std::uint32_t field_name,
                            std::int32_t enum_reference) {
    put_name_order(out, N_BYTE_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GByteElementSize);
    put_i32_order(out, enum_reference, swapped);
}

void append_enum_field(Bytes& out, bool swapped, std::uint32_t field_name,
                       std::int32_t enum_reference, std::uint32_t underlying_type) {
    put_name_order(out, N_ENUM_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GEnumElementSize);
    put_i32_order(out, enum_reference, swapped);
    if (underlying_type == N_BYTE_PROPERTY) {
        append_byte_enum_field(out, swapped, N_FIELD, 0);
    } else {
        append_scalar_field(out, swapped, underlying_type, N_FIELD);
    }
}

void append_array_struct_field(Bytes& out, bool swapped, std::uint32_t field_name,
                               std::int32_t struct_reference) {
    put_name_order(out, N_ARRAY_PROPERTY, swapped);
    put_field_body(out, swapped, field_name, GVariableElementSize);
    put_name_order(out, N_STRUCT_PROPERTY, swapped);
    put_field_body(out, swapped, N_FIELD, GVariableElementSize);
    put_i32_order(out, struct_reference, swapped);
}

void put_type_tree(Bytes& out, bool swapped, const TypeTreeNode& node) {
    put_name_order(out, node.name, swapped);
    put_i32_order(out, static_cast<std::int32_t>(node.children.size()), swapped);
    for (const TypeTreeNode& child : node.children) {
        put_type_tree(out, swapped, child);
    }
}

void append_tag(Bytes& out, bool swapped, std::uint32_t property_name, const TypeTreeNode& tree) {
    put_name_order(out, property_name, swapped);
    put_type_tree(out, swapped, tree);
    put_i32_order(out, 0, swapped); // Size.
    out.push_back(0U);              // Flags.
}

void append_terminator(Bytes& out, bool swapped) {
    put_name_order(out, N_NONE, swapped);
}

bool add_import(uasset_package* package, std::uint32_t object_name, std::uint32_t package_name) {
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.object_name.index = static_cast<std::int32_t>(object_name);
    import.package_name.index = static_cast<std::int32_t>(package_name);
    import.has_package_name = 1U;
    std::uint32_t index = 0U;
    return uasset_package_add_import(package, &import, &index, nullptr) == UASSET_OK;
}

PackageOwner make_package(bool swapped, const Bytes& stream) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = GUe5Version;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), GNames[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (!add_import(package.get(), N_ESTATE, N_SCRIPT_GAME_A) ||
        !add_import(package.get(), N_ESTATE, N_SCRIPT_GAME_B) ||
        !add_import(package.get(), N_MYSTRUCT, N_SCRIPT_GAME_A)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package.get(), &class_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream.size());
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, stream.data(), stream.size(),
                                  &export_index, nullptr) != UASSET_OK ||
        export_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

bool run_case(const char* label, bool swapped, const Bytes& schema_wire, const Bytes& stream,
              bool expect_type_tree) {
    PackageOwner package = make_package(swapped, stream);
    CHECK(package != nullptr);
    if (!package) {
        return false;
    }
    uasset_schema_list* schema = nullptr;
    std::size_t consumed = 0U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_schema_list(package.get(), schema_wire.data(), schema_wire.size(),
                                            1U, &schema, &consumed, &error) == UASSET_OK);
    CHECK(schema != nullptr && consumed == schema_wire.size());
    if (schema == nullptr) {
        return false;
    }
    const uasset_tagged_stream_range range{0U, stream.size(), 0U, 0U};
    uasset_schema_match_report* report = nullptr;
    const uasset_status status =
        uasset_package_match_schema_properties(package.get(), schema, &range, &report, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "%s: match failed: %s\n", label, error.message);
    }
    CHECK(status == UASSET_OK && report != nullptr);
    if (report == nullptr) {
        uasset_schema_list_release(schema);
        return false;
    }
    uasset_schema_match_tag_info tag;
    std::memset(&tag, 0, sizeof(tag));
    CHECK(uasset_schema_match_report_get_tag(report, 0U, &tag, nullptr) == UASSET_OK);
    const bool has_type_tree = (tag.match_flags & UASSET_SCHEMA_MATCH_TYPE_TREE) != 0U;
    if (has_type_tree != expect_type_tree) {
        std::fprintf(stderr, "%s swapped=%d: flags=%u tree=%d expected=%d\n", label, swapped,
                     tag.match_flags, has_type_tree ? 1 : 0, expect_type_tree ? 1 : 0);
    }
    CHECK(has_type_tree == expect_type_tree);
    CHECK(tag.schema_node_index == GTopLevelNodeIndex);
    uasset_schema_match_report_release(report);
    uasset_schema_list_release(schema);
    return true;
}

enum SchemaFieldKind : std::uint32_t {
    SCHEMA_NESTED_ARRAY = 0U,
    SCHEMA_MAP = 1U,
    SCHEMA_ARRAY = 2U,
    SCHEMA_ENUM_BYTE = 3U,
    SCHEMA_ENUM_INT = 4U,
    SCHEMA_BYTE_ENUM = 5U,
    SCHEMA_ARRAY_STRUCT = 6U,
    SCHEMA_SCALAR = 7U
};

Bytes make_schema_wire(bool swapped, SchemaFieldKind field_kind) {
    Bytes wire;
    put_i32_order(wire, static_cast<std::int32_t>(GSchemaFieldCount), swapped);
    switch (field_kind) {
    case SCHEMA_NESTED_ARRAY:
        append_nested_array_field(wire, swapped, N_FIELD);
        break;
    case SCHEMA_MAP:
        append_map_field(wire, swapped, N_FIELD);
        break;
    case SCHEMA_ARRAY:
        append_array_field(wire, swapped, N_FIELD, N_INT_PROPERTY);
        break;
    case SCHEMA_ENUM_BYTE:
        append_enum_field(wire, swapped, N_FIELD, GEnumReferenceA, N_BYTE_PROPERTY);
        break;
    case SCHEMA_ENUM_INT:
        append_enum_field(wire, swapped, N_FIELD, GEnumReferenceA, N_INT_PROPERTY);
        break;
    case SCHEMA_BYTE_ENUM:
        append_byte_enum_field(wire, swapped, N_FIELD, GEnumReferenceA);
        break;
    case SCHEMA_ARRAY_STRUCT:
        append_array_struct_field(wire, swapped, N_FIELD, GStructReference);
        break;
    case SCHEMA_SCALAR:
    default:
        append_scalar_field(wire, swapped, N_INT_PROPERTY, N_FIELD);
        break;
    }
    return wire;
}

Bytes make_stream(bool swapped, const TypeTreeNode& tree) {
    Bytes stream;
    append_tag(stream, swapped, N_FIELD, tree);
    append_terminator(stream, swapped);
    return stream;
}

void test_nested_containers(bool swapped) {
    const Bytes nested_schema = make_schema_wire(swapped, SCHEMA_NESTED_ARRAY);
    run_case("nested-array-match", swapped, nested_schema,
             make_stream(swapped,
                         parent_node(N_ARRAY_PROPERTY,
                                     {parent_node(N_ARRAY_PROPERTY, {leaf_node(N_INT_PROPERTY)})})),
             true);
    run_case("nested-array-inner-mismatch", swapped, nested_schema,
             make_stream(swapped, parent_node(N_ARRAY_PROPERTY,
                                              {parent_node(N_ARRAY_PROPERTY,
                                                           {leaf_node(N_UINT16_PROPERTY)})})),
             false);

    const Bytes map_schema = make_schema_wire(swapped, SCHEMA_MAP);
    run_case("map-match", swapped, map_schema,
             make_stream(swapped,
                         parent_node(N_MAP_PROPERTY,
                                     {leaf_node(N_STR_PROPERTY),
                                      parent_node(N_ARRAY_PROPERTY, {leaf_node(N_INT_PROPERTY)})})),
             true);
    run_case("map-value-inner-mismatch", swapped, map_schema,
             make_stream(swapped, parent_node(N_MAP_PROPERTY,
                                              {leaf_node(N_STR_PROPERTY),
                                               parent_node(N_ARRAY_PROPERTY,
                                                           {leaf_node(N_UINT32_PROPERTY)})})),
             false);

    const Bytes array_schema = make_schema_wire(swapped, SCHEMA_ARRAY);
    run_case("malformed-missing-child", swapped, array_schema,
             make_stream(swapped, leaf_node(N_ARRAY_PROPERTY)), false);
}

void test_enum_identity(bool swapped) {
    const Bytes enum_schema = make_schema_wire(swapped, SCHEMA_ENUM_BYTE);
    run_case("enum-match", swapped, enum_schema,
             make_stream(swapped,
                         parent_node(N_ENUM_PROPERTY, {parent_node(N_ESTATE, {leaf_node(N_GAME_A)}),
                                                       leaf_node(N_BYTE_PROPERTY)})),
             true);
    run_case("enum-same-leaf-other-package", swapped, enum_schema,
             make_stream(swapped,
                         parent_node(N_ENUM_PROPERTY, {parent_node(N_ESTATE, {leaf_node(N_GAME_B)}),
                                                       leaf_node(N_BYTE_PROPERTY)})),
             false);

    const Bytes underlying_schema = make_schema_wire(swapped, SCHEMA_ENUM_INT);
    run_case("enum-underlying-width-mismatch", swapped, underlying_schema,
             make_stream(swapped,
                         parent_node(N_ENUM_PROPERTY, {parent_node(N_ESTATE, {leaf_node(N_GAME_A)}),
                                                       leaf_node(N_BYTE_PROPERTY)})),
             false);

    const Bytes byte_enum_schema = make_schema_wire(swapped, SCHEMA_BYTE_ENUM);
    run_case("byte-enum-match", swapped, byte_enum_schema,
             make_stream(swapped, parent_node(N_BYTE_PROPERTY,
                                              {parent_node(N_ESTATE, {leaf_node(N_GAME_A)})})),
             true);
    run_case("byte-enum-same-leaf-other-package", swapped, byte_enum_schema,
             make_stream(swapped, parent_node(N_BYTE_PROPERTY,
                                              {parent_node(N_ESTATE, {leaf_node(N_GAME_B)})})),
             false);
}

void test_nested_struct(bool swapped) {
    const Bytes schema_wire = make_schema_wire(swapped, SCHEMA_ARRAY_STRUCT);
    run_case(
        "nested-struct-match", swapped, schema_wire,
        make_stream(swapped,
                    parent_node(N_ARRAY_PROPERTY,
                                {parent_node(N_STRUCT_PROPERTY,
                                             {parent_node(N_MYSTRUCT, {leaf_node(N_GAME_A)})})})),
        true);
    run_case(
        "nested-struct-other-package", swapped, schema_wire,
        make_stream(swapped,
                    parent_node(N_ARRAY_PROPERTY,
                                {parent_node(N_STRUCT_PROPERTY,
                                             {parent_node(N_MYSTRUCT, {leaf_node(N_GAME_B)})})})),
        false);
}

} // namespace

int main() {
    test_nested_containers(false);
    test_nested_containers(true);
    test_enum_identity(false);
    test_enum_identity(true);
    test_nested_struct(false);
    test_nested_struct(true);
    return GFailures == 0 ? 0 : 1;
}
