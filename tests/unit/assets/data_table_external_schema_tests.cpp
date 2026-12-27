// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "schema/external_schema_context.h"
#include "support/schema/external_schema_fixture.h"

namespace {

using external_schema_fixture::add_core_imports;
using external_schema_fixture::add_datatable_imports;
using external_schema_fixture::add_export;
using external_schema_fixture::add_import;
using external_schema_fixture::add_imported_object;
using external_schema_fixture::add_struct_export;
using external_schema_fixture::append_tag_int;
using external_schema_fixture::append_tag_struct;
using external_schema_fixture::append_terminator;
using external_schema_fixture::Bytes;
using external_schema_fixture::ContextOwner;
using external_schema_fixture::create_package;
using external_schema_fixture::DataTablePayload;
using external_schema_fixture::decode_datatable_row;
using external_schema_fixture::ensure_name;
using external_schema_fixture::FieldSpec;
using external_schema_fixture::GDataTableClassRef;
using external_schema_fixture::GExternalNames;
using external_schema_fixture::GPayloadNames;
using external_schema_fixture::GScriptNoneLength;
using external_schema_fixture::GScriptStructImportRef;
using external_schema_fixture::GUe4Version;
using external_schema_fixture::GUe5Version;
using external_schema_fixture::make_datatable_payload;
using external_schema_fixture::make_struct_payload;
using external_schema_fixture::make_terminator_stream;
using external_schema_fixture::NameMap;
using external_schema_fixture::PackageOwner;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void check_int_value(const uasset_data_table_row_values* values, std::uint32_t index,
                     std::uint32_t schema_node, std::uint32_t expected) {
    std::uint32_t out_schema = 0U;
    std::uint32_t out_ordinal = 0U;
    uasset_property_value* value = nullptr;
    CHECK(uasset_data_table_row_values_get(values, index, &out_schema, &out_ordinal, &value,
                                           nullptr) == UASSET_OK);
    CHECK(out_schema == schema_node && out_ordinal == index);
    if (value != nullptr) {
        uasset_value_node_info node;
        std::memset(&node, 0, sizeof(node));
        CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
        CHECK(node.kind == UASSET_VALUE_INT32 && node.numeric.value.u32 == expected);
        uasset_property_value_release(value);
    }
}

void test_imported_row_struct(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));
    std::uint32_t external_export = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &external_export));
    CHECK(external_export == 0U);

    NameMap payload_names;
    PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), payload_names));
    std::int32_t row_struct_ref = 0;
    CHECK(add_imported_object(table.get(), payload_names, "/Game/External", "SharedStruct",
                              row_struct_ref));
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), payload_names, "ValueField"),
                   ensure_name(table.get(), payload_names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), payload_names, "None"));
    const DataTablePayload table_payload =
        make_datatable_payload(swapped, table.get(), payload_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                     table_payload.bytes, table_payload.script_end, &table_export));
    CHECK(table_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    CHECK(owner.context != nullptr);
    if (!owner.context) {
        return;
    }

    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && error.code == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::strstr(error.path, "/Game/External") != nullptr);
    CHECK(owner.context->cache.size() == 1U);

    output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && owner.context->cache.size() == 1U);

    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);
    CHECK(owner.context->cache.empty());

    output = nullptr;
    const uasset_status success_status =
        decode_datatable_row(table.get(), owner.context, false, &output, &error);
    CHECK(success_status == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 42U);
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);

    output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);

    CHECK(uasset_external_schema_context_remove_package(owner.context, "/game/external", &error) ==
          UASSET_OK);
    CHECK(owner.context->cache.empty());
    output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && std::strstr(error.message, "not registered") != nullptr);
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);
    output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        uasset_data_table_row_values_release(output);
    }

    output = sentinel;
    CHECK(decode_datatable_row(table.get(), nullptr, true, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && std::strstr(error.message, "imported") != nullptr);
    output = sentinel;
    CHECK(decode_datatable_row(table.get(), nullptr, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && std::strstr(error.message, "imported") != nullptr);
}

void test_imported_superstruct_chain(bool swapped) {
    NameMap parent_names;
    PackageOwner parent = create_package(GExternalNames, swapped, parent_names);
    CHECK(parent != nullptr);
    if (!parent) {
        return;
    }
    CHECK(add_core_imports(parent.get(), parent_names));
    std::uint32_t parent_export = 0U;
    CHECK(add_struct_export(parent.get(), parent_names, swapped, "ParentStruct", 0,
                            {FieldSpec{"ParentField", "IntProperty", 0, false}}, &parent_export));
    CHECK(parent_export == 0U);

    NameMap payload_names;
    PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), payload_names));
    std::int32_t parent_ref = 0;
    CHECK(add_imported_object(table.get(), payload_names, "/Game/Parent", "ParentStruct",
                              parent_ref));
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), payload_names, "ParentField"),
                   ensure_name(table.get(), payload_names, "IntProperty"), 11U);
    append_tag_int(row, swapped, ensure_name(table.get(), payload_names, "ChildField"),
                   ensure_name(table.get(), payload_names, "IntProperty"), 22U);
    append_terminator(row, swapped, ensure_name(table.get(), payload_names, "None"));

    const std::int32_t child_struct_reference = 2;
    const DataTablePayload table_payload =
        make_datatable_payload(swapped, table.get(), payload_names, child_struct_reference, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                     table_payload.bytes, table_payload.script_end, &table_export));
    CHECK(table_export == 0U);
    std::uint32_t child_export = 0U;
    CHECK(add_struct_export(table.get(), payload_names, swapped, "ChildStruct", parent_ref,
                            {FieldSpec{"ChildField", "IntProperty", 0, false}}, &child_export));
    CHECK(child_export == 1U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Parent", parent.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 2U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 11U);
        check_int_value(output, 1U, 2U, 22U);
        uasset_data_table_row_values_release(output);
    }

    CHECK(uasset_external_schema_context_clear(owner.context, &error) == UASSET_OK);
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && std::strstr(error.message, "not registered") != nullptr);
}

