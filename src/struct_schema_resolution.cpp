#include "struct_schema_resolution.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "native_object.h"
#include "package_object_class.h"
#include "package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "struct-schema-resolution";
constexpr const char* GScriptStructClassName = "ScriptStruct";
constexpr const char* GScriptStructPath = "/Script/CoreUObject.ScriptStruct";
constexpr std::size_t GMaxInheritanceDepth = 64U;

/** Internal result of decoding one local struct export with its inherited fields merged. */
struct BaseResolution {
    /** True when a complete local schema is available. */
    bool ok = false;
    /** Local export index of the resolved struct. */
    std::uint32_t export_index = 0U;
    /** Merged schema property list when ok is true. */
    ParsedSchemaList schema;
    /** Failure status when ok is false. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Diagnostic failure when ok is false. */
    Error error;
};

/** One schema graph entry awaiting nested StructProperty binding resolution. */
struct GraphEntry {
    /** Local export index of the struct represented by this entry. */
    std::uint32_t export_index = 0U;
    /** Fully merged schema property list. */
    ParsedSchemaList schema;
    /** Nested StructProperty bindings discovered for schema nodes. */
    std::vector<NestedStructBinding> nested_bindings;
};

/** Pops one inheritance-chain export when a recursive resolution scope exits. */
struct ActiveExportGuard {
    /** Active inheritance export stack being guarded. */
    std::vector<std::uint32_t>& active;
    /** Removes the most recently pushed export. */
    ~ActiveExportGuard() {
        active.pop_back();
    }
};

/** Builds a structured schema-unresolved error in this section. */
Error unresolved_error(const std::string& message) {
    return make_error(ErrorCategory::schema_unresolved, message, GSection);
}

/** Builds a non-success resolution result. */
StructSchemaResolution make_failure(StructSchemaResolutionStatus status, Error error) {
    StructSchemaResolution result;
    result.status = status;
    result.error = std::move(error);
    return result;
}

/** Builds a non-success base resolution result. */
BaseResolution make_base_failure(std::uint32_t export_index, StructSchemaResolutionStatus status,
                                 Error error) {
    BaseResolution result;
    result.export_index = export_index;
    result.status = status;
    result.error = std::move(error);
    return result;
}

/** Returns true for error categories meaning the struct layout is unsupported. */
bool is_unsupported_category(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::unsupported_version:
    case ErrorCategory::unsupported_cooked:
    case ErrorCategory::unsupported_segment:
    case ErrorCategory::unsupported_unversioned:
    case ErrorCategory::unsupported_container:
    case ErrorCategory::unsupported_text_format:
    case ErrorCategory::unsupported_compression:
    case ErrorCategory::unsupported_operation:
        return true;
    default:
        return false;
    }
}

/**
 * Maps a child schema node index into the merged node array.
 *
 * @param old_index Child schema index or LU_SCHEMA_NO_INDEX.
 * @param base First appended child node index in the merged array.
 * @param child_size Number of nodes in the child schema.
 * @param out Receives the mapped index on success.
 * @return True when old_index is a valid link.
 */
bool map_child_index(std::uint32_t old_index, std::uint32_t base, std::uint32_t child_size,
                     std::uint32_t& out) noexcept {
    if (old_index == LU_SCHEMA_NO_INDEX) {
        out = LU_SCHEMA_NO_INDEX;
        return true;
    }
    if (old_index == 0U) {
        out = 0U;
        return true;
    }
    if (old_index >= child_size) {
        return false;
    }
    out = base + (old_index - 1U);
    return true;
}

/**
 * Validates top-level field identities in one schema list.
 *
 * Top-level fields must have unique FName index/number pairs; duplicate
 * identities are rejected rather than silently shadowed.
 */
bool validate_top_level_field_identities(const ParsedSchemaList& schema, Error& error) {
    if (schema.nodes.empty()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Schema list has no synthetic root node", GSection);
        return false;
    }
    std::set<std::pair<std::int32_t, std::int32_t>> seen;
    std::uint32_t child = schema.nodes[0].info.first_child;
    std::size_t visited = 0U;
    while (child != LU_SCHEMA_NO_INDEX) {
        if (child >= schema.nodes.size() || visited >= schema.nodes.size()) {
            error = make_error(ErrorCategory::malformed_property,
                               "Schema list tree links are malformed", GSection);
            return false;
        }
        ++visited;
        const SchemaNodeRecord& record = schema.nodes[child];
        if (record.info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD)) {
            const std::pair<std::int32_t, std::int32_t> identity{record.info.name.index,
                                                                  record.info.name.number};
            if (!seen.emplace(identity).second) {
                error = unresolved_error(
                    "Schema list contains duplicate top-level field identity " +
                    std::to_string(record.info.name.index) + "_" +
                    std::to_string(record.info.name.number));
                return false;
            }
        }
        child = record.info.next_sibling;
    }
    return true;
}

