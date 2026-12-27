// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "schema/external_schema_context.h"
#include "schema/struct_schema_resolution.h"
#include "support/schema/external_schema_fixture.h"

namespace {

using external_schema_fixture::add_core_imports;
using external_schema_fixture::add_datatable_imports;
using external_schema_fixture::add_export;
using external_schema_fixture::add_import;
using external_schema_fixture::add_imported_object;
using external_schema_fixture::add_struct_export;
using external_schema_fixture::append_tag_int;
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
using external_schema_fixture::make_datatable_payload;
using external_schema_fixture::make_struct_payload;
using external_schema_fixture::NameMap;
using external_schema_fixture::PackageOwner;

using libuasset::external_schema_detail::ContextSchemaEnvironment;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

std::int32_t first_int_value(const uasset_data_table_row_values* values) {
    std::uint32_t schema_node = 0U;
    std::uint32_t ordinal = 0U;
    uasset_property_value* value = nullptr;
    CHECK(uasset_data_table_row_values_get(values, 0U, &schema_node, &ordinal, &value, nullptr) ==
          UASSET_OK);
    if (value == nullptr) {
        return 0;
    }
    uasset_value_node_info node;
    std::memset(&node, 0, sizeof(node));
    CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
    CHECK(node.kind == UASSET_VALUE_INT32);
    const std::int32_t result = node.numeric.value.i32;
    uasset_property_value_release(value);
    return result;
}

PackageOwner make_table_importing_row(bool swapped, NameMap& names, const std::string& field_name,
                                      std::uint32_t field_value, std::int32_t& out_row_ref,
                                      std::uint32_t& out_table_export) {
    PackageOwner table = create_package(GPayloadNames, swapped, names);
    if (!table) {
        return table;
    }
    if (!add_datatable_imports(table.get(), names)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (!add_imported_object(table.get(), names, "/Game/External", "SharedStruct", out_row_ref)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), names, field_name),
                   ensure_name(table.get(), names, "IntProperty"), field_value);
    append_terminator(row, swapped, ensure_name(table.get(), names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), names, out_row_ref, row);
    if (!add_export(table.get(), names, GDataTableClassRef, "TableAsset", payload.bytes,
                    payload.script_end, &out_table_export)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return table;
}

void test_registered_package_mutation_invalidates_cache(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));

    NameMap table_names;
    std::int32_t row_ref = 0;
    std::uint32_t table_export = 0U;
    PackageOwner table =
        make_table_importing_row(swapped, table_names, "ValueField", 42U, row_ref, table_export);
    CHECK(table != nullptr && table_export == 0U);
    if (!table) {
        return;
    }

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);

    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && error.no_output == 1U &&
          std::strstr(error.message, "not found") != nullptr);
    CHECK(owner.context->cache.size() == 1U);

    std::uint32_t external_export = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &external_export));
    CHECK(external_export == 0U);
    output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        CHECK(first_int_value(output) == 42);
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);

    const Bytes replacement =
        make_struct_payload(swapped, external.get(), external_names, 0,
                            {FieldSpec{"ParentField", "IntProperty", 0, false}});
    CHECK(!replacement.empty());
    CHECK(uasset_package_set_export_payload(external.get(), external_export, replacement.data(),
                                            replacement.size(), 0, GScriptNoneLength,
                                            &error) == UASSET_OK);
    output = sentinel;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(output == sentinel && error.no_output == 1U);
    CHECK(owner.context->cache.size() == 1U);

    const Bytes restored = make_struct_payload(swapped, external.get(), external_names, 0,
                                               {FieldSpec{"ValueField", "IntProperty", 0, false}});
    CHECK(!restored.empty());
    CHECK(uasset_package_set_export_payload(external.get(), external_export, restored.data(),
                                            restored.size(), 0, GScriptNoneLength,
                                            &error) == UASSET_OK);
    output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        CHECK(first_int_value(output) == 42);
        uasset_data_table_row_values_release(output);
    }
    CHECK(owner.context->cache.size() == 1U);
}

