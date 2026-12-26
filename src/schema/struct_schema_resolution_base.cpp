#include "schema/struct_schema_resolution_internal.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "objects/native_object.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

namespace libuasset::struct_schema_detail {
namespace {

/** Pops one inheritance-chain key when a recursive resolution scope exits. */
struct ActiveKeyGuard {
    /** Active inheritance stack being guarded. */
    std::vector<StructSchemaKey>& active;
    /** Removes the most recently pushed key. */
    ~ActiveKeyGuard() {
        active.pop_back();
    }
};

/** Maps a child schema node index into the merged node array. */
bool map_child_index(std::uint32_t old_index, std::uint32_t base, std::uint32_t child_size,
                     std::uint32_t& out) noexcept {
    if (old_index == UASSET_SCHEMA_NO_INDEX) {
        out = UASSET_SCHEMA_NO_INDEX;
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

/** Returns a field NameRef's base text resolved in its owning package. */
bool resolve_name_base_text(const Package& package, const NameRef& reference, std::string& out) {
    const NameEntry* entry = package.names.get(reference.index);
    if (entry == nullptr) {
        return false;
    }
    out = entry->name.to_utf8();
    return true;
}

/** Folds ASCII letters to lowercase for package-independent name identity. */
std::string fold_ascii_name(std::string_view text) {
    std::string folded;
    folded.reserve(text.size());
    for (const char byte : text) {
        if (byte >= 'A' && byte <= 'Z') {
            folded.push_back(static_cast<char>(byte + ('a' - 'A')));
        } else {
            folded.push_back(byte);
        }
    }
    return folded;
}

} // namespace

/**
 * Validates top-level field identities in one schema list.
 *
 * Within one owning package raw NameRef index/number pairs are compared
 * exactly. When inherited fields originate from different packages their
 * resolved base name text and number are compared.
 */
bool validate_top_level_field_identities(const ParsedSchemaList& schema,
                                         const std::vector<SchemaPackageRef>& node_sources,
                                         Error& error) {
    if (schema.nodes.empty()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Schema list has no synthetic root node", GSection);
        return false;
    }
    if (node_sources.size() != schema.nodes.size()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Schema node package provenance is incomplete", GSection);
        return false;
    }
    bool same_package = true;
    for (std::size_t index = 1U; index < node_sources.size(); ++index) {
        if (node_sources[index].package != node_sources[0].package ||
            node_sources[index].id != node_sources[0].id) {
            same_package = false;
            break;
        }
    }
    std::set<std::pair<std::int32_t, std::int32_t>> seen_raw;
    std::set<std::pair<std::string, std::int32_t>> seen_text;
    std::uint32_t child = schema.nodes[0].info.first_child;
    std::size_t visited = 0U;
    while (child != UASSET_SCHEMA_NO_INDEX) {
        if (child >= schema.nodes.size() || visited >= schema.nodes.size()) {
            error = make_error(ErrorCategory::malformed_property,
                               "Schema list tree links are malformed", GSection);
            return false;
        }
        ++visited;
        const SchemaNodeRecord& record = schema.nodes[child];
        if (record.info.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_FIELD)) {
            if (same_package) {
                const std::pair<std::int32_t, std::int32_t> identity{record.info.name.index,
                                                                     record.info.name.number};
                if (!seen_raw.emplace(identity).second) {
                    error = unresolved_error(
                        "Schema list contains duplicate top-level field identity " +
                        std::to_string(record.info.name.index) + "_" +
                        std::to_string(record.info.name.number));
                    return false;
                }
            } else {
                std::string base;
                const libuasset::NameRef field_name{record.info.name.index,
                                                    record.info.name.number};
                if (!resolve_name_base_text(*node_sources[child].package, field_name, base)) {
                    error = make_error(ErrorCategory::malformed_property,
                                       "Schema field name reference is out of range", GSection);
                    return false;
                }
                const std::pair<std::string, std::int32_t> identity{fold_ascii_name(base),
                                                                    record.info.name.number};
                if (!seen_text.emplace(identity).second) {
                    const std::string duplicate =
                        record.info.name.number == 0
                            ? base
                            : base + "_" + std::to_string(record.info.name.number);
                    error = unresolved_error(
                        "Schema list contains duplicate top-level field identity " + duplicate);
                    return false;
                }
            }
        }
        child = record.info.next_sibling;
    }
    return true;
}

/** Merges inherited parent fields before child fields while preserving tree links. */
bool merge_schema_lists(const ParsedSchemaList& inherited, const ParsedSchemaList& child,
                        ParsedSchemaList& out, std::vector<SchemaPackageRef>& out_sources,
                        const std::vector<SchemaPackageRef>& inherited_sources,
                        const std::vector<SchemaPackageRef>& child_sources, Error& error) {
    if (inherited.nodes.empty() || child.nodes.empty()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Cannot merge a schema list without a synthetic root", GSection);
        return false;
    }
    if (inherited_sources.size() != inherited.nodes.size() ||
        child_sources.size() != child.nodes.size()) {
        error = make_error(ErrorCategory::malformed_property,
                           "Schema node package provenance is incomplete", GSection);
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
    if (child_node_count > 1U && base64 + static_cast<std::uint64_t>(child_node_count - 1U) >
                                     static_cast<std::uint64_t>(UINT32_MAX)) {
        error = make_error(ErrorCategory::malformed_property,
                           "Merged schema node count exceeds supported bounds", GSection);
        return false;
    }

    out.nodes.clear();
    out_sources.clear();
    out.nodes.reserve(inherited.nodes.size() + child.nodes.size() - 1U);
    out_sources.reserve(inherited_sources.size() + child_sources.size() - 1U);
    for (std::size_t index = 0U; index < inherited.nodes.size(); ++index) {
        out.nodes.push_back(inherited.nodes[index]);
        SchemaPackageRef inherited_source = inherited_sources[index];
        ++inherited_source.inheritance_depth;
        out_sources.push_back(std::move(inherited_source));
    }
    for (std::size_t index = 1U; index < child.nodes.size(); ++index) {
        SchemaNodeRecord record = child.nodes[index];
        std::uint32_t mapped = UASSET_SCHEMA_NO_INDEX;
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
        out_sources.push_back(child_sources[index]);
    }
    out.consumed = inherited.consumed + child.consumed;

    const uasset_schema_node_info parent_root = inherited.nodes[0].info;
    const uasset_schema_node_info child_root = child.nodes[0].info;
    if (static_cast<std::uint64_t>(parent_root.property_count) + child_root.property_count >
            static_cast<std::uint64_t>(UINT32_MAX) ||
        static_cast<std::uint64_t>(parent_root.child_count) + child_root.child_count >
            static_cast<std::uint64_t>(UINT32_MAX)) {
        error = make_error(ErrorCategory::malformed_property,
                           "Merged schema root counts exceed supported bounds", GSection);
        return false;
    }

    uasset_schema_node_info& root = out.nodes[0].info;
    root.property_count = parent_root.property_count + child_root.property_count;
    root.child_count = parent_root.child_count + child_root.child_count;
    root.byte_size = parent_root.byte_size + child_root.byte_size;
    root.byte_offset = 0U;

    if (child_root.first_child != UASSET_SCHEMA_NO_INDEX) {
        std::uint32_t mapped_child_first = UASSET_SCHEMA_NO_INDEX;
        if (!map_child_index(child_root.first_child, base, child_node_count, mapped_child_first)) {
            error = make_error(ErrorCategory::malformed_property,
                               "Child schema root first-child link is malformed", GSection);
            return false;
        }
        if (parent_root.first_child == UASSET_SCHEMA_NO_INDEX || parent_root.child_count == 0U) {
            root.first_child = mapped_child_first;
        } else {
            std::uint32_t last = parent_root.first_child;
            std::uint32_t steps = 0U;
            while (last < out.nodes.size() &&
                   out.nodes[last].info.next_sibling != UASSET_SCHEMA_NO_INDEX) {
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

namespace {

/** Wraps an inherited-parent failure while preserving structured external failures. */
StructSchemaResolutionStatus map_parent_failure_status(StructSchemaResolutionStatus status) {
    switch (status) {
    case StructSchemaResolutionStatus::not_class_or_struct:
    case StructSchemaResolutionStatus::inheritance_cycle:
    case StructSchemaResolutionStatus::inheritance_depth_exceeded:
    case StructSchemaResolutionStatus::duplicate_field_identity:
    case StructSchemaResolutionStatus::unsupported_layout:
    case StructSchemaResolutionStatus::package_missing:
    case StructSchemaResolutionStatus::export_missing:
    case StructSchemaResolutionStatus::export_ambiguous:
    case StructSchemaResolutionStatus::import_chain_malformed:
    case StructSchemaResolutionStatus::import_chain_cycle:
    case StructSchemaResolutionStatus::schema_node_budget_exceeded:
    case StructSchemaResolutionStatus::nesting_depth_exceeded:
        return status;
    default:
        return StructSchemaResolutionStatus::inherited_schema;
    }
}

} // namespace

BaseResolution resolve_base_export_kind(const SchemaResolutionEnvironment* environment,
                                        const SchemaResolutionBudgets& budgets,
                                        std::map<StructSchemaKey, BaseResolution>& base_cache,
                                        std::vector<StructSchemaKey>& active,
                                        const SchemaPackageRef& package, std::uint32_t export_index,
                                        SchemaExportKind kind) {
    const StructSchemaKey key{package.id, export_index};
    for (const StructSchemaKey& active_key : active) {
        if (active_key == key) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inheritance_cycle,
                unresolved_error(export_label(package, export_index) +
                                 " SuperStruct inheritance chain contains a cycle"));
        }
    }
    if (active.size() >= budgets.max_inheritance_depth) {
        BaseResolution failure = make_base_failure(
            export_index, StructSchemaResolutionStatus::inheritance_depth_exceeded,
            unresolved_error(export_label(package, export_index) +
                             " SuperStruct inheritance depth exceeds the supported limit"));
        failure.error.limit = std::to_string(budgets.max_inheritance_depth);
        return failure;
    }
    const std::map<StructSchemaKey, BaseResolution>::const_iterator cached = base_cache.find(key);
    if (cached != base_cache.end()) {
        return cached->second;
    }
    if (package.package == nullptr || export_index >= package.package->exports.entries().size()) {
        return make_base_failure(
            export_index, StructSchemaResolutionStatus::out_of_range,
            unresolved_error(export_label(package, export_index) + " is out of range"));
    }
    const Package& source = *package.package;
    active.push_back(key);
    const ActiveKeyGuard guard{active};

    const ExportEntry& entry = source.exports.entries()[export_index];
    if (kind == SchemaExportKind::script_struct) {
        if (!is_exact_core_uobject_class(source, entry.class_index, GScriptStructClassName)) {
            Error error = make_error(ErrorCategory::schema_unresolved,
                                     "Local export " + std::to_string(export_index) +
                                         " is not an exact " + GScriptStructPath + " export",
                                     GSection);
            error.path = GScriptStructPath;
            return make_base_failure(export_index, StructSchemaResolutionStatus::not_script_struct,
                                     std::move(error));
        }
    } else {
        const bool supported_class =
            entry.class_index == 0 ||
            is_exact_core_uobject_class(source, entry.class_index, GScriptStructClassName) ||
            is_exact_core_uobject_class(source, entry.class_index, "Class") ||
            is_exact_native_class(source, entry.class_index, "/Script/Engine",
                                  "BlueprintGeneratedClass");
        if (!supported_class) {
            Error error = make_error(ErrorCategory::schema_unresolved,
                                     "Local export " + std::to_string(export_index) +
                                         " is not an exact UClass or UScriptStruct export",
                                     GSection);
            error.path = GScriptStructPath;
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::not_class_or_struct, std::move(error));
        }
    }

    ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(source, export_index, nullptr, false);
    if (!decoded) {
        Error error = decoded.error();
        const char* schema_label =
            kind == SchemaExportKind::script_struct ? "UScriptStruct" : "UStruct-family";
        if (error.message.empty()) {
            error.message = std::string(schema_label) + " schema decode failed";
        } else {
            error.message = std::string(schema_label) + " schema decode failed: " + error.message;
        }
        if (error.section.empty()) {
            error.section = GSection;
        }
        if (error.category == ErrorCategory::malformed_property &&
            error.section == "native-object" && error.path == "UStruct SuperStruct") {
            const ErrorCategory category = is_unsupported_category(error.category)
                                               ? error.category
                                               : ErrorCategory::schema_unresolved;
            return make_base_failure(export_index, StructSchemaResolutionStatus::inherited_schema,
                                     make_error(category, error.message, GSection));
        }
        const bool unsupported = is_unsupported_category(error.category);
        return make_base_failure(export_index,
                                 unsupported ? StructSchemaResolutionStatus::unsupported_layout
                                             : StructSchemaResolutionStatus::malformed,
                                 std::move(error));
    }
    if (kind == SchemaExportKind::class_or_struct &&
        decoded->info.kind != static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_CLASS) &&
        decoded->info.kind != static_cast<std::uint32_t>(UASSET_NATIVE_OBJECT_STRUCT)) {
        return make_base_failure(export_index, StructSchemaResolutionStatus::not_class_or_struct,
                                 make_error(ErrorCategory::schema_unresolved,
                                            "Export " + std::to_string(export_index) +
                                                " is not a UClass or UScriptStruct native object",
                                            GSection));
    }
    if (decoded->info.has_schema_list == 0U) {
        return make_base_failure(
            export_index, StructSchemaResolutionStatus::malformed,
            make_error(ErrorCategory::malformed_property,
                       "UScriptStruct export did not yield a schema property list", GSection));
    }

    ParsedSchemaList child_schema = std::move(decoded->schema);
    SchemaPackageRef child_node_source;
    child_node_source.id = package.id;
    child_node_source.package = package.package;
    child_node_source.path = package.path;
    child_node_source.export_index = export_index;
    child_node_source.inheritance_depth = 0U;
    child_node_source.handle = package.handle;
    std::vector<SchemaPackageRef> child_sources(child_schema.nodes.size(), child_node_source);
    ParsedSchemaList merged_schema;
    std::vector<SchemaPackageRef> merged_sources;
    if (decoded->info.super_struct != 0) {
        const std::int32_t super_reference = static_cast<std::int32_t>(decoded->info.super_struct);
        ResolvedReference parent_ref;
        const std::int32_t export_count =
            static_cast<std::int32_t>(source.exports.entries().size());
        const std::int32_t import_count =
            static_cast<std::int32_t>(source.imports.entries().size());
        const PackageIndexClassification super_class =
            classify_package_index(super_reference, export_count, import_count);
        if (!super_class.valid || super_class.kind == PackageIndexKind::null_reference) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct reference " + std::to_string(super_reference) +
                                 " is not a valid local export reference"));
        }
        if (super_class.kind == PackageIndexKind::imported_reference && environment == nullptr) {
            return make_base_failure(
                export_index, StructSchemaResolutionStatus::inherited_schema,
                unresolved_error("UScriptStruct export " + std::to_string(export_index) +
                                 " SuperStruct reference is imported; package-local schema "
                                 "resolution cannot resolve cross-package inheritance"));
        }
        if (super_class.kind == PackageIndexKind::local_export && super_class.resolved_index >= 0) {
            parent_ref.ok = true;
            parent_ref.package = package;
            parent_ref.export_index = static_cast<std::uint32_t>(super_class.resolved_index);
        } else {
            parent_ref = resolve_reference(source, package, super_reference, environment);
        }
        if (!parent_ref.ok) {
            StructSchemaResolutionStatus status = map_parent_failure_status(parent_ref.status);
            const ErrorCategory category = is_unsupported_category(parent_ref.error.category)
                                               ? parent_ref.error.category
                                               : ErrorCategory::schema_unresolved;
            const std::string parent_message = parent_ref.error.message.empty()
                                                   ? "parent schema resolution failed"
                                                   : parent_ref.error.message;
            Error error = make_error(category,
                                     "UScriptStruct export " + std::to_string(export_index) +
                                         " SuperStruct parent failed: " + parent_message,
                                     GSection);
            if (!parent_ref.error.path.empty()) {
                error.path = parent_ref.error.path;
            }
            if (!parent_ref.error.limit.empty()) {
                error.limit = parent_ref.error.limit;
            }
            return make_base_failure(export_index, status, std::move(error));
        }
        BaseResolution parent =
            resolve_base_export_kind(environment, budgets, base_cache, active, parent_ref.package,
                                     parent_ref.export_index, kind);
        if (!parent.ok) {
            StructSchemaResolutionStatus status = map_parent_failure_status(parent.status);
            const ErrorCategory category = is_unsupported_category(parent.error.category)
                                               ? parent.error.category
                                               : ErrorCategory::schema_unresolved;
            const std::string parent_message = parent.error.message.empty()
                                                   ? "parent schema resolution failed"
                                                   : parent.error.message;
            Error error = make_error(category,
                                     "UScriptStruct export " + std::to_string(export_index) +
                                         " SuperStruct parent export " +
                                         std::to_string(parent_ref.export_index) +
                                         " failed: " + parent_message,
                                     GSection);
            if (!parent.error.path.empty()) {
                error.path = parent.error.path;
            }
            if (!parent.error.limit.empty()) {
                error.limit = parent.error.limit;
            }
            return make_base_failure(export_index, status, std::move(error));
        }
        Error merge_error;
        if (!merge_schema_lists(parent.schema, child_schema, merged_schema, merged_sources,
                                parent.node_sources, child_sources, merge_error)) {
            return make_base_failure(export_index, StructSchemaResolutionStatus::malformed,
                                     std::move(merge_error));
        }
    } else {
        merged_schema = std::move(child_schema);
        merged_sources = std::move(child_sources);
    }