/**
 * Merges inherited parent fields before child fields while preserving tree links.
 *
 * The child node array excluding its synthetic root is appended after all parent
 * nodes; every appended parent, first-child and sibling link is remapped. The
 * merged root keeps parent field order followed by child field order, sums root
 * counts and byte sizes, and preserves byte offsets of the original entries.
 */
bool merge_schema_lists(const ParsedSchemaList& inherited, const ParsedSchemaList& child,
                        ParsedSchemaList& out, Error& error) {
    if (inherited.nodes.empty() || child.nodes.empty()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Cannot merge a schema list without a synthetic root", GSection);
        return false;
    }
    const std::uint64_t base64 = static_cast<std::uint64_t>(inherited.nodes.size());
    if (base64 > static_cast<std::uint64_t>(UINT32_MAX)) {
        error = make_error(ErrorCategory::malformed_property,
                           "Merged schema node count exceeds supported bounds", GSection);
        return false;
    }
    const std::uint32_t base = static_cast<std::uint32_t>(base64);
    const std::uint32_t child_node_count = static_cast<std::uint32_t>(child.nodes.size());
    if (child_node_count > 1U &&
        base64 + static_cast<std::uint64_t>(child_node_count - 1U) >
            static_cast<std::uint64_t>(UINT32_MAX)) {
        error = make_error(ErrorCategory::malformed_property,
                           "Merged schema node count exceeds supported bounds", GSection);
        return false;
    }

    out.nodes.clear();
    out.nodes.reserve(inherited.nodes.size() + child.nodes.size() - 1U);
    for (const SchemaNodeRecord& record : inherited.nodes) {
        out.nodes.push_back(record);
    }
    for (std::size_t index = 1U; index < child.nodes.size(); ++index) {
        SchemaNodeRecord record = child.nodes[index];
        std::uint32_t mapped = LU_SCHEMA_NO_INDEX;
        if (!map_child_index(record.info.parent_index, base, child_node_count, mapped)) {
            error = make_error(ErrorCategory::malformed_property,
                               "Child schema parent link is malformed", GSection);
            return false;
        }
        record.info.parent_index = mapped;
        if (!map_child_index(record.info.first_child, base, child_node_count, mapped)) {
            error = make_error(ErrorCategory::malformed_property,
                               "Child schema first-child link is malformed", GSection);
            return false;
        }
        record.info.first_child = mapped;
        if (!map_child_index(record.info.next_sibling, base, child_node_count, mapped)) {
            error = make_error(ErrorCategory::malformed_property,
                               "Child schema sibling link is malformed", GSection);
            return false;
        }
        record.info.next_sibling = mapped;
        out.nodes.push_back(std::move(record));
    }
    out.consumed = inherited.consumed + child.consumed;

    const lu_schema_node_info parent_root = inherited.nodes[0].info;
    const lu_schema_node_info child_root = child.nodes[0].info;
    if (static_cast<std::uint64_t>(parent_root.property_count) + child_root.property_count >
            static_cast<std::uint64_t>(UINT32_MAX) ||
        static_cast<std::uint64_t>(parent_root.child_count) + child_root.child_count >
            static_cast<std::uint64_t>(UINT32_MAX)) {
        error = make_error(ErrorCategory::malformed_property,
                           "Merged schema root counts exceed supported bounds", GSection);
        return false;
    }

    lu_schema_node_info& root = out.nodes[0].info;
    root.property_count = parent_root.property_count + child_root.property_count;
    root.child_count = parent_root.child_count + child_root.child_count;
    root.byte_size = parent_root.byte_size + child_root.byte_size;
    root.byte_offset = 0U;

    if (child_root.first_child != LU_SCHEMA_NO_INDEX) {
        std::uint32_t mapped_child_first = LU_SCHEMA_NO_INDEX;
        if (!map_child_index(child_root.first_child, base, child_node_count, mapped_child_first)) {
            error = make_error(ErrorCategory::malformed_property,
                               "Child schema root first-child link is malformed", GSection);
            return false;
        }
        if (parent_root.first_child == LU_SCHEMA_NO_INDEX || parent_root.child_count == 0U) {
            root.first_child = mapped_child_first;
        } else {
            std::uint32_t last = parent_root.first_child;
            std::uint32_t steps = 0U;
            while (last < out.nodes.size() &&
                   out.nodes[last].info.next_sibling != LU_SCHEMA_NO_INDEX) {
                last = out.nodes[last].info.next_sibling;
                if (++steps > parent_root.child_count) {
                    error = make_error(ErrorCategory::malformed_property,
                                       "Inherited schema sibling links are malformed", GSection);
                    return false;
                }
            }
            if (last >= out.nodes.size()) {
                error = make_error(ErrorCategory::malformed_property,
                                   "Inherited schema sibling link is out of range", GSection);
                return false;
            }
            out.nodes[last].info.next_sibling = mapped_child_first;
        }
    }
    return true;
}