void test_explicit_package_name_local_export_outer_chain(bool swapped) {
    NameMap names;
    PackageOwner table = create_package(GPayloadNames, swapped, names);
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    CHECK(add_datatable_imports(table.get(), names));
    CHECK(add_import(table.get(), names, "/Script/CoreUObject", "Class", "Nested", 2,
                     std::string("/Game/External")));
    const std::int32_t row_ref = -4;
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), names, "ValueField"),
                   ensure_name(table.get(), names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), names, row_ref, row);
    std::uint32_t table_export = 0U;
    CHECK(add_export(table.get(), names, GDataTableClassRef, "TableAsset", payload.bytes,
                     payload.script_end, &table_export));
    CHECK(table_export == 0U);

    const Bytes container_payload{0U};
    std::uint32_t container_export = 0U;
    CHECK(add_export(table.get(), names, GScriptStructImportRef, "ContainerObj", container_payload,
                     1, &container_export, 1));
    CHECK(container_export == 1U);
    std::uint32_t schema_export = 0U;
    CHECK(add_struct_export(table.get(), names, swapped, "Nested", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &schema_export, 2));
    CHECK(schema_export == 2U);

    const libuasset::ValueResult<std::string> path =
        libuasset::resolve_object_path(table->package, row_ref, "/Game/Hint");
    CHECK(path.has_value());
    if (path) {
        CHECK(*path == "/Game/External.TableAsset:ContainerObj:Nested");
    }

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/External", table.get(),
                                                     &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        CHECK(first_int_value(output) == 42);
        uasset_data_table_row_values_release(output);
    }
}

void test_cross_package_case_insensitive_path_and_name(bool swapped) {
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
    std::int32_t row_ref = 0;
    CHECK(add_imported_object(table.get(), table_names, "/game/external", "sharedstruct", row_ref));
    Bytes row;
    append_tag_int(row, swapped, ensure_name(table.get(), table_names, "valuefield"),
                   ensure_name(table.get(), table_names, "IntProperty"), 42U);
    append_terminator(row, swapped, ensure_name(table.get(), table_names, "None"));
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), table_names, row_ref, row);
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
    CHECK(uasset_external_schema_context_add_package(owner.context, "/GAME/EXTERNAL",
                                                     external.get(), &error) == UASSET_OK);
    uasset_data_table_row_values* output = nullptr;
    CHECK(decode_datatable_row(table.get(), owner.context, false, &output, &error) == UASSET_OK);
    CHECK(output != nullptr && uasset_data_table_row_values_count(output) == 1U);
    if (output != nullptr) {
        CHECK(first_int_value(output) == 42);
        uasset_data_table_row_values_release(output);
    }
}

void test_cross_package_duplicate_field_identity_status(bool swapped) {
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

    NameMap child_names;
    PackageOwner child = create_package(GPayloadNames, swapped, child_names);
    CHECK(child != nullptr);
    if (!child) {
        return;
    }
    CHECK(add_core_imports(child.get(), child_names));
    std::int32_t parent_ref = 0;
    CHECK(
        add_imported_object(child.get(), child_names, "/Game/Parent", "ParentStruct", parent_ref));
    std::uint32_t child_export = 0U;
    CHECK(add_struct_export(child.get(), child_names, swapped, "ChildStruct", parent_ref,
                            {FieldSpec{"valuefield", "IntProperty", 0, false}}, &child_export));
    CHECK(child_export == 0U);

    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, &owner.context, &error) == UASSET_OK);
    if (!owner.context) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Parent", parent.get(),
                                                     &error) == UASSET_OK);
    const ContextSchemaEnvironment environment(*owner.context);
    const libuasset::StructSchemaResolution resolution = libuasset::resolve_script_struct_schema(
        child->package, static_cast<std::int32_t>(child_export + 1U), &environment);
    CHECK(resolution.status == libuasset::StructSchemaResolutionStatus::duplicate_field_identity);
    CHECK(resolution.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(resolution.schema.nodes.empty());
    CHECK(std::strstr(resolution.error.message.c_str(), "duplicate") != nullptr);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_registered_package_mutation_invalidates_cache(swapped);
        test_explicit_package_name_local_export_outer_chain(swapped);
        test_cross_package_case_insensitive_path_and_name(swapped);
        test_cross_package_duplicate_field_identity_status(swapped);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.external_schema_regression\n");
        return 0;
    }
    std::fprintf(stderr, "%d external schema regression check(s) failed\n", GFailures);
    return 1;
}
