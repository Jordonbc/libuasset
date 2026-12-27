// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_resolution.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package_tables.h"
#include "schema/class_resolution_internal.h"
#include "schema/external_schema_context.h"
#include <libuasset/advanced/objects/native_object.h>

struct uasset_resolved_class_schema {
    libuasset::class_resolution_detail::ClassResolutionResult result;
    std::vector<std::uint32_t> root_fields;
    std::vector<std::vector<std::uint32_t>> nested_fields;
};

namespace {

constexpr const char* GSection = "class-resolution";

using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::class_resolution_detail::ClassNestedStructBinding;
using libuasset::class_resolution_detail::ClassNestedStructSchema;
using libuasset::class_resolution_detail::ClassResolutionResult;
using libuasset::struct_schema_detail::SchemaPackageRef;

/** Builds a structured error with this API's section. */
uasset_status class_error(uasset_error* error, libuasset::ErrorCategory category,
                          std::string message, std::string path = {}) {
    libuasset::Error source;
    source.category = category;
    source.message = std::move(message);
    source.section = GSection;
    source.path = std::move(path);
    source.no_output = true;
    return set_error(error, source);
}

/** Collects top-level field node indices from one merged schema tree. */
bool collect_top_level_fields(const libuasset::ParsedSchemaList& schema,
                              std::vector<std::uint32_t>& out, libuasset::Error& error) {
    out.clear();
    if (schema.nodes.empty()) {
        error = libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                      "Schema list has no synthetic root node", GSection);
        return false;
    }
    std::uint32_t child = schema.nodes[0].info.first_child;
    std::size_t visited = 0U;
    while (child != UASSET_SCHEMA_NO_INDEX) {
        if (child >= schema.nodes.size() || visited >= schema.nodes.size()) {
            error = libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                          "Schema list tree links are malformed", GSection);
            return false;
        }
        ++visited;
        if (schema.nodes[child].info.kind == libuasset::GSchemaKindField) {
            out.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return true;
}

/** Returns provenance category for one node source and inheritance depth. */
std::uint32_t field_provenance(const SchemaPackageRef& source) noexcept {
    if (source.inheritance_depth != 0U) {
        return UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_INHERITED;
    }
    if (source.id == 0U) {
        return UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_LOCAL_EXPORT;
    }
    return UASSET_CLASS_SCHEMA_FIELD_PROVENANCE_EXTERNAL_DESCRIPTOR;
}

/** Returns true when one NameRef index resolves in the package name table. */
bool valid_name_ref(const libuasset::Package& package,
                    const libuasset::NameRef& reference) noexcept {
    return package.names.get(reference.index) != nullptr;
}

/** Maps internal native object kind to the public class-schema kind. */
uasset_class_schema_object_kind public_object_kind(std::uint32_t kind) noexcept {
    if (kind == static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_CLASS)) {
        return UASSET_CLASS_SCHEMA_OBJECT_CLASS;
    }
    if (kind == static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_STRUCT)) {
        return UASSET_CLASS_SCHEMA_OBJECT_STRUCT;
    }
    return UASSET_CLASS_SCHEMA_OBJECT_UNKNOWN;
}

/** Resolves one NameRef's base text without the numeric suffix. */
std::string name_base_text(const libuasset::Package& package, const libuasset::NameRef& reference,
                           bool& ok) {
    const libuasset::NameEntry* entry = package.names.get(reference.index);
    if (entry == nullptr) {
        ok = false;
        return {};
    }
    ok = true;
    return entry->name.to_utf8();
}

/** Resolves one NameRef to UTF-8 including a numeric suffix when nonzero. */
std::string name_full_text(const libuasset::Package& package, const libuasset::NameRef& reference,
                           bool& ok) {
    ok = false;
    std::string base = name_base_text(package, reference, ok);
    if (!ok) {
        return {};
    }
    if (reference.number != 0U) {
        base.push_back('_');
        base += std::to_string(reference.number);
    }
    return base;
}

