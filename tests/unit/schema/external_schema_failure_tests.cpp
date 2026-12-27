// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/external_schema_fixture.h"

namespace {

using external_schema_fixture::add_core_imports;
using external_schema_fixture::add_datatable_imports;
using external_schema_fixture::add_export;
using external_schema_fixture::add_import;
using external_schema_fixture::add_imported_object;
using external_schema_fixture::add_struct_export;
using external_schema_fixture::Bytes;
using external_schema_fixture::ContextOwner;
using external_schema_fixture::create_package;
using external_schema_fixture::DataTablePayload;
using external_schema_fixture::decode_datatable_row;
using external_schema_fixture::FieldSpec;
using external_schema_fixture::GDataTableClassRef;
using external_schema_fixture::GExternalNames;
using external_schema_fixture::GPayloadNames;
using external_schema_fixture::GScriptNoneLength;
using external_schema_fixture::GScriptStructImportRef;
using external_schema_fixture::make_datatable_payload;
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

PackageOwner make_table_importing(bool swapped, const std::string& package_path,
                                  const std::string& object_name) {
    NameMap names;
    PackageOwner table = create_package(GPayloadNames, swapped, names);
    if (!table) {
        return table;
    }
    if (!add_datatable_imports(table.get(), names)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::int32_t row_struct_ref = 0;
    if (!add_imported_object(table.get(), names, package_path, object_name, row_struct_ref)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const Bytes row = make_terminator_stream(swapped, table.get(), names);
    const DataTablePayload payload =
        make_datatable_payload(swapped, table.get(), names, row_struct_ref, row);
    std::uint32_t export_index = 0U;
    if (!add_export(table.get(), names, GDataTableClassRef, "TableAsset", payload.bytes,
                    payload.script_end, &export_index) ||
        export_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return table;
}

bool create_context(const uasset_external_schema_context_limits* limits, ContextOwner& owner) {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    return uasset_external_schema_context_create(limits, &owner.context, &error) == UASSET_OK &&
           owner.context != nullptr;
}

void expect_failure_token(const PackageOwner& table, uasset_external_schema_context* context,
                          uasset_status expected, const char* token) {
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* output = sentinel;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    const uasset_status actual = decode_datatable_row(table.get(), context, false, &output, &error);
    CHECK(actual == expected);
    CHECK(output == sentinel && error.code == expected && error.no_output == 1U);
    CHECK(error.section[0] != '\0');
    if (token != nullptr) {
        CHECK(std::strstr(error.message, token) != nullptr);
    }
}

void test_missing_package_export_and_ambiguous(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));
    std::uint32_t export_index = 0U;
    CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &export_index));
    CHECK(export_index == 0U);
    CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                            {FieldSpec{"ValueField", "IntProperty", 0, false}}, &export_index));
    CHECK(export_index == 1U);

    ContextOwner empty_context;
    CHECK(create_context(nullptr, empty_context));
    PackageOwner missing_package_table =
        make_table_importing(swapped, "/Game/External", "SharedStruct");
    CHECK(missing_package_table != nullptr);
    if (missing_package_table) {
        uasset_data_table_row_values* sentinel =
            reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
        uasset_data_table_row_values* output = sentinel;
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(decode_datatable_row(missing_package_table.get(), empty_context.context, false,
                                   &output, &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
        CHECK(output == sentinel && error.no_output == 1U);
        CHECK(std::strstr(error.message, "not registered") != nullptr);
        CHECK(std::strstr(error.path, "/Game/External") != nullptr);
        CHECK(error.section[0] != '\0');
    }

    ContextOwner context;
    CHECK(create_context(nullptr, context));
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_add_package(context.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);

    PackageOwner missing_export_table =
        make_table_importing(swapped, "/Game/External", "MissingStruct");
    CHECK(missing_export_table != nullptr);
    if (missing_export_table) {
        uasset_data_table_row_values* sentinel =
            reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
        uasset_data_table_row_values* output = sentinel;
        CHECK(decode_datatable_row(missing_export_table.get(), context.context, false, &output,
                                   &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
        CHECK(output == sentinel && std::strstr(error.message, "not found") != nullptr);
        CHECK(std::strstr(error.path, "MissingStruct") != nullptr);
    }

    PackageOwner ambiguous_table = make_table_importing(swapped, "/Game/External", "SharedStruct");
    CHECK(ambiguous_table != nullptr);
    if (ambiguous_table) {
        expect_failure_token(ambiguous_table, context.context, UASSET_ERROR_SCHEMA_UNRESOLVED,
                             "matches 2");
    }
}

void test_import_chain_failures(bool swapped) {
    struct Case {
        std::int32_t outer_index;
        const char* token;
    };
    const Case cases[] = {{99, "Import chain"}, {-4, "cycle"}};
    for (const Case& test_case : cases) {
        NameMap names;
        PackageOwner table = create_package(GPayloadNames, swapped, names);
        CHECK(table != nullptr);
        if (!table) {
            continue;
        }
        CHECK(add_datatable_imports(table.get(), names));
        CHECK(add_import(table.get(), names, "/Script/CoreUObject", "Class", "ChainStruct",
                         test_case.outer_index, std::nullopt));
        const Bytes row = make_terminator_stream(swapped, table.get(), names);
        const DataTablePayload payload =
            make_datatable_payload(swapped, table.get(), names, 2, row);
        std::uint32_t export_index = 0U;
        CHECK(add_export(table.get(), names, GDataTableClassRef, "TableAsset", payload.bytes,
                         payload.script_end, &export_index));
        CHECK(export_index == 0U);
        CHECK(add_struct_export(table.get(), names, swapped, "RootStruct", -4,
                                {FieldSpec{"ChildField", "IntProperty", 0, false}}, &export_index));
        CHECK(export_index == 1U);
        ContextOwner context;
        CHECK(create_context(nullptr, context));
        expect_failure_token(table, context.context, UASSET_ERROR_SCHEMA_UNRESOLVED,
                             test_case.token);
    }
}

void test_cross_package_inheritance_cycle(bool swapped) {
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
    CHECK(add_struct_export(package_a.get(), a_names, swapped, "AStruct", b_ref,
                            {FieldSpec{"ChildField", "IntProperty", 0, false}}, &export_index));
    CHECK(export_index == 0U);
    CHECK(add_struct_export(package_b.get(), b_names, swapped, "BStruct", a_ref,
                            {FieldSpec{"ChildField", "IntProperty", 0, false}}, &export_index));
    CHECK(export_index == 0U);

    PackageOwner table = make_table_importing(swapped, "/Game/A", "AStruct");
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    ContextOwner context;
    CHECK(create_context(nullptr, context));
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_add_package(context.context, "/Game/A", package_a.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.context, "/Game/B", package_b.get(),
                                                     &error) == UASSET_OK);
    expect_failure_token(table, context.context, UASSET_ERROR_SCHEMA_UNRESOLVED, "cycle");
}

void test_budgets(bool swapped) {
    {
        NameMap parent_names;
        PackageOwner parent = create_package(GExternalNames, swapped, parent_names);
        CHECK(parent != nullptr);
        if (parent) {
            CHECK(add_core_imports(parent.get(), parent_names));
            std::uint32_t parent_export = 0U;
            CHECK(add_struct_export(parent.get(), parent_names, swapped, "ParentStruct", 0,
                                    {FieldSpec{"ParentField", "IntProperty", 0, false}},
                                    &parent_export));
            NameMap payload_names;
            PackageOwner table = create_package(GPayloadNames, swapped, payload_names);
            CHECK(table != nullptr);
            if (table) {
                CHECK(add_datatable_imports(table.get(), payload_names));
                std::int32_t parent_ref = 0;
                CHECK(add_imported_object(table.get(), payload_names, "/Game/Parent",
                                          "ParentStruct", parent_ref));
                const Bytes row = make_terminator_stream(swapped, table.get(), payload_names);
                const DataTablePayload payload =
                    make_datatable_payload(swapped, table.get(), payload_names, 2, row);
                std::uint32_t table_export = 0U;
                CHECK(add_export(table.get(), payload_names, GDataTableClassRef, "TableAsset",
                                 payload.bytes, payload.script_end, &table_export));
                std::uint32_t child_export = 0U;
                CHECK(add_struct_export(
                    table.get(), payload_names, swapped, "ChildStruct", parent_ref,
                    {FieldSpec{"ChildField", "IntProperty", 0, false}}, &child_export));
                uasset_external_schema_context_limits limits;
                std::memset(&limits, 0, sizeof(limits));
                limits.struct_size = sizeof(limits);
                limits.max_inheritance_depth = 1U;
                ContextOwner context;
                CHECK(create_context(&limits, context));
                uasset_error error;
                std::memset(&error, 0, sizeof(error));
                CHECK(uasset_external_schema_context_add_package(
                          context.context, "/Game/Parent", parent.get(), &error) == UASSET_OK);
                uasset_data_table_row_values* sentinel =
                    reinterpret_cast<uasset_data_table_row_values*>(
                        static_cast<std::uintptr_t>(1U));
                uasset_data_table_row_values* output = sentinel;
                CHECK(decode_datatable_row(table.get(), context.context, false, &output, &error) ==
                      UASSET_ERROR_SCHEMA_UNRESOLVED);
                CHECK(output == sentinel && std::strcmp(error.limit, "1") == 0);
                CHECK(std::strstr(error.message, "depth") != nullptr);
            }
        }
    }
    {
        NameMap leaf_names;
        PackageOwner leaf = create_package(GExternalNames, swapped, leaf_names);
        NameMap mid_names;
        PackageOwner mid = create_package(GExternalNames, swapped, mid_names);
        NameMap outer_names;
        PackageOwner outer = create_package(GExternalNames, swapped, outer_names);
        CHECK(leaf != nullptr && mid != nullptr && outer != nullptr);
        if (leaf && mid && outer) {
            CHECK(add_core_imports(leaf.get(), leaf_names));
            CHECK(add_core_imports(mid.get(), mid_names));
            CHECK(add_core_imports(outer.get(), outer_names));
            std::int32_t leaf_ref = 0;
            std::int32_t mid_ref = 0;
            CHECK(add_imported_object(mid.get(), mid_names, "/Game/Leaf", "LeafStruct", leaf_ref));
            CHECK(add_imported_object(outer.get(), outer_names, "/Game/Mid", "MidStruct", mid_ref));
            std::uint32_t export_index = 0U;
            CHECK(add_struct_export(leaf.get(), leaf_names, swapped, "LeafStruct", 0,
                                    {FieldSpec{"LeafField", "IntProperty", 0, false}},
                                    &export_index));
            CHECK(add_struct_export(mid.get(), mid_names, swapped, "MidStruct", 0,
                                    {FieldSpec{"MidField", "StructProperty", leaf_ref, true}},
                                    &export_index));
            CHECK(add_struct_export(outer.get(), outer_names, swapped, "OuterStruct", 0,
                                    {FieldSpec{"OuterField", "StructProperty", mid_ref, true}},
                                    &export_index));
            PackageOwner table = make_table_importing(swapped, "/Game/Outer", "OuterStruct");
            CHECK(table != nullptr);
            if (table) {
                uasset_external_schema_context_limits limits;
                std::memset(&limits, 0, sizeof(limits));
                limits.struct_size = sizeof(limits);
                limits.max_nesting_depth = 1U;
                ContextOwner context;
                CHECK(create_context(&limits, context));
                uasset_error error;
                std::memset(&error, 0, sizeof(error));
                CHECK(uasset_external_schema_context_add_package(context.context, "/Game/Leaf",
                                                                 leaf.get(), &error) == UASSET_OK);
                CHECK(uasset_external_schema_context_add_package(context.context, "/Game/Mid",
                                                                 mid.get(), &error) == UASSET_OK);
                CHECK(uasset_external_schema_context_add_package(context.context, "/Game/Outer",
                                                                 outer.get(), &error) == UASSET_OK);
                uasset_data_table_row_values* sentinel =
                    reinterpret_cast<uasset_data_table_row_values*>(
                        static_cast<std::uintptr_t>(1U));
                uasset_data_table_row_values* output = sentinel;
                CHECK(decode_datatable_row(table.get(), context.context, false, &output, &error) ==
                      UASSET_ERROR_SCHEMA_UNRESOLVED);
                CHECK(output == sentinel && std::strcmp(error.limit, "1") == 0);
                CHECK(std::strstr(error.message, "nesting depth") != nullptr);
            }
        }
    }
    {
        NameMap external_names;
        PackageOwner external = create_package(GExternalNames, swapped, external_names);
        CHECK(external != nullptr);
        if (external) {
            CHECK(add_core_imports(external.get(), external_names));
            std::uint32_t export_index = 0U;
            CHECK(add_struct_export(external.get(), external_names, swapped, "SharedStruct", 0,
                                    {FieldSpec{"ValueField", "IntProperty", 0, false}},
                                    &export_index));
            PackageOwner table = make_table_importing(swapped, "/Game/External", "SharedStruct");
            CHECK(table != nullptr);
            if (table) {
                uasset_external_schema_context_limits limits;
                std::memset(&limits, 0, sizeof(limits));
                limits.struct_size = sizeof(limits);
                limits.max_schema_nodes = 1U;
                ContextOwner context;
                CHECK(create_context(&limits, context));
                uasset_error error;
                std::memset(&error, 0, sizeof(error));
                CHECK(uasset_external_schema_context_add_package(
                          context.context, "/Game/External", external.get(), &error) == UASSET_OK);
                uasset_data_table_row_values* sentinel =
                    reinterpret_cast<uasset_data_table_row_values*>(
                        static_cast<std::uintptr_t>(1U));
                uasset_data_table_row_values* output = sentinel;
                CHECK(decode_datatable_row(table.get(), context.context, false, &output, &error) ==
                      UASSET_ERROR_SCHEMA_UNRESOLVED);
                CHECK(output == sentinel && std::strcmp(error.limit, "1") == 0);
                CHECK(std::strstr(error.message, "node count") != nullptr);
                CHECK(std::strstr(error.path, "/Game/External") != nullptr);
            }
        }
    }
}

void test_malformed_external_schema(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(GExternalNames, swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    CHECK(add_core_imports(external.get(), external_names));
    const Bytes broken(9U, 0U);
    std::uint32_t export_index = 0U;
    CHECK(add_export(external.get(), external_names, GScriptStructImportRef, "BrokenStruct", broken,
                     GScriptNoneLength, &export_index));
    CHECK(export_index == 0U);

    PackageOwner table = make_table_importing(swapped, "/Game/External", "BrokenStruct");
    CHECK(table != nullptr);
    if (!table) {
        return;
    }
    ContextOwner context;
    CHECK(create_context(nullptr, context));
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_add_package(context.context, "/Game/External",
                                                     external.get(), &error) == UASSET_OK);
    uasset_data_table_row_values* sentinel =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    uasset_data_table_row_values* output = sentinel;
    const uasset_status status =
        decode_datatable_row(table.get(), context.context, false, &output, &error);
    CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY || status == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(output == sentinel && error.code == status && error.no_output == 1U);
}

} // namespace

int main() {
    test_missing_package_export_and_ambiguous(false);
    test_missing_package_export_and_ambiguous(true);
    test_import_chain_failures(false);
    test_import_chain_failures(true);
    test_cross_package_inheritance_cycle(false);
    test_cross_package_inheritance_cycle(true);
    test_budgets(false);
    test_budgets(true);
    test_malformed_external_schema(false);
    test_malformed_external_schema(true);
    return GFailures == 0 ? 0 : 1;
}
