#include <libuasset/libuasset_class_resolution.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "c_api_internal.h"
#include "support/class_resolution_fixture.h"

namespace {

using class_res_fixture::Bytes;
using class_res_fixture::ContextOwner;
using class_res_fixture::create_package;
using class_res_fixture::FieldSpec;
using class_res_fixture::NameMap;
using class_res_fixture::PackageOwner;
using class_res_fixture::add_class_export;
using class_res_fixture::add_object_import;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

struct SchemaOwner {
    lu_resolved_class_schema* schema = nullptr;
    ~SchemaOwner() {
        lu_resolved_class_schema_release(schema);
    }
};

std::string get_string(lu_status (*getter)(const lu_resolved_class_schema*, uint32_t, lu_string*,
                                           lu_error*),
                       const lu_resolved_class_schema* schema, uint32_t field) {
    lu_string text{};
    lu_error error{};
    if (getter(schema, field, &text, &error) != LU_OK) {
        return {};
    }
    std::string result(text.data == nullptr ? "" : text.data, text.length);
    lu_string_release(&text);
    return result;
}

std::string get_schema_string(lu_status (*getter)(const lu_resolved_class_schema*, uint32_t,
                                                  lu_string*, lu_error*),
                              const lu_resolved_class_schema* schema, uint32_t node) {
    return get_string(getter, schema, node);
}

void test_local_inheritance(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t base_index = 0U;
    std::uint32_t derived_index = 0U;
    CHECK(add_class_export(package.get(), names, "BaseClass", 0,
                           {FieldSpec{"BaseInt", "IntProperty"}}, base_index));
    CHECK(add_class_export(package.get(), names, "DerivedClass",
                           static_cast<std::int32_t>(base_index + 1U),
                           {FieldSpec{"ChildInt", "IntProperty"}}, derived_index));
    CHECK(base_index == 0U && derived_index == 1U);

    SchemaOwner schema;
    lu_error error{};
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(derived_index + 1U), nullptr,
                                          &schema.schema, &error) == LU_OK);
    CHECK(schema.schema != nullptr);
    if (!schema.schema) {
        return;
    }
    lu_resolved_class_schema_info info{};
    CHECK(lu_resolved_class_schema_get_info(schema.schema, &info, &error) == LU_OK);
    CHECK(info.object_kind == LU_CLASS_SCHEMA_OBJECT_CLASS && info.export_index == 1U &&
          info.field_count == 2U && info.schema_node_count == 3U &&
          info.nested_struct_count == 0U && info.inheritance_depth == 1U &&
          info.package_id == 0U && info.source_package == package.get());
    CHECK(lu_resolved_class_schema_field_count(schema.schema) == 2U);
    lu_resolved_class_field_info base_field{};
    lu_resolved_class_field_info child_field{};
    CHECK(lu_resolved_class_schema_get_field(schema.schema, 0U, &base_field, &error) == LU_OK);
    CHECK(lu_resolved_class_schema_get_field(schema.schema, 1U, &child_field, &error) == LU_OK);
    CHECK(base_field.field_index == 0U && base_field.provenance ==
                                               LU_CLASS_SCHEMA_FIELD_PROVENANCE_INHERITED &&
          base_field.inheritance_depth == 1U && base_field.source_export_index == 0U &&
          base_field.source_package == package.get() && base_field.source_package_id == 0U &&
          base_field.property_kind == LU_SCHEMA_PROPERTY_INT32);
    CHECK(child_field.field_index == 1U && child_field.provenance ==
                                                LU_CLASS_SCHEMA_FIELD_PROVENANCE_LOCAL_EXPORT &&
          child_field.inheritance_depth == 0U && child_field.source_export_index == 1U &&
          child_field.source_package == package.get());
    CHECK(get_string(lu_resolved_class_schema_get_field_name, schema.schema, 0U) == "BaseInt");
    CHECK(get_string(lu_resolved_class_schema_get_field_name, schema.schema, 1U) == "ChildInt");
    CHECK(get_string(lu_resolved_class_schema_get_field_root_type, schema.schema, 0U) ==
          "IntProperty");
    CHECK(get_schema_string(lu_resolved_class_schema_get_schema_node_name, schema.schema, 1U) ==
          "BaseInt");
    CHECK(get_schema_string(lu_resolved_class_schema_get_schema_node_type, schema.schema, 1U) ==
          "IntProperty");
    lu_string path{};
    CHECK(lu_resolved_class_schema_get_package_path(schema.schema, &path, &error) == LU_OK);
    lu_string_release(&path);
    lu_string object_path{};
    CHECK(lu_resolved_class_schema_get_object_path(schema.schema, &object_path, &error) == LU_OK);
    lu_string_release(&object_path);
}