/**
 * Classifies one raw package reference as a local struct export or a failure.
 *
 * @param package Package supplying export and import table sizes.
 * @param object_reference Raw package index.
 * @param out_export_index Receives the local export index on success.
 * @param out_failure Receives a structured failure when the reference is invalid.
 * @return True when the reference identifies a local export.
 */
bool classify_struct_reference(const Package& package, std::int32_t object_reference,
                               std::uint32_t& out_export_index, BaseResolution& out_failure) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(object_reference, export_count, import_count);
    if (!classified.valid) {
        out_failure = make_base_failure(
            0U, StructSchemaResolutionStatus::out_of_range,
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " is out of range for " + std::to_string(export_count) +
                           " exports and " + std::to_string(import_count) + " imports",
                       GSection));
        return false;
    }
    if (classified.kind == PackageIndexKind::null_reference) {
        out_failure = make_base_failure(
            0U, StructSchemaResolutionStatus::null_reference,
            make_error(ErrorCategory::schema_unresolved, "UScriptStruct object reference is null",
                       GSection));
        return false;
    }
    if (classified.kind == PackageIndexKind::imported_reference) {
        out_failure = make_base_failure(
            0U, StructSchemaResolutionStatus::imported_reference,
            make_error(ErrorCategory::schema_unresolved,
                       "UScriptStruct object reference is imported; package-local schema "
                       "resolution cannot resolve cross-package structs",
                       GSection));
        return false;
    }
    if (classified.kind != PackageIndexKind::local_export || classified.resolved_index < 0) {
        out_failure = make_base_failure(
            0U, StructSchemaResolutionStatus::out_of_range,
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " does not identify a local export",
                       GSection));
        return false;
    }
    out_export_index = static_cast<std::uint32_t>(classified.resolved_index);
    return true;
}

/**
 * Resolves one local ScriptStruct export recursively through its SuperStruct chain.
 */
