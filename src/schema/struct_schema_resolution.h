// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "schema/schema_list.h"

namespace libuasset {

/** Package-qualified identity of one schema export (local packages use id zero). */
struct StructSchemaKey {
    /** Immutable package identity; zero identifies the local resolution package. */
    std::uint64_t package_id = 0U;
    /** Export table index within the package owning the export. */
    std::uint32_t export_index = 0U;

    friend bool operator==(const StructSchemaKey& left, const StructSchemaKey& right) = default;
    friend bool operator<(const StructSchemaKey& left, const StructSchemaKey& right) {
        if (left.package_id != right.package_id) {
            return left.package_id < right.package_id;
        }
        return left.export_index < right.export_index;
    }
};

/** Outcome category of resolving a package object reference to a UScriptStruct schema. */
enum class StructSchemaResolutionStatus {
    /** The reference resolved to a UScriptStruct export and its schema decoded. */
    resolved,
    /** The reference was package index zero (null). */
    null_reference,
    /** The raw package index lies outside the export and import tables. */
    out_of_range,
    /** The reference targets an import whose schema belongs to another package. */
    imported_reference,
    /** A local export exists but its class is not an exact /Script/CoreUObject.ScriptStruct. */
    not_script_struct,
    /** A local export exists but its class is neither UClass nor UScriptStruct. */
    not_class_or_struct,
    /** The local struct inherits through a SuperStruct chain that could not be resolved. */
    inherited_schema,
    /** The local struct SuperStruct chain contains a cycle. */
    inheritance_cycle,
    /** The local struct SuperStruct chain exceeds the supported depth. */
    inheritance_depth_exceeded,
    /** A schema list contains duplicate top-level property field identities. */
    duplicate_field_identity,
    /** The local struct layout is legacy/pre-FProperties or otherwise unsupported. */
    unsupported_layout,
    /** The local struct payload or schema list is malformed. */
    malformed,
    /** An imported reference names a package absent from the external context. */
    package_missing,
    /** An imported reference names no unique local export in its containing package. */
    export_missing,
    /** Multiple local exports in an external package resolved to the imported path. */
    export_ambiguous,
    /** The import outer chain is malformed or out of range. */
    import_chain_malformed,
    /** The import outer chain contains a cycle. */
    import_chain_cycle,
    /** Resolved schema nodes exceed the configured per-resolution budget. */
    schema_node_budget_exceeded,
    /** Nesting exceeds the configured depth budget. */
    nesting_depth_exceeded
};

/** One registered external package looked up by package path. */
struct RegisteredSchemaPackage {
    /** Immutable package identity assigned by the context. */
    std::uint64_t id = 0U;
    /** Borrowed package owned by the caller and kept alive while registered. */
    const Package* package = nullptr;
    /** Caller-supplied package path spelling retained for diagnostics. */
    std::string path;
    /** Opaque borrowed caller handle used for public provenance access. */
    const void* handle = nullptr;
};

/** Default maximum total effective schema nodes in one resolution. */
inline constexpr std::size_t GDefaultSchemaNodeBudget = 65536U;
/** Default maximum nested schema/validation and inheritance depth. */
inline constexpr std::size_t GDefaultSchemaDepthBudget = 64U;

/** Configurable budgets applied to one schema resolution. */
struct SchemaResolutionBudgets {
    /** Maximum total effective schema nodes in one resolved graph. */
    std::size_t max_schema_nodes = GDefaultSchemaNodeBudget;
    /** Maximum nested StructProperty schema/validation depth. */
    std::size_t max_nesting_depth = GDefaultSchemaDepthBudget;
    /** Maximum SuperStruct inheritance chain depth. */
    std::size_t max_inheritance_depth = GDefaultSchemaDepthBudget;
};

/**
 * Environment supplying external package lookup and resolution budgets.
 */
class SchemaResolutionEnvironment {
  public:
    virtual ~SchemaResolutionEnvironment() = default;

    /**
     * Finds one registered package by canonical package path.
     *
     * @param package_path Import-resolved package path.
     * @return Registered package entry, or nullptr when absent.
     */
    virtual const RegisteredSchemaPackage*
    find_schema_package(std::string_view package_path) const = 0;