void test_external_inheritance(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    std::uint32_t external_base_index = 0U;
    CHECK(add_class_export(external.get(), external_names, "BaseClass", 0,
                           {FieldSpec{"ExtBaseInt", "IntProperty"}}, external_base_index));
    CHECK(external_base_index == 0U);

    ContextOwner context_owner;
    lu_external_schema_context_limits limits{};
    limits.struct_size = sizeof(limits);
    lu_error error{};
    CHECK(lu_external_schema_context_create(&limits, &context_owner.context, &error) == LU_OK);
    CHECK(lu_external_schema_context_add_package(context_owner.context, "/Game/Ext",
                                                 external.get(), &error) == LU_OK);

    NameMap local_names;
    PackageOwner local = create_package(swapped, local_names);
    CHECK(local != nullptr);
    if (!local) {
        return;
    }
    std::int32_t imported_base = 0;
    CHECK(add_object_import(local.get(), local_names, "/Game/Ext", "BaseClass", false,
                            imported_base));
    std::uint32_t derived_index = 0U;
    CHECK(add_class_export(local.get(), local_names, "DerivedClass", imported_base,
                           {FieldSpec{"LocalChildInt", "IntProperty"}}, derived_index));

    SchemaOwner with_context;
    CHECK(lu_package_resolve_class_schema(local.get(), static_cast<std::int32_t>(derived_index + 1U),
                                          context_owner.context, &with_context.schema,
                                          &error) == LU_OK);
    CHECK(with_context.schema != nullptr);
    if (with_context.schema) {
        lu_resolved_class_schema_info info{};
        CHECK(lu_resolved_class_schema_get_info(with_context.schema, &info, &error) == LU_OK);
        CHECK(info.field_count == 2U && info.package_id == 0U &&
              info.source_package == local.get());
        lu_resolved_class_field_info inherited{};
        lu_resolved_class_field_info child{};
        CHECK(lu_resolved_class_schema_get_field(with_context.schema, 0U, &inherited, &error) ==
              LU_OK);
        CHECK(lu_resolved_class_schema_get_field(with_context.schema, 1U, &child, &error) ==
              LU_OK);
        CHECK(inherited.provenance == LU_CLASS_SCHEMA_FIELD_PROVENANCE_INHERITED &&
              inherited.source_package_id != 0U &&
              inherited.source_package == external.get() && inherited.inheritance_depth == 1U &&
              inherited.source_export_index == external_base_index);
        CHECK(child.provenance == LU_CLASS_SCHEMA_FIELD_PROVENANCE_LOCAL_EXPORT &&
              child.source_package == local.get());
        CHECK(get_string(lu_resolved_class_schema_get_field_name, with_context.schema, 0U) ==
              "ExtBaseInt");
        lu_string source_path{};
        CHECK(lu_resolved_class_schema_get_field_source_package_path(
                  with_context.schema, 0U, &source_path, &error) == LU_OK);
        CHECK(source_path.data != nullptr && std::strcmp(source_path.data, "/Game/Ext") == 0);
        lu_string_release(&source_path);
    }

    lu_resolved_class_schema* unchanged =
        reinterpret_cast<lu_resolved_class_schema*>(static_cast<std::uintptr_t>(1U));
    CHECK(lu_package_resolve_class_schema(local.get(),
                                          static_cast<std::int32_t>(derived_index + 1U), nullptr,
                                          &unchanged, &error) == LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == reinterpret_cast<lu_resolved_class_schema*>(
                           static_cast<std::uintptr_t>(1U)));
    CHECK(error.code == LU_ERROR_SCHEMA_UNRESOLVED && error.no_output == 1U);

    SchemaOwner external_root;
    CHECK(lu_package_resolve_class_schema(local.get(), imported_base, context_owner.context,
                                          &external_root.schema, &error) == LU_OK);
    if (external_root.schema) {
        lu_resolved_class_field_info field{};
        CHECK(lu_resolved_class_schema_get_field(external_root.schema, 0U, &field, &error) ==
              LU_OK);
        CHECK(field.provenance == LU_CLASS_SCHEMA_FIELD_PROVENANCE_EXTERNAL_DESCRIPTOR &&
              field.inheritance_depth == 0U && field.source_package == external.get() &&
              field.source_package_id != 0U);
        lu_string object_path{};
        CHECK(lu_resolved_class_schema_get_object_path(external_root.schema, &object_path,
                                                       &error) == LU_OK);
        CHECK(object_path.data != nullptr &&
              std::strcmp(object_path.data, "/Game/Ext.BaseClass") == 0);
        lu_string_release(&object_path);
    }
}