/** Fills a public field descriptor from one merged schema node. */
uasset_status fill_field_info(const libuasset::ParsedSchemaList& schema,
                              const std::vector<SchemaPackageRef>& sources,
                              const std::vector<ClassNestedStructBinding>& bindings,
                              std::uint32_t field_index, std::uint32_t node_index,
                              uasset_resolved_class_field_info* out, uasset_error* error) {
    if (node_index >= schema.nodes.size() || node_index >= sources.size()) {
        return class_error(error, libuasset::ErrorCategory::malformed_property,
                           "Schema field descriptor provenance is incomplete");
    }
    const SchemaPackageRef& source = sources[node_index];
    if (source.package == nullptr) {
        return class_error(error, libuasset::ErrorCategory::malformed_property,
                           "Schema field descriptor has no owning package");
    }
    const libuasset::SchemaNodeDescriptor& info = schema.nodes[node_index].info;
    if (!valid_name_ref(*source.package, {info.name.index, info.name.number}) ||
        !valid_name_ref(*source.package, {info.type_name.index, info.type_name.number})) {
        return class_error(error, libuasset::ErrorCategory::malformed_property,
                           "Schema field name or root type reference is out of range");
    }
    uasset_resolved_class_field_info result{};
    result.struct_size = sizeof(result);
    result.field_index = field_index;
    result.schema_node_index = node_index;
    result.property_kind = info.property_kind;
    result.provenance = field_provenance(source);
    result.source_export_index = source.export_index;
    result.inheritance_depth = source.inheritance_depth;
    result.array_dim = static_cast<std::uint32_t>(info.array_dim < 0 ? 0 : info.array_dim);
    result.element_size = info.element_size;
    result.source_package_id = source.id;
    result.property_flags = info.property_flags;
    result.name = uasset_name_ref{info.name.index, info.name.number};
    result.root_type = uasset_name_ref{info.type_name.index, info.type_name.number};
    result.source_package = static_cast<const uasset_package*>(source.handle);
    for (const ClassNestedStructBinding& binding : bindings) {
        if (binding.schema_node_index == node_index) {
            result.has_nested_struct = 1U;
            result.nested_struct_target_export_index =
                static_cast<std::int32_t>(binding.target_export_index);
            result.nested_struct_target_package_id = binding.target_package_id;
            break;
        }
    }
    *out = result;
    return UASSET_OK;
}

/** Validates one string output argument and copies text. */
uasset_status copy_text(const std::string& text, uasset_string* out, uasset_error* error) {
    if (out == nullptr) {
        return class_error(error, libuasset::ErrorCategory::invalid_argument,
                           "String output is required");
    }
    return make_uasset_string(text, out, error);
}

/** Returns the owning package of a root schema node or nullptr when invalid. */
const libuasset::Package* root_node_package(const uasset_resolved_class_schema& schema,
                                            std::uint32_t node_index) noexcept {
    if (node_index >= schema.result.node_sources.size()) {
        return nullptr;
    }
    return schema.result.node_sources[node_index].package;
}

/** Returns the owning package of a nested schema node or nullptr when invalid. */
const libuasset::Package* nested_node_package(const uasset_resolved_class_schema& schema,
                                              std::uint32_t nested_index,
                                              std::uint32_t node_index) noexcept {
    if (nested_index >= schema.result.nested_structs.size()) {
        return nullptr;
    }
    const ClassNestedStructSchema& nested = schema.result.nested_structs[nested_index];
    if (node_index >= nested.node_sources.size()) {
        return nullptr;
    }
    return nested.node_sources[node_index].package;
}

} // namespace