BaseResolution resolve_base_export(const Package& package, std::uint32_t export_index,
                                   std::vector<std::uint32_t>& active) {
    for (const std::uint32_t active_export : active) {
        if (active_export == export_index) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inheritance_cycle,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct inheritance chain contains a cycle"));
        }
    }
    if (active.size() >= GMaxInheritanceDepth) {
        return make_base_failure(
            export_index, StructSchemaResolutionStatus::inheritance_depth_exceeded,
            unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                             " SuperStruct inheritance depth exceeds the supported limit"));
    }
    if (export_index >= package.exports.entries().size()) {
        return make_base_failure(
            export_index, StructSchemaResolutionStatus::out_of_range,
            unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                             " is out of range"));
    }
    active.push_back(export_index);
    const ActiveExportGuard guard{active};

    const ExportEntry& entry = package.exports.entries()[export_index];
    if (!is_exact_core_uobject_class(package, entry.class_index, GScriptStructClassName)) {
        Error error =
            make_error(ErrorCategory::schema_unresolved,
                       "Local export " + std::to_string(export_index) + " is not an exact " +
                           GScriptStructPath + " export",
                       GSection);
        error.path = GScriptStructPath;
        return make_base_failure(export_index,
                                 StructSchemaResolutionStatus::not_script_struct, std::move(error));
    }

    ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(package, export_index, nullptr, false);
    if (!decoded) {
        Error error = decoded.error();
        if (error.message.empty()) {
            error.message = "UScriptStruct schema decode failed";
        } else {
            error.message = "UScriptStruct schema decode failed: " + error.message;
        }
        if (error.section.empty()) {
            error.section = GSection;
        }
        if (error.category == ErrorCategory::malformed_property &&
            error.section == "native-object" && error.path == "UStruct SuperStruct") {
            const ErrorCategory category = is_unsupported_category(error.category)
                                               ? error.category
                                               : ErrorCategory::schema_unresolved;
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                make_error(category, error.message, GSection));
        }
        const bool unsupported = is_unsupported_category(error.category);
        return make_base_failure(
            export_index,
            unsupported ? StructSchemaResolutionStatus::unsupported_layout
                        : StructSchemaResolutionStatus::malformed,
            std::move(error));
    }
    if (decoded->info.has_schema_list == 0U) {
        return make_base_failure(
            export_index, StructSchemaResolutionStatus::malformed,
            make_error(ErrorCategory::malformed_property,
                       "UScriptStruct export did not yield a schema property list", GSection));
    }

    ParsedSchemaList child_schema = std::move(decoded->schema);
    ParsedSchemaList merged_schema;
    if (decoded->info.super_struct != 0) {
        const std::int32_t export_count =
            static_cast<std::int32_t>(package.exports.entries().size());
        const std::int32_t import_count =
            static_cast<std::int32_t>(package.imports.entries().size());
        const PackageIndexClassification super_class = classify_package_index(
            static_cast<std::int32_t>(decoded->info.super_struct), export_count, import_count);
        if (!super_class.valid ||
            super_class.kind == PackageIndexKind::null_reference) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct reference " +
                                 std::to_string(decoded->info.super_struct) +
                                 " is not a valid local export reference"));
        }
        if (super_class.kind == PackageIndexKind::imported_reference) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct reference is imported; package-local schema "
                                 "resolution cannot resolve cross-package inheritance"));
        }
        if (super_class.kind != PackageIndexKind::local_export ||
            super_class.resolved_index < 0) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct reference does not identify a local export"));
        }
        const std::uint32_t parent_index =
            static_cast<std::uint32_t>(super_class.resolved_index);
        BaseResolution parent = resolve_base_export(package, parent_index, active);
        if (!parent.ok) {
            StructSchemaResolutionStatus status = parent.status;
            if (status != StructSchemaResolutionStatus::inheritance_cycle &&
                status != StructSchemaResolutionStatus::inheritance_depth_exceeded &&
                status != StructSchemaResolutionStatus::duplicate_field_identity &&
                status != StructSchemaResolutionStatus::unsupported_layout) {
                status = StructSchemaResolutionStatus::inherited_schema;
            }
            const ErrorCategory category = is_unsupported_category(parent.error.category)
                                               ? parent.error.category
                                               : ErrorCategory::schema_unresolved;
            const std::string parent_message =
                parent.error.message.empty() ? "parent schema resolution failed"
                                             : parent.error.message;
            Error error = make_error(category,
                                     "UScriptStruct export " + std::to_string(export_index) +
                                         " SuperStruct parent export " +
                                         std::to_string(parent_index) + " failed: " +
                                         parent_message,
                                     GSection);
            if (!parent.error.path.empty()) {
                error.path = parent.error.path;
            }
            return make_base_failure(export_index, status, std::move(error));
        }
        Error merge_error;
        if (!merge_schema_lists(parent.schema, child_schema, merged_schema, merge_error)) {
            return make_base_failure(export_index, StructSchemaResolutionStatus::malformed,
                                     std::move(merge_error));
        }
    } else {
        merged_schema = std::move(child_schema);
    }

    Error identity_error;
    if (!validate_top_level_field_identities(merged_schema, identity_error)) {
        const StructSchemaResolutionStatus status =
            identity_error.category == ErrorCategory::schema_unresolved
                ? StructSchemaResolutionStatus::duplicate_field_identity
                : StructSchemaResolutionStatus::malformed;
        return make_base_failure(export_index, status, std::move(identity_error));
    }

    BaseResolution result;
    result.ok = true;
    result.export_index = export_index;
    result.schema = std::move(merged_schema);
    return result;
}