void test_nested_struct_resolution(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t struct_index = 0U;
    CHECK(add_class_export(package.get(), names, "ChildStruct", 0,
                           {FieldSpec{"StructInt", "IntProperty"}}, struct_index, false));
    FieldSpec struct_field;
    struct_field.name = "StructField";
    struct_field.type_name = "StructProperty";
    struct_field.struct_reference = static_cast<std::int32_t>(struct_index + 1U);
    struct_field.has_struct_reference = true;
    struct_field.element_size = class_res_fixture::GStructElementSize;
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(package.get(), names, "OwnerClass", 0, {struct_field}, class_index));

    SchemaOwner schema;
    lu_error error{};
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(class_index + 1U), nullptr,
                                          &schema.schema, &error) == LU_OK);
    if (!schema.schema) {
        return;
    }
    lu_resolved_class_schema_info info{};
    CHECK(lu_resolved_class_schema_get_info(schema.schema, &info, &error) == LU_OK);
    CHECK(info.object_kind == LU_CLASS_SCHEMA_OBJECT_CLASS && info.field_count == 1U &&
          info.nested_struct_count == 1U);
    lu_resolved_class_field_info field{};
    CHECK(lu_resolved_class_schema_get_field(schema.schema, 0U, &field, &error) == LU_OK);
    CHECK(field.has_nested_struct == 1U && field.nested_struct_target_export_index == 0 &&
          field.nested_struct_target_package_id == 0U);
    lu_resolved_class_nested_struct_info nested_info{};
    CHECK(lu_resolved_class_schema_get_nested_struct_info(schema.schema, 0U, &nested_info,
                                                          &error) == LU_OK);
    CHECK(nested_info.export_index == 0U && nested_info.field_count == 1U &&
          nested_info.schema_node_count == 2U && nested_info.binding_count == 0U);
    CHECK(lu_resolved_class_schema_nested_struct_field_count(schema.schema, 0U) == 1U);
    lu_string nested_name{};
    CHECK(lu_resolved_class_schema_get_nested_struct_field_name(schema.schema, 0U, 0U,
                                                                &nested_name, &error) == LU_OK);
    CHECK(nested_name.data != nullptr && std::strcmp(nested_name.data, "StructInt") == 0);
    lu_string_release(&nested_name);
    lu_resolved_class_field_info nested_field{};
    CHECK(lu_resolved_class_schema_get_nested_struct_field(schema.schema, 0U, 0U, &nested_field,
                                                           &error) == LU_OK);
    CHECK(nested_field.provenance == LU_CLASS_SCHEMA_FIELD_PROVENANCE_LOCAL_EXPORT);
}