uasset_status uasset_package_resolve_class_schema(const uasset_package* package,
                                                  int32_t class_reference,
                                                  uasset_external_schema_context* context,
                                                  uasset_resolved_class_schema** out_schema,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema resolution failure", [&]() -> uasset_status {
            if (package == nullptr || out_schema == nullptr) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Package and output are required");
            }
            std::optional<libuasset::external_schema_detail::ContextSchemaEnvironment>
                context_environment;
            if (context != nullptr) {
                context_environment.emplace(*context);
            }
            const libuasset::SchemaResolutionEnvironment* environment =
                context_environment.has_value() ? &*context_environment : nullptr;
            ClassResolutionResult resolution =
                libuasset::class_resolution_detail::resolve_class_schema(
                    package->package, class_reference, environment, package);
            if (!resolution.ok) {
                libuasset::Error source = resolution.error;
                if (source.message.empty()) {
                    source.message = "Class schema resolution failed";
                }
                source.section = GSection;
                source.no_output = true;
                return set_error(error, source);
            }
            std::unique_ptr<uasset_resolved_class_schema> result =
                std::make_unique<uasset_resolved_class_schema>();
            libuasset::Error tree_error;
            if (!collect_top_level_fields(resolution.schema, result->root_fields, tree_error)) {
                tree_error.section = GSection;
                return set_error(error, tree_error);
            }
            result->nested_fields.resize(resolution.nested_structs.size());
            for (std::size_t index = 0U; index < resolution.nested_structs.size(); ++index) {
                if (!collect_top_level_fields(resolution.nested_structs[index].schema,
                                              result->nested_fields[index], tree_error)) {
                    tree_error.section = GSection;
                    return set_error(error, tree_error);
                }
            }
            result->result = std::move(resolution);
            *out_schema = result.release();
            return UASSET_OK;
        });
}

uasset_status uasset_resolved_class_schema_get_info(const uasset_resolved_class_schema* schema,
                                                    uasset_resolved_class_schema_info* out_info,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema info read failure", [&]() -> uasset_status {
            if (schema == nullptr || out_info == nullptr) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema and output are required");
            }
            uasset_resolved_class_schema_info info{};
            info.struct_size = sizeof(info);
            info.object_kind = public_object_kind(schema->result.object_kind);
            info.export_index = schema->result.export_index;
            info.field_count = static_cast<std::uint32_t>(schema->root_fields.size());
            info.schema_node_count = static_cast<std::uint32_t>(schema->result.schema.nodes.size());
            info.nested_struct_count =
                static_cast<std::uint32_t>(schema->result.nested_structs.size());
            info.inheritance_depth = schema->result.max_inheritance_depth;
            info.package_id = schema->result.package_id;
            info.source_package = static_cast<const uasset_package*>(schema->result.source_handle);
            *out_info = info;
            return UASSET_OK;
        });
}

uasset_status
uasset_resolved_class_schema_get_package_path(const uasset_resolved_class_schema* schema,
                                              uasset_string* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema package path read failure",
        [&]() -> uasset_status {
            if (schema == nullptr) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema is required");
            }
            return copy_text(schema->result.package_path, out, error);
        });
}

uasset_status
uasset_resolved_class_schema_get_object_path(const uasset_resolved_class_schema* schema,
                                             uasset_string* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema object path read failure",
        [&]() -> uasset_status {
            if (schema == nullptr) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema is required");
            }
            return copy_text(schema->result.object_path, out, error);
        });
}

uint32_t uasset_resolved_class_schema_field_count(const uasset_resolved_class_schema* schema) {
    return schema == nullptr ? 0U : static_cast<uint32_t>(schema->root_fields.size());
}

uasset_status uasset_resolved_class_schema_get_field(const uasset_resolved_class_schema* schema,
                                                     uint32_t field_index,
                                                     uasset_resolved_class_field_info* out,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema field read failure", [&]() -> uasset_status {
            if (schema == nullptr || out == nullptr || field_index >= schema->root_fields.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema, output or field index is invalid");
            }
            return fill_field_info(schema->result.schema, schema->result.node_sources,
                                   schema->result.bindings, field_index,
                                   schema->root_fields[field_index], out, error);
        });
}

uasset_status
uasset_resolved_class_schema_get_field_name(const uasset_resolved_class_schema* schema,
                                            uint32_t field_index, uasset_string* out,
                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema field name read failure", [&]() -> uasset_status {
            if (schema == nullptr || field_index >= schema->root_fields.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or field index is invalid");
            }
            const std::uint32_t node_index = schema->root_fields[field_index];
            const libuasset::Package* package = root_node_package(*schema, node_index);
            if (package == nullptr) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema field has no owning package");
            }
            bool ok = false;
            const libuasset::SchemaNodeDescriptor& info =
                schema->result.schema.nodes[node_index].info;
            const std::string text =
                name_full_text(*package, {info.name.index, info.name.number}, ok);
            if (!ok) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema field name reference is out of range");
            }
            return copy_text(text, out, error);
        });
}