/** Resolves one raw package reference to a local base struct schema. */
BaseResolution resolve_base_reference(const Package& package, std::int32_t object_reference) {
    std::uint32_t export_index = 0U;
    BaseResolution failure;
    if (!classify_struct_reference(package, object_reference, export_index, failure)) {
        return failure;
    }
    std::vector<std::uint32_t> active;
    return resolve_base_export(package, export_index, active);
}

} // namespace

StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference) {
    BaseResolution root = resolve_base_reference(package, object_reference);
    if (!root.ok) {
        StructSchemaResolution result = make_failure(root.status, std::move(root.error));
        result.export_index = root.export_index;
        return result;
    }

    std::vector<GraphEntry> entries;
    GraphEntry root_entry;
    root_entry.export_index = root.export_index;
    root_entry.schema = std::move(root.schema);
    entries.push_back(std::move(root_entry));
    std::map<std::uint32_t, std::size_t> entry_by_export;
    entry_by_export.emplace(root.export_index, 0U);

    for (std::size_t entry_index = 0U; entry_index < entries.size(); ++entry_index) {
        const std::uint32_t node_count =
            static_cast<std::uint32_t>(entries[entry_index].schema.nodes.size());
        for (std::uint32_t node_index = 0U; node_index < node_count; ++node_index) {
            const lu_schema_node_info info = entries[entry_index].schema.nodes[node_index].info;
            if (info.property_kind !=
                static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT)) {
                continue;
            }
            const std::uint32_t owner_export = entries[entry_index].export_index;
            if (info.has_object_ref == 0U || info.object_ref == 0) {
                StructSchemaResolution failure = make_failure(
                    StructSchemaResolutionStatus::null_reference,
                    unresolved_error("Nested StructProperty schema node " +
                                     std::to_string(node_index) + " in export " +
                                     std::to_string(owner_export) +
                                     " has no local UScriptStruct reference"));
                failure.export_index = root.export_index;
                return failure;
            }
            std::uint32_t target_export = 0U;
            BaseResolution target;
            const bool classified =
                classify_struct_reference(package, info.object_ref, target_export, target);
            if (classified && entry_by_export.find(target_export) == entry_by_export.end()) {
                std::vector<std::uint32_t> active;
                target = resolve_base_export(package, target_export, active);
            } else if (classified) {
                target.ok = true;
                target.export_index = target_export;
            }
            if (!target.ok) {
                const ErrorCategory category = is_unsupported_category(target.error.category)
                                                   ? target.error.category
                                                   : ErrorCategory::schema_unresolved;
                const std::string target_message =
                    target.error.message.empty() ? "nested struct resolution failed"
                                                 : target.error.message;
                Error error = make_error(category,
                                         "Nested StructProperty schema node " +
                                             std::to_string(node_index) + " in export " +
                                             std::to_string(owner_export) + " failed: " +
                                             target_message,
                                         GSection);
                if (!target.error.path.empty()) {
                    error.path = target.error.path;
                }
                StructSchemaResolution failure = make_failure(target.status, std::move(error));
                failure.export_index = root.export_index;
                return failure;
            }
            if (entry_by_export.find(target_export) == entry_by_export.end()) {
                GraphEntry entry;
                entry.export_index = target_export;
                entry.schema = std::move(target.schema);
                const std::size_t new_index = entries.size();
                entries.push_back(std::move(entry));
                entry_by_export.emplace(target_export, new_index);
            }
            NestedStructBinding binding;
            binding.schema_node_index = node_index;
            binding.target_export_index = target_export;
            entries[entry_index].nested_bindings.push_back(binding);
        }
    }

    StructSchemaResolution result;
    result.status = StructSchemaResolutionStatus::resolved;
    result.export_index = root.export_index;
    result.schema = std::move(entries[0].schema);
    result.nested_bindings = std::move(entries[0].nested_bindings);
    result.nested_structs.reserve(entries.size() - 1U);
    for (std::size_t index = 1U; index < entries.size(); ++index) {
        ResolvedNestedStructSchema nested;
        nested.export_index = entries[index].export_index;
        nested.schema = std::move(entries[index].schema);
        nested.nested_bindings = std::move(entries[index].nested_bindings);
        result.nested_structs.push_back(std::move(nested));
    }
    result.error.category = ErrorCategory::none;
    result.error.message.clear();
    return result;
}

} // namespace libuasset
