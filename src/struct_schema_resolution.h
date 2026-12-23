#pragma once

#include <cstdint>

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
    /** The local struct inherits through a non-null SuperStruct whose schema is not resolved. */
    inherited_schema,
    /** The local struct layout is legacy/pre-FProperties or otherwise unsupported. */
    unsupported_layout,
    /** The local struct payload or schema list is malformed. */
    malformed
};

/** Owned result of resolving one package object reference to a local UScriptStruct schema. */
struct StructSchemaResolution {
    /** Resolution outcome. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Resolved local export index when the reference identifies a local export. */
    std::uint32_t export_index = 0U;
    /** Decoded schema property list when status is resolved. */
    ParsedSchemaList schema;
    /** Diagnostic error when status is not resolved; category maps to public lu_status. */
    Error error;
};

/**
 * Resolves a package-local UScriptStruct object reference and decodes its schema list.
 *
 * Only a direct local export reference whose export class resolves to the
 * exact /Script/CoreUObject.ScriptStruct import chain is decoded. Imported
 * struct references are not followed across packages, and a non-null
 * SuperStruct is reported as an incomplete inherited schema rather than
 * silently returning only the immediate property list. The schema decode is a
 * single property-list decode; nested StructProperty field references are
 * recorded but never recursively resolved, so self or cyclic references cannot
 * cause recursion. Byte order follows package.byte_swapped.
 *
 * @param package Package supplying tables, versions and payload bytes.
 * @param object_reference Raw package index (positive export, negative import, zero null).
 * @return Resolution outcome with an owned schema on success or a diagnostic error.
 */
StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference);

} // namespace libuasset