void test_nested_imported_struct_and_dependency(bool swapped) {
    NameMap leaf_names;
    PackageOwner leaf = create_package(GExternalNames, swapped, leaf_names);
    CHECK(leaf != nullptr);
    if (!leaf) {
        return;
    }
    CHECK(add_core_imports(leaf.get(), leaf_names));
    std::uint32_t leaf_export = 0U;
    CHECK(add_struct_export(leaf.get(), leaf_names, swapped, "LeafStruct", 0,
                            {FieldSpec{"LeafField", "IntProperty", 0, false}}, &leaf_export));
    CHECK(leaf_export == 0U);

    NameMap outer_names;
    PackageOwner outer = create_package(GExternalNames, swapped, outer_names);
    CHECK(outer != nullptr);
    if (!outer) {
        return;
    }
    CHECK(add_core_imports(outer.get(), outer_names));
    std::int32_t leaf_ref = 0;
    CHECK(add_imported_object(outer.get(), outer_names, "/Game/Leaf", "LeafStruct", leaf_ref));
    std::uint32_t outer_export = 0U;
    CHECK(add_struct_export(outer.get(), outer_names, swapped, "OuterStruct", 0,
                            {FieldSpec{"OuterField", "StructProperty", leaf_ref, true}},
                            &outer_export));
    CHECK(outer_export == 0U);

    NameMap payload_names;
    PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), payload_names));
    std::int32_t row_struct_ref = 0;
    CHECK(add_imported_object(table.get(), payload_names, "/Game/Outer", "OuterStruct",
                              row_struct_ref));
    Bytes nested;
    append_tag_int(nested, swapped, ensure_name(table.get(), payload_names, "LeafField"),
                   ensure_name(table.get(), payload_names, "IntProperty"), 77U);
    append_terminator(nested, swapped, ensure_name(table.get(), payload_names, "None"));
    Bytes row;
    append_tag_struct(row, swapped, ensure_name(table.get(), payload_names, "OuterField"),
                      ensure_name(table.get(), payload_names, "StructProperty"),
                      ensure_name(table.get(), payload_names, "LeafStruct"),
                      ensure_name(table.get(), payload_names, "Leaf"), nested);
    append_terminator(row, swapped, ensure_name(table.get(), payload_names, "None"));
    const DataTablePayload table_payload =
        make_datatable_payload(swapped, table.get(), payload_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                     table_payload.bytes, table_payload.script_end, &table_export));
    CHECK(table_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Leaf", leaf.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Outer", outer.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    const uasset_status nested_status =
        decode_datatable_row(table.get(), owner.context, false, &output, &error);
    CHECK(nested_status == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        std::uint32_t schema_node = 0U;
        std::uint32_t ordinal = 0U;
        uasset_property_value* value = nullptr;
        CHECK(uasset_data_table_row_values_get(output, 0U, &schema_node, &ordinal, &value,
                                               nullptr) == UASSET_OK);
        CHECK(schema_node == 1U && ordinal == 0U);
        if (value != nullptr) {
            uasset_value_node_info struct_node;
            std::memset(&struct_node, 0, sizeof(struct_node));
            CHECK(uasset_property_value_get_node(value, 0U, &struct_node, nullptr) == UASSET_OK);
            CHECK(struct_node.kind == UASSET_VALUE_STRUCT);
            uasset_value_node_info nested_node;
            std::memset(&nested_node, 0, sizeof(nested_node));
            CHECK(uasset_property_value_get_node(value, struct_node.first_child, &nested_node,
                                                 nullptr) == UASSET_OK);
            CHECK(nested_node.kind == UASSET_VALUE_INT32 && nested_node.numeric.value.u32 == 77U);
            uasset_property_value_release(value);
        }
        uasset_data_table_row_values_release(output);
    }
}