    Error identity_error;
    if (!validate_top_level_field_identities(merged_schema, merged_sources, identity_error)) {
        const StructSchemaResolutionStatus status =
            identity_error.category == ErrorCategory::schema_unresolved
                ? StructSchemaResolutionStatus::duplicate_field_identity
                : StructSchemaResolutionStatus::malformed;
        return make_base_failure(export_index, status, std::move(identity_error));
    }

    BaseResolution result;
    result.ok = true;
    result.package = package;
    result.export_index = export_index;
    result.schema = std::move(merged_schema);
    result.node_sources = std::move(merged_sources);
    base_cache.emplace(key, result);
    return result;
}

BaseResolution resolve_base_export(const SchemaResolutionEnvironment* environment,
                                   const SchemaResolutionBudgets& budgets,
                                   std::map<StructSchemaKey, BaseResolution>& base_cache,
                                   std::vector<StructSchemaKey>& active,
                                   const SchemaPackageRef& package, std::uint32_t export_index) {
    return resolve_base_export_kind(environment, budgets, base_cache, active, package, export_index,
                                    SchemaExportKind::script_struct);
}

BaseResolution resolve_root_base_kind(const Package& package, const SchemaPackageRef& root_package,
                                      std::int32_t object_reference,
                                      const SchemaResolutionEnvironment* environment,
                                      const SchemaResolutionBudgets& budgets,
                                      SchemaExportKind kind) {
    ResolvedReference reference =
        resolve_reference(package, root_package, object_reference, environment);
    if (!reference.ok) {
        return make_base_failure(0U, reference.status, std::move(reference.error));
    }
    std::map<StructSchemaKey, BaseResolution> base_cache;
    std::vector<StructSchemaKey> active;
    return resolve_base_export_kind(environment, budgets, base_cache, active, reference.package,
                                    reference.export_index, kind);
}

BaseResolution resolve_root_base(const Package& package, const SchemaPackageRef& root_package,
                                 std::int32_t object_reference,
                                 const SchemaResolutionEnvironment* environment,
                                 const SchemaResolutionBudgets& budgets) {
    return resolve_root_base_kind(package, root_package, object_reference, environment, budgets,
                                  SchemaExportKind::script_struct);
}

} // namespace libuasset::struct_schema_detail
