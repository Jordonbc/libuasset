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
#include "schema/struct_schema_resolution.h"
#include "schema/struct_schema_resolution_internal.h"

namespace libuasset::class_resolution_detail {

/** Shared nested StructProperty binding type used by class schema resolution. */
using ClassNestedStructBinding = NestedStructBinding;

/** Shared resolved nested schema type used by class schema resolution. */
using ClassNestedStructSchema = struct_schema_detail::ResolvedSchemaGraphNested;

/** Complete internal outcome of resolving one class/struct schema reference. */
struct ClassResolutionResult {
    /** True when a complete effective schema is available. */
    bool ok = false;
    /** Structured failure status when ok is false. */
    StructSchemaResolutionStatus status = StructSchemaResolutionStatus::malformed;
    /** Structured diagnostic when ok is false. */
    Error error;
    /** Export index of the resolved root export in its owning package. */
    std::uint32_t export_index = 0U;
    /** Package identity of the resolved root export (zero for local). */
    std::uint64_t package_id = 0U;
    /** Package path spelling for the root schema package. */
    std::string package_path;
    /** Package owning the root schema export and its decoded names. */
    const Package* source_package = nullptr;
    /** Opaque borrowed public package handle when known. */
    const void* source_handle = nullptr;
    /** Native object kind of the root export (uasset_native_object_kind). */
    std::uint32_t object_kind = 0U;
    /** Resolved canonical object path of the root export when available. */
    std::string object_path;
    /** Merged effective root schema property list. */
    ParsedSchemaList schema;
    /** Per-node source package provenance aligned with schema.nodes. */
    std::vector<struct_schema_detail::SchemaPackageRef> node_sources;
    /** Nested StructProperty bindings for root schema nodes. */
    std::vector<ClassNestedStructBinding> bindings;
    /** Resolved nested struct schemas excluding the root export. */
    std::vector<ClassNestedStructSchema> nested_structs;
    /** Maximum SuperStruct inheritance depth observed in the root schema. */
    std::uint32_t max_inheritance_depth = 0U;
};

/**
 * Resolves one class/struct package object reference into an effective schema.
 *
 * @param package Package containing the raw reference and local tables.
 * @param object_reference Raw package index (positive export, negative import).
 * @param environment Optional external schema environment; null keeps local-only behavior.
 * @return Owned internal resolution result.
 */
ClassResolutionResult resolve_class_schema(const Package& package, std::int32_t object_reference,
                                           const SchemaResolutionEnvironment* environment,
                                           const void* local_handle);

} // namespace libuasset::class_resolution_detail
