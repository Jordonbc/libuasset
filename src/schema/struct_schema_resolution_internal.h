// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/error.h"
#include "schema/schema_list.h"
#include "schema/struct_schema_resolution.h"

namespace libuasset::struct_schema_detail {

constexpr const char* GSection = "struct-schema-resolution";
constexpr const char* GScriptStructClassName = "ScriptStruct";
constexpr const char* GScriptStructPath = "/Script/CoreUObject.ScriptStruct";
constexpr std::size_t GMaxImportChainDepth = 1024U;

/** Package identity plus borrowed package pointer and diagnostic path spelling. */
struct SchemaPackageRef {
    /** Immutable package identity; local packages use zero. */
    std::uint64_t id = 0U;
    /** Package supplying tables and schema payload. */
    const Package* package = nullptr;
    /** Caller/package path spelling for provenance and diagnostics. */
    std::string path;
    /** Export index in package that declared the associated schema node. */
    std::uint32_t export_index = 0U;
    /** SuperStruct inheritance depth of the associated schema node (0 = root). */
    std::uint32_t inheritance_depth = 0U;
    /** Opaque borrowed caller handle when known, for public provenance APIs. */
    const void* handle = nullptr;
};

/** Which UStruct-family export kinds a base schema resolution accepts. */
enum class SchemaExportKind {
    /** Accept only exact /Script/CoreUObject.ScriptStruct exports. */
    script_struct,
    /** Accept UClass, BlueprintGeneratedClass and UScriptStruct exports. */
    class_or_struct
};

/** Internal result of decoding one struct export with inherited fields merged. */
struct BaseResolution {
    /** True when a complete schema is available. */
    bool ok = false;
    /** Package owning the resolved export. */
    SchemaPackageRef package;
    /** Export index inside package. */
    std::uint32_t export_index = 0U;
    /** Merged schema property list when ok is true. */
    ParsedSchemaList schema;
    /** Per-node schema package references aligned with schema.nodes. */
    std::vector<SchemaPackageRef> node_sources;
    /** Failure status when ok is false. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Diagnostic failure when ok is false. */
    Error error;
};

/** Result of resolving one raw struct reference to a qualified export key. */
struct ResolvedReference {
    /** True when the reference identified a schema export. */
    bool ok = false;
    /** Package owning the referenced export. */
    SchemaPackageRef package;
    /** Export index in package. */
    std::uint32_t export_index = 0U;
    /** Failure status when ok is false. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Diagnostic failure when ok is false. */
    Error error;
};

/** Builds a structured schema-unresolved error in this section. */
inline Error unresolved_error(const std::string& message) {
    return make_error(ErrorCategory::schema_unresolved, message, GSection);
}

/** Builds a non-success base-resolution result. */
inline BaseResolution make_base_failure(std::uint32_t export_index,
                                        StructSchemaResolutionStatus status, Error error) {
    BaseResolution result;
    result.export_index = export_index;
    result.status = status;
    result.error = std::move(error);
    return result;
}

/** Returns true for error categories meaning the struct layout is unsupported. */
inline bool is_unsupported_category(ErrorCategory category) noexcept {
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

/** Returns an export label including package provenance only for external packages. */
inline std::string export_label(const SchemaPackageRef& package, std::uint32_t export_index) {
    std::string label = "UScriptStruct export " + std::to_string(export_index);
    if (package.id != 0U && !package.path.empty()) {
        label += " in " + package.path;
    }
    return label;
}

/** Resolves one raw reference in its owning package to a qualified schema export. */
ResolvedReference resolve_reference(const Package& package, const SchemaPackageRef& current,
                                    std::int32_t object_reference,
                                    const SchemaResolutionEnvironment* environment);

/** Merges parent fields before child fields while preserving tree links and provenance. */
bool merge_schema_lists(const ParsedSchemaList& inherited, const ParsedSchemaList& child,
                        ParsedSchemaList& out, std::vector<SchemaPackageRef>& out_sources,
                        const std::vector<SchemaPackageRef>& inherited_sources,
                        const std::vector<SchemaPackageRef>& child_sources, Error& error);

/** Validates unique top-level field identities across all source packages. */
bool validate_top_level_field_identities(const ParsedSchemaList& schema,
                                         const std::vector<SchemaPackageRef>& node_sources,
                                         Error& error);

/** Resolves one schema export recursively through its SuperStruct chain. */
BaseResolution resolve_base_export_kind(const SchemaResolutionEnvironment* environment,
                                        const SchemaResolutionBudgets& budgets,
                                        std::map<StructSchemaKey, BaseResolution>& base_cache,
                                        std::vector<StructSchemaKey>& active,
                                        const SchemaPackageRef& package, std::uint32_t export_index,
                                        SchemaExportKind kind);

/** Resolves one struct export recursively through its SuperStruct chain. */
BaseResolution resolve_base_export(const SchemaResolutionEnvironment* environment,
                                   const SchemaResolutionBudgets& budgets,
                                   std::map<StructSchemaKey, BaseResolution>& base_cache,
                                   std::vector<StructSchemaKey>& active,
                                   const SchemaPackageRef& package, std::uint32_t export_index);

/** Resolves one raw root reference to a base schema export of the requested kind. */
BaseResolution resolve_root_base_kind(const Package& package, const SchemaPackageRef& root_package,
                                      std::int32_t object_reference,
                                      const SchemaResolutionEnvironment* environment,
                                      const SchemaResolutionBudgets& budgets,
                                      SchemaExportKind kind);

/** Fully resolved nested schema entry in a parameterized schema graph. */
struct ResolvedSchemaGraphNested {
    /** Export index of the nested UScriptStruct in its owning package. */
    std::uint32_t export_index = 0U;
    /** Package identity owning export_index. */
    std::uint64_t package_id = 0U;
    /** Package path spelling retained for provenance diagnostics. */
    std::string package_path;
    /** Package owning the schema export and its decoded names. */
    const Package* source_package = nullptr;
    /** Opaque borrowed public package handle when known. */
    const void* source_handle = nullptr;
    /** Fully merged inherited schema property list for the nested struct. */
    ParsedSchemaList schema;
    /** Per-node source package provenance aligned with schema.nodes. */
    std::vector<SchemaPackageRef> node_sources;
    /** Nested StructProperty bindings for nodes in this schema. */
    std::vector<NestedStructBinding> bindings;
};

/** Shared parameterized schema graph result used by class and struct resolution. */
struct SchemaGraphResult {
    /** True when the complete graph resolved successfully. */
    bool ok = false;
    /** True when the root base schema resolved (even if nested graph failed). */
    bool root_ok = false;
    /** Structured failure status when ok is false. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Structured diagnostic when ok is false. */
    Error error;
    /** Package owning the resolved root export. */
    SchemaPackageRef root_package;
    /** Export index of the resolved root export. */
    std::uint32_t root_export_index = 0U;
    /** Merged effective root schema property list. */
    ParsedSchemaList root_schema;
    /** Per-node source package provenance aligned with root_schema.nodes. */
    std::vector<SchemaPackageRef> root_node_sources;
    /** Nested StructProperty bindings for root schema nodes. */
    std::vector<NestedStructBinding> root_bindings;
    /** Budgets applied to this resolution. */
    SchemaResolutionBudgets budgets;
    /** Resolved nested struct schemas excluding the root export. */
    std::vector<ResolvedSchemaGraphNested> nested_structs;
};

/**
 * Resolves one root schema export and its nested StructProperty graph.
 *
 * @param package Package containing the raw root reference and local tables.
 * @param object_reference Raw root package index.
 * @param root_package Local root package descriptor including caller handle.
 * @param environment Optional external schema environment.
 * @param budgets Budgets applied to the resolution.
 * @param root_kind Accepted root export kind.
 * @param section Diagnostic section for graph-generated errors.
 * @return Shared graph result with provenance and nested schema entries.
 */
SchemaGraphResult resolve_schema_graph(const Package& package, std::int32_t object_reference,
                                       const SchemaPackageRef& root_package,
                                       const SchemaResolutionEnvironment* environment,
                                       const SchemaResolutionBudgets& budgets,
                                       SchemaExportKind root_kind, const char* section);

/** Resolves one raw root reference to a base struct schema. */
BaseResolution resolve_root_base(const Package& package, const SchemaPackageRef& root_package,
                                 std::int32_t object_reference,
                                 const SchemaResolutionEnvironment* environment,
                                 const SchemaResolutionBudgets& budgets);

} // namespace libuasset::struct_schema_detail