void test_nested_cycle_across_packages(bool swapped) {
    NameMap a_names;
    PackageOwner package_a = create_package(GExternalNames, swapped, a_names);
    NameMap b_names;
    PackageOwner package_b = create_package(GExternalNames, swapped, b_names);
    CHECK(package_a != nullptr && package_b != nullptr);
    if (!package_a || !package_b) {
        return;
    }
    CHECK(add_core_imports(package_a.get(), a_names));
    CHECK(add_core_imports(package_b.get(), b_names));
    std::int32_t b_ref = 0;
    std::int32_t a_ref = 0;
    CHECK(add_imported_object(package_a.get(), a_names, "/Game/B", "BStruct", b_ref));
    CHECK(add_imported_object(package_b.get(), b_names, "/Game/A", "AStruct", a_ref));
    std::uint32_t export_index = 0U;
    CHECK(add_struct_export(package_a.get(), a_names, swapped, "AStruct", 0,
                            {FieldSpec{"AField", "StructProperty", b_ref, true}}, &export_index));
    CHECK(export_index == 0U);
    CHECK(add_struct_export(package_b.get(), b_names, swapped, "BStruct", 0,
                            {FieldSpec{"BField", "StructProperty", a_ref, true}}, &export_index));
    CHECK(export_index == 0U);

    NameMap payload_names;
    PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), payload_names));
    std::int32_t row_struct_ref = 0;
    CHECK(add_imported_object(table.get(), payload_names, "/Game/A", "AStruct", row_struct_ref));
    const Bytes row = make_terminator_stream(swapped, table.get(), payload_names);
    const DataTablePayload table_payload =
        make_datatable_payload(swapped, table.get(), payload_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                     table_payload.bytes, table_payload.script_end, &table_export));
    CHECK(table_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/A", package_a.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/B", package_b.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 0U);
    if (output != nullptr) {
        uasset_data_table_row_values_release(output);
    }
}