uasset_status
uasset_resolved_class_schema_get_field_root_type(const uasset_resolved_class_schema* schema,
                                                 uint32_t field_index, uasset_string* out,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema field type read failure", [&]() -> uasset_status {
            if (schema == nullptr || field_index >= schema->root_fields.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or field index is invalid");
            }
            const std::uint32_t node_index = schema->root_fields[field_index];
            const libuasset::Package* package = root_node_package(*schema, node_index);
            if (package == nullptr) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema field has no owning package");
            }
            bool ok = false;
            const libuasset::SchemaNodeDescriptor& info =
                schema->result.schema.nodes[node_index].info;
            const std::string text =
                name_full_text(*package, {info.type_name.index, info.type_name.number}, ok);
            if (!ok) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema field root type reference is out of range");
            }
            return copy_text(text, out, error);
        });
}

uasset_status uasset_resolved_class_schema_get_field_source_package_path(
    const uasset_resolved_class_schema* schema, uint32_t field_index, uasset_string* out,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema field source package path read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || field_index >= schema->root_fields.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or field index is invalid");
            }
            const std::uint32_t node_index = schema->root_fields[field_index];
            if (node_index >= schema->result.node_sources.size()) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema field provenance is incomplete");
            }
            return copy_text(schema->result.node_sources[node_index].path, out, error);
        });
}

uint32_t
uasset_resolved_class_schema_schema_node_count(const uasset_resolved_class_schema* schema) {
    return schema == nullptr ? 0U : static_cast<uint32_t>(schema->result.schema.nodes.size());
}

uasset_status
uasset_resolved_class_schema_get_schema_node(const uasset_resolved_class_schema* schema,
                                             uint32_t node_index, uasset_schema_node_info* out,
                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema node read failure", [&]() -> uasset_status {
            if (schema == nullptr || out == nullptr ||
                node_index >= schema->result.schema.nodes.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema, output or node index is invalid");
            }
            *out = libuasset::c_api_detail::project_schema_node_info(
                schema->result.schema.nodes[node_index].info);
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        });
}

uasset_status uasset_resolved_class_schema_get_schema_node_source(
    const uasset_resolved_class_schema* schema, uint32_t node_index,
    uasset_resolved_class_node_source* out_source, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema node source read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || out_source == nullptr ||
                node_index >= schema->result.node_sources.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema, output or node index is invalid");
            }
            const SchemaPackageRef& source = schema->result.node_sources[node_index];
            uasset_resolved_class_node_source result{};
            result.struct_size = sizeof(result);
            result.export_index = source.export_index;
            result.inheritance_depth = source.inheritance_depth;
            result.package_id = source.id;
            result.package = static_cast<const uasset_package*>(source.handle);
            *out_source = result;
            return UASSET_OK;
        });
}

uasset_status
uasset_resolved_class_schema_get_schema_node_name(const uasset_resolved_class_schema* schema,
                                                  uint32_t node_index, uasset_string* out,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema node name read failure", [&]() -> uasset_status {
            if (schema == nullptr || node_index >= schema->result.schema.nodes.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or node index is invalid");
            }
            const libuasset::Package* package = root_node_package(*schema, node_index);
            if (package == nullptr) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema node has no owning package");
            }
            bool ok = false;
            const libuasset::SchemaNodeDescriptor& info =
                schema->result.schema.nodes[node_index].info;
            const std::string text =
                name_full_text(*package, {info.name.index, info.name.number}, ok);
            if (!ok) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema node name reference is out of range");
            }
            return copy_text(text, out, error);
        });
}

uasset_status
uasset_resolved_class_schema_get_schema_node_type(const uasset_resolved_class_schema* schema,
                                                  uint32_t node_index, uasset_string* out,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected class schema node type read failure", [&]() -> uasset_status {
            if (schema == nullptr || node_index >= schema->result.schema.nodes.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or node index is invalid");
            }
            const libuasset::Package* package = root_node_package(*schema, node_index);
            if (package == nullptr) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema node has no owning package");
            }
            bool ok = false;
            const libuasset::SchemaNodeDescriptor& info =
                schema->result.schema.nodes[node_index].info;
            const std::string text =
                name_full_text(*package, {info.type_name.index, info.type_name.number}, ok);
            if (!ok) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Schema node type reference is out of range");
            }
            return copy_text(text, out, error);
        });
}