    /** Returns the budgets applied to this resolution. */
    virtual const SchemaResolutionBudgets& schema_resolution_budgets() const noexcept = 0;
};

/** Binding from one StructProperty schema node to a resolved struct export. */
struct NestedStructBinding {
    /** Index of the StructProperty node in the owning schema node array. */
    std::uint32_t schema_node_index = 0U;
    /** Export index of the referenced UScriptStruct in its owning package. */
    std::uint32_t target_export_index = 0U;
    /** Package identity owning target_export_index. */
    std::uint64_t target_package_id = 0U;
    /** Package path spelling for the target schema package. */
    std::string target_package_path;
};

/** One resolved nested ScriptStruct schema reachable from the root struct. */
struct ResolvedNestedStructSchema {
    /** Export index of the nested UScriptStruct in its owning package. */
    std::uint32_t export_index = 0U;
    /** Package identity owning export_index. */
    std::uint64_t package_id = 0U;
    /** Package path spelling retained for provenance diagnostics. */
    std::string package_path;
    /** Package owning the schema export and its decoded names. */
    const Package* source_package = nullptr;
    /** Fully merged inherited schema property list for the nested struct. */
    ParsedSchemaList schema;
    /** Per-node schema package pointers aligned with schema.nodes. */
    std::vector<const Package*> node_packages;
    /** Per-node schema package path spellings aligned with schema.nodes. */
    std::vector<std::string> node_package_paths;
    /** Nested StructProperty bindings for nodes in this schema. */
    std::vector<NestedStructBinding> nested_bindings;
};

/** Owned result of resolving one package object reference to a UScriptStruct schema. */
struct StructSchemaResolution {
    /** Resolution outcome. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Resolved root export index when the reference identifies an export. */
    std::uint32_t export_index = 0U;
    /** Package identity owning export_index. */
    std::uint64_t package_id = 0U;
    /** Package path spelling for the root schema package. */
    std::string package_path;
    /** Package owning the root schema export and its decoded names. */
    const Package* source_package = nullptr;
    /** Decoded root schema property list including inherited fields when status is resolved. */
    ParsedSchemaList schema;
    /** Per-node schema package pointers aligned with schema.nodes. */
    std::vector<const Package*> node_packages;
    /** Per-node schema package path spellings aligned with schema.nodes. */
    std::vector<std::string> node_package_paths;
    /** Nested StructProperty bindings for nodes in schema. */
    std::vector<NestedStructBinding> nested_bindings;
    /** Resolved schemas for nested struct exports excluding the root export. */
    std::vector<ResolvedNestedStructSchema> nested_structs;
    /** Configured nested validation depth limit used for this resolution. */
    std::size_t nesting_depth_limit = 64U;
    /** Diagnostic error when status is not resolved; category maps to public uasset_status. */
    Error error;
};

/**
 * Resolves a package-local UScriptStruct object reference and its local dependencies.
 *
 * Equivalent to resolve_script_struct_schema with a NULL environment: imported
 * references are not followed across packages and fail closed exactly as the
 * package-local resolver always has.
 *
 * @param package Package supplying tables, versions and payload bytes.
 * @param object_reference Raw package index (positive export, negative import, zero null).
 * @return Resolution outcome with an owned schema graph on success or a diagnostic error.
 */
StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference);

/**
 * Resolves a UScriptStruct object reference with optional external package schema lookup.
 *
 * Local exports and local inheritance are decoded from package. Imported
 * references resolve their import outer chain to a containing package path and
 * exact object path, then require one unique local export in that external
 * package when environment is non-NULL. Each schema node retains the owning
 * schema package independently from the value payload package. Cycles,
 * budgets, ambiguous exports and missing packages/exports fail closed with
 * structured diagnostics and no partial result.
 *
 * @param package Package containing the raw reference (the local schema source).
 * @param object_reference Raw package index in package.
 * @param environment Optional external package environment; NULL keeps local-only behavior.
 * @return Resolution outcome with owned graph and per-node package provenance.
 */
StructSchemaResolution resolve_script_struct_schema(const Package& package,
                                                    std::int32_t object_reference,
                                                    const SchemaResolutionEnvironment* environment);

} // namespace libuasset