void test_local_root_nested_external(bool swapped) {
    NameMap leaf_names;
    PackageOwner leaf = create_package(GExternalNames, swapped, leaf_names);
    CHECK(leaf != nullptr);
    if (!leaf) {
        return;
    }
    CHECK(add_core_imports(leaf.get(), leaf_names));
    std::uint32_t leaf_export = 0U;
    CHECK(add_struct_export(leaf.get(), leaf_names, swapped, "LeafStruct", 0,
                            {FieldSpec{"LeafField", "IntProperty", 0, false}}, &leaf_export));
    CHECK(leaf_export == 0U);

    NameMap payload_names;
    PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), payload_names));
    std::int32_t leaf_ref = 0;
    CHECK(add_imported_object(table.get(), payload_names, "/Game/Leaf", "LeafStruct", leaf_ref));
    Bytes nested;
    append_tag_int(nested, swapped, ensure_name(table.get(), payload_names, "LeafField"),
                   ensure_name(table.get(), payload_names, "IntProperty"), 88U);
    append_terminator(nested, swapped, ensure_name(table.get(), payload_names, "None"));
    Bytes row;
    append_tag_struct(row, swapped, ensure_name(table.get(), payload_names, "OuterField"),
                      ensure_name(table.get(), payload_names, "StructProperty"),
                      ensure_name(table.get(), payload_names, "LeafStruct"),
                      ensure_name(table.get(), payload_names, "Leaf"), nested);
    append_terminator(row, swapped, ensure_name(table.get(), payload_names, "None"));
    const DataTablePayload table_payload =
        make_datatable_payload(swapped, table.get(), payload_names, 2, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                     table_payload.bytes, table_payload.script_end, &table_export));
    CHECK(table_export == 0U);
    std::uint32_t root_export = 0U;
    CHECK(add_struct_export(table.get(), payload_names, swapped, "RootStruct", 0,
                            {FieldSpec{"OuterField", "StructProperty", leaf_ref, true}},
                            &root_export));
    CHECK(root_export == 1U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Leaf", leaf.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        uasset_data_table_row_values_release(output);
    }
}

void test_explicit_package_outer_chain(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));
    std::uint32_t outer_export = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "OuterObj", 0,
                            {FieldSpec{"OuterField", "IntProperty", 0, false}}, &outer_export));
    CHECK(outer_export == 0U);
    std::uint32_t schema_export = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "Asset", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &schema_export, 1));
    CHECK(schema_export == 1U);

    NameMap table_names;
    PackageOwner table = create_package(GPayloadNames, swapped, table_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), table_names));
    CHECK(add_import(table.get(), table_names, "/Script/CoreUObject", "Package", "/Game/Ignored", 0,
                     std::nullopt));
    CHECK(add_import(table.get(), table_names, "/Script/CoreUObject", "Class", "OuterObj", -4,
                     std::nullopt));
    CHECK(add_import(table.get(), table_names, "/Script/CoreUObject", "Class", "Asset", -5,
                     std::string("/Game/External")));
    const std::int32_t row_struct_ref = -6;
    const libuasset::ValueResult<std::string> resolved_path =
        libuasset::resolve_object_path(table->package, row_struct_ref, {});
    CHECK(resolved_path.has_value());
    if (resolved_path) {
        CHECK(*resolved_path == "/Game/External.OuterObj:Asset");
    }

    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), table_names, "ValueField"),
                   ensure_name(table.get(), table_names, "IntProperty"), 55U);
    append_terminator(row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), table_names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 55U);
        uasset_data_table_row_values_release(output);
    }
}

void test_import_local_export_outer_chain(bool swapped) {
    NameMap table_names;
    PackageOwner table = create_package(GPayloadNames, swapped, table_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    table->package.summary.package_name = libuasset::FString::from_ascii("/Game/Local");
    CHECK(add_datatable_imports(table.get(), table_names));
    CHECK(add_import(table.get(), table_names, "/Script/CoreUObject", "Class", "RootStruct", 1,
                     std::nullopt));
    const std::int32_t row_struct_ref = -4;
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), table_names, "ValueField"),
                   ensure_name(table.get(), table_names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), table_names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);
    std::uint32_t schema_export = 0U;
    CHECK(add_struct_export(table.get(), table_names, swapped, "RootStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &schema_export, 1));
    CHECK(schema_export == 1U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Local", table.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 42U);
        uasset_data_table_row_values_release(output);
    }
}

void test_root_package_mutation_invalidates_cache(bool swapped) {
    NameMap table_names;
    PackageOwner table = create_package(GPayloadNames, swapped, table_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), table_names));
    const std::int32_t row_struct_ref = 2;
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), table_names, "ValueField"),
                   ensure_name(table.get(), table_names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), table_names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);
    std::uint32_t schema_export = 0U;
    CHECK(add_struct_export(table.get(), table_names, swapped, "RootStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &schema_export));
    CHECK(schema_export == 1U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 42U);
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);

    Bytes replacement_schema = make_struct_payload(
        swapped, table.get(), table_names, 0, {FieldSpec{"ParentField", "IntProperty", 0, false}});
    CHECK(!replacement_schema.empty());
    const libuasset::Status schema_status = table->package.set_export_payload(
        1U, std::span<const std::uint8_t>(replacement_schema.data(), replacement_schema.size()), 0,
        GScriptNoneLength);
    CHECK(schema_status.has_value());
    Bytes replacement_row;
    append_tag_int(replacement_row, swapped, ensure_name(table.get(), table_names, "ParentField"),
                   ensure_name(table.get(), table_names, "IntProperty"), 77U);
    append_terminator(replacement_row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload replacement_payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, replacement_row);
    const libuasset::Status table_status = table->package.set_export_payload(
        0U,
        std::span<const std::uint8_t>(replacement_payload.bytes.data(),
                                      replacement_payload.bytes.size()),
        0, replacement_payload.script_end);
    CHECK(table_status.has_value());

    output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 77U);
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);
}