uint32_t
uasset_resolved_class_schema_nested_struct_count(const uasset_resolved_class_schema* schema) {
    return schema == nullptr ? 0U : static_cast<uint32_t>(schema->result.nested_structs.size());
}

uasset_status uasset_resolved_class_schema_get_nested_struct_info(
    const uasset_resolved_class_schema* schema, uint32_t nested_index,
    uasset_resolved_class_nested_struct_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected nested class schema info read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || out_info == nullptr ||
                nested_index >= schema->result.nested_structs.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema, output or nested index is invalid");
            }
            const ClassNestedStructSchema& nested = schema->result.nested_structs[nested_index];
            uasset_resolved_class_nested_struct_info info{};
            info.struct_size = sizeof(info);
            info.export_index = nested.export_index;
            info.field_count =
                static_cast<std::uint32_t>(schema->nested_fields[nested_index].size());
            info.schema_node_count = static_cast<std::uint32_t>(nested.schema.nodes.size());
            info.binding_count = static_cast<std::uint32_t>(nested.bindings.size());
            info.package_id = nested.package_id;
            info.source_package = static_cast<const uasset_package*>(nested.source_handle);
            *out_info = info;
            return UASSET_OK;
        });
}

uasset_status uasset_resolved_class_schema_get_nested_struct_package_path(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uasset_string* out,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected nested class schema path read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || nested_index >= schema->result.nested_structs.size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or nested index is invalid");
            }
            return copy_text(schema->result.nested_structs[nested_index].package_path, out, error);
        });
}

uint32_t
uasset_resolved_class_schema_nested_struct_field_count(const uasset_resolved_class_schema* schema,
                                                       uint32_t nested_index) {
    if (schema == nullptr || nested_index >= schema->nested_fields.size()) {
        return 0U;
    }
    return static_cast<uint32_t>(schema->nested_fields[nested_index].size());
}

uasset_status uasset_resolved_class_schema_get_nested_struct_field(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uint32_t field_index,
    uasset_resolved_class_field_info* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected nested class schema field read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || out == nullptr ||
                nested_index >= schema->result.nested_structs.size() ||
                field_index >= schema->nested_fields[nested_index].size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema, output or field index is invalid");
            }
            const ClassNestedStructSchema& nested = schema->result.nested_structs[nested_index];
            return fill_field_info(nested.schema, nested.node_sources, nested.bindings, field_index,
                                   schema->nested_fields[nested_index][field_index], out, error);
        });
}

uasset_status uasset_resolved_class_schema_get_nested_struct_field_name(
    const uasset_resolved_class_schema* schema, uint32_t nested_index, uint32_t field_index,
    uasset_string* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected nested class schema field name read failure",
        [&]() -> uasset_status {
            if (schema == nullptr || nested_index >= schema->result.nested_structs.size() ||
                field_index >= schema->nested_fields[nested_index].size()) {
                return class_error(error, libuasset::ErrorCategory::invalid_argument,
                                   "Schema or field index is invalid");
            }
            const std::uint32_t node_index = schema->nested_fields[nested_index][field_index];
            const libuasset::Package* package =
                nested_node_package(*schema, nested_index, node_index);
            if (package == nullptr) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Nested schema field has no owning package");
            }
            bool ok = false;
            const libuasset::SchemaNodeDescriptor& info =
                schema->result.nested_structs[nested_index].schema.nodes[node_index].info;
            const std::string text =
                name_full_text(*package, {info.name.index, info.name.number}, ok);
            if (!ok) {
                return class_error(error, libuasset::ErrorCategory::malformed_property,
                                   "Nested schema field name reference is out of range");
            }
            return copy_text(text, out, error);
        });
}

void uasset_resolved_class_schema_release(uasset_resolved_class_schema* schema) {
    delete schema;
}