void test_external_nested_struct(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(swapped, external_names);
    NameMap local_names;
    PackageOwner local = create_package(swapped, local_names);
    CHECK(external != nullptr && local != nullptr);
    if (!external || !local) {
        return;
    }
    std::uint32_t external_struct_index = 0U;
    CHECK(add_class_export(external.get(), external_names, "ExtStruct", 0,
                           {FieldSpec{"ExtStructInt", "IntProperty"}}, external_struct_index,
                           false));
    ContextOwner context_owner;
    lu_error error{};
    CHECK(lu_external_schema_context_create(nullptr, &context_owner.context, &error) == LU_OK);
    CHECK(lu_external_schema_context_add_package(context_owner.context, "/Game/Ext",
                                                 external.get(), &error) == LU_OK);
    std::int32_t imported_struct = 0;
    CHECK(add_object_import(local.get(), local_names, "/Game/Ext", "ExtStruct", true,
                            imported_struct));
    FieldSpec struct_field;
    struct_field.name = "ExtStructField";
    struct_field.type_name = "StructProperty";
    struct_field.struct_reference = imported_struct;
    struct_field.has_struct_reference = true;
    struct_field.element_size = class_res_fixture::GStructElementSize;
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(local.get(), local_names, "ExtOwner", 0, {struct_field}, class_index));
    SchemaOwner schema;
    CHECK(lu_package_resolve_class_schema(local.get(),
                                          static_cast<std::int32_t>(class_index + 1U),
                                          context_owner.context, &schema.schema, &error) == LU_OK);
    if (schema.schema) {
        CHECK(lu_resolved_class_schema_nested_struct_count(schema.schema) == 1U);
        lu_resolved_class_nested_struct_info nested_info{};
        CHECK(lu_resolved_class_schema_get_nested_struct_info(schema.schema, 0U, &nested_info,
                                                              &error) == LU_OK);
        CHECK(nested_info.package_id != 0U && nested_info.source_package == external.get() &&
              nested_info.export_index == external_struct_index &&
              nested_info.field_count == 1U);
        lu_string nested_name{};
        CHECK(lu_resolved_class_schema_get_nested_struct_field_name(schema.schema, 0U, 0U,
                                                                    &nested_name, &error) == LU_OK);
        CHECK(nested_name.data != nullptr &&
              std::strcmp(nested_name.data, "ExtStructInt") == 0);
        lu_string_release(&nested_name);
    }
    SchemaOwner local_only;
    CHECK(lu_package_resolve_class_schema(local.get(),
                                          static_cast<std::int32_t>(class_index + 1U), nullptr,
                                          &local_only.schema, &error) == LU_ERROR_SCHEMA_UNRESOLVED);
}

void test_cycles_and_budgets(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t first_index = 0U;
    std::uint32_t second_index = 0U;
    CHECK(add_class_export(package.get(), names, "CycleA", 2,
                           {FieldSpec{"FieldA", "IntProperty"}}, first_index));
    CHECK(add_class_export(package.get(), names, "CycleB", 1,
                           {FieldSpec{"FieldB", "IntProperty"}}, second_index));
    SchemaOwner cycle;
    lu_error error{};
    CHECK(lu_package_resolve_class_schema(package.get(), 1, nullptr, &cycle.schema, &error) ==
          LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(cycle.schema == nullptr && error.no_output == 1U &&
          std::strstr(error.message, "cycle") != nullptr);
}

void test_depth_and_node_budgets(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t base_index = 0U;
    std::uint32_t mid_index = 0U;
    std::uint32_t top_index = 0U;
    CHECK(add_class_export(package.get(), names, "DepthBase", 0,
                           {FieldSpec{"BaseField", "IntProperty"}}, base_index));
    CHECK(add_class_export(package.get(), names, "DepthMid",
                           static_cast<std::int32_t>(base_index + 1U),
                           {FieldSpec{"MidField", "IntProperty"}}, mid_index));
    CHECK(add_class_export(package.get(), names, "DepthTop",
                           static_cast<std::int32_t>(mid_index + 1U),
                           {FieldSpec{"TopField", "IntProperty"}}, top_index));

    ContextOwner context_owner;
    lu_external_schema_context_limits limits{};
    limits.struct_size = sizeof(limits);
    limits.max_inheritance_depth = 1U;
    lu_error error{};
    CHECK(lu_external_schema_context_create(&limits, &context_owner.context, &error) == LU_OK);
    SchemaOwner depth;
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(top_index + 1U),
                                          context_owner.context, &depth.schema, &error) ==
          LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(depth.schema == nullptr && std::strcmp(error.limit, "1") == 0 &&
          error.no_output == 1U);

    ContextOwner node_context_owner;
    lu_external_schema_context_limits node_limits{};
    node_limits.struct_size = sizeof(node_limits);
    node_limits.max_schema_nodes = 1U;
    CHECK(lu_external_schema_context_create(&node_limits, &node_context_owner.context, &error) ==
          LU_OK);
    SchemaOwner nodes;
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(base_index + 1U),
                                          node_context_owner.context, &nodes.schema, &error) ==
          LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(nodes.schema == nullptr && std::strcmp(error.limit, "1") == 0);
}