void test_cross_package_field_name_case_match(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));
    std::uint32_t external_export = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &external_export));
    CHECK(external_export == 0U);

    NameMap table_names;
    PackageOwner table = create_package(GPayloadNames, swapped, table_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), table_names));
    std::int32_t row_struct_ref = 0;
    CHECK(add_imported_object(table.get(), table_names, "/Game/External", "SharedStruct",
                              row_struct_ref));
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), table_names, "valuefield"),
                   ensure_name(table.get(), table_names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), table_names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        check_int_value(output, 0U, 1U, 42U);
        uasset_data_table_row_values_release(output);
    }
}

void test_cross_package_duplicate_field_identity_case_variant(bool swapped) {
    NameMap parent_names;
    PackageOwner parent = create_package(GExternalNames, swapped, parent_names);
    CHECK(parent != nullptr);
    if (!parent) {
        return;
    }
    CHECK(add_core_imports(parent.get(), parent_names));
    std::uint32_t parent_export = 0U;
    CHECK(add_struct_export(parent.get(), parent_names, swapped, "ParentStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &parent_export));
    CHECK(parent_export == 0U);

    NameMap table_names;
    PackageOwner table = create_package(GPayloadNames, swapped, table_names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), table_names));
    std::int32_t parent_ref = 0;
    CHECK(
        add_imported_object(table.get(), table_names, "/Game/Parent", "ParentStruct", parent_ref));
    const std::int32_t row_struct_ref = 2;
    const Bytes row = make_terminator_stream(swapped, table.get(), table_names);
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_struct_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), table_names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);
    std::uint32_t child_export = 0U;
    CHECK(add_struct_export(table.get(), table_names, swapped, "RootStruct", parent_ref,
                            {FieldSpec{"valuefield", "IntProperty", 0, false}}, &child_export));
    CHECK(child_export == 1U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Parent", parent.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && std::strstr(error.message, "duplicate") != nullptr);
}

} // namespace

int main() {
    test_imported_row_struct(false);
    test_imported_row_struct(true);
    test_imported_superstruct_chain(false);
    test_imported_superstruct_chain(true);
    test_nested_imported_struct_and_dependency(false);
    test_nested_imported_struct_and_dependency(true);
    test_local_root_nested_external(false);
    test_local_root_nested_external(true);
    test_nested_cycle_across_packages(false);
    test_nested_cycle_across_packages(true);
    test_explicit_package_outer_chain(false);
    test_explicit_package_outer_chain(true);
    test_import_local_export_outer_chain(false);
    test_import_local_export_outer_chain(true);
    test_root_package_mutation_invalidates_cache(false);
    test_root_package_mutation_invalidates_cache(true);
    test_cross_package_field_name_case_match(false);
    test_cross_package_field_name_case_match(true);
    test_cross_package_duplicate_field_identity_case_variant(false);
    test_cross_package_duplicate_field_identity_case_variant(true);
    return GFailures == 0 ? 0 : 1;
}
