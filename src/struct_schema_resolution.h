#pragma once

#include <cstdint>
#include <vector>

#include "error.h"
#include "package.h"
#include "schema_list.h"

namespace libuasset {

/** Outcome category of resolving a package object reference to a local UScriptStruct schema. */
enum class StructSchemaResolutionStatus {
    /** The reference resolved to a local UScriptStruct export and its schema decoded. */
    resolved,
    /** The reference was package index zero (null). */
    null_reference,
    /** The raw package index lies outside the export and import tables. */
    out_of_range,
    /** The reference targets an import whose schema belongs to another package. */
    imported_reference,
    /** A local export exists but its class is not an exact /Script/CoreUObject.ScriptStruct. */
    not_script_struct,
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
    malformed
};

/** Binding from one StructProperty schema node to a resolved local struct export. */
struct NestedStructBinding {
    /** Index of the StructProperty node in the owning schema node array. */
    std::uint32_t schema_node_index = 0U;
    /** Local export index of the referenced UScriptStruct. */
    std::uint32_t target_export_index = 0U;
};

/** One resolved nested local ScriptStruct schema reachable from the root struct. */
struct ResolvedNestedStructSchema {
    /** Local export index of the nested UScriptStruct. */
    std::uint32_t export_index = 0U;
    /** Fully merged inherited schema property list for the nested struct. */
    ParsedSchemaList schema;
    /** Nested StructProperty bindings for nodes in this schema. */
    std::vector<NestedStructBinding> nested_bindings;
};

/** Owned result of resolving one package object reference to a local UScriptStruct schema. */
struct StructSchemaResolution {
    /** Resolution outcome. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Resolved local export index when the reference identifies a local export. */
    std::uint32_t export_index = 0U;
    /** Decoded root schema property list including inherited fields when status is resolved. */
    ParsedSchemaList schema;
    /** Nested StructProperty bindings for nodes in schema. */
    std::vector<NestedStructBinding> nested_bindings;
    /** Resolved schemas for nested local struct exports excluding the root export. */
    std::vector<ResolvedNestedStructSchema> nested_structs;
    /** Diagnostic error when status is not resolved; category maps to public lu_status. */
    Error error;
};

/**
 * Resolves a package-local UScriptStruct object reference and its local dependencies.
 *
 * A direct local export reference whose class resolves to the exact
 * /Script/CoreUObject.ScriptStruct import chain is decoded. Local non-null
 * SuperStruct chains are resolved recursively, merged in property-chain order
 * with parent fields before child fields, and rejected on cycles, depth limit
 * violations, invalid parents and duplicate field identities. Imported struct
 * references are not followed across packages and fail closed with
 * schema_unresolved errors; inherited imported or non-ScriptStruct parents fail
 * with an inherited_schema diagnostic. Each StructProperty schema node with an
 * object reference resolves its package-local UScriptStruct target; self and
 * cyclic nested references are linked through export indices rather than
 * recursively copied. Byte order follows package.byte_swapped.
 *
 * @param package Package supplying tables, versions and payload bytes.
 * @param object_reference Raw package index (positive export, negative import, zero null).
 * @return Resolution outcome with an owned schema graph on success or a diagnostic error.
 */
StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference);

} // namespace libuasset