void test_object_path_failure(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const Bytes payload = class_res_fixture::make_class_or_struct_payload(
        swapped, package.get(), names, 0, {FieldSpec{"PathField", "IntProperty"}}, true);
    CHECK(!payload.empty());
    std::uint32_t class_index = 0U;
    CHECK(class_res_fixture::add_export_with_flags(
        package.get(), names, class_res_fixture::GClassImportReference, "PathClass", payload, 0,
        0U, &class_index, 1));
    CHECK(class_index == 0U);
    SchemaOwner schema;
    lu_error error{};
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(class_index + 1U), nullptr,
                                          &schema.schema, &error) == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(schema.schema == nullptr && error.no_output == 1U);
    CHECK(std::strstr(error.message, "outer") != nullptr);
}

void test_malformed_and_wrong_kind(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    Bytes payload = class_res_fixture::make_class_or_struct_payload(
        swapped, package.get(), names, 0, {FieldSpec{"Broken", "IntProperty"}}, true);
    CHECK(!payload.empty());
    payload.resize(payload.size() - 4U);
    std::uint32_t malformed_index = 0U;
    CHECK(class_res_fixture::add_export_with_flags(
        package.get(), names, class_res_fixture::GClassImportReference, "MalformedClass", payload,
        0, 0U, &malformed_index));
    SchemaOwner malformed;
    lu_error error{};
    const lu_status malformed_status = lu_package_resolve_class_schema(
        package.get(), static_cast<std::int32_t>(malformed_index + 1U), nullptr,
        &malformed.schema, &error);
    CHECK(malformed_status != LU_OK && malformed.schema == nullptr && error.no_output == 1U);
    CHECK(error.code == LU_ERROR_MALFORMED_PROPERTY ||
          error.code == LU_ERROR_MALFORMED_STRUCTURE);

    std::uint32_t wrong_index = 0U;
    CHECK(class_res_fixture::add_export_with_flags(package.get(), names, -1, "WrongKind",
                                                   payload, static_cast<std::int64_t>(payload.size()),
                                                   0U, &wrong_index));
    SchemaOwner wrong;
    CHECK(lu_package_resolve_class_schema(package.get(),
                                          static_cast<std::int32_t>(wrong_index + 1U), nullptr,
                                          &wrong.schema, &error) == LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(wrong.schema == nullptr && error.no_output == 1U);

    lu_resolved_class_schema* unchanged =
        reinterpret_cast<lu_resolved_class_schema*>(static_cast<std::uintptr_t>(1U));
    CHECK(lu_package_resolve_class_schema(nullptr, 0, nullptr, &unchanged, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == reinterpret_cast<lu_resolved_class_schema*>(
                           static_cast<std::uintptr_t>(1U)));
    lu_resolved_class_schema_release(nullptr);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_local_inheritance(swapped);
        test_external_inheritance(swapped);
        test_nested_struct_resolution(swapped);
        test_external_nested_struct(swapped);
        test_cycles_and_budgets(swapped);
        test_depth_and_node_budgets(swapped);
        test_object_path_failure(swapped);
        test_malformed_and_wrong_kind(swapped);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.class_resolution\n");
        return 0;
    }
    std::fprintf(stderr, "%d class resolution check(s) failed\n", GFailures);
    return 1;
}
