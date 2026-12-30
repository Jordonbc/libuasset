// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_REFERENCES_H
#define LIBUASSET_ADVANCED_PACKAGE_REFERENCES_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Typed reference coverage summary for one package.
 *
 * Payloads are fully covered when every export payload parses as a complete
 * typed ordinary object frame. Opaque or unsupported payloads are counted and
 * block typed remapping that would need to rewrite them.
 */
typedef struct uasset_package_reference_coverage_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when every export payload was inspected (decoded or empty). */
    uint8_t payloads_covered;
    /** Nonzero when every export payload decoded as complete typed data. */
    uint8_t payloads_fully_covered;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Number of export payloads that could not be fully decoded. */
    uint32_t undecoded_payload_count;
    /** Explicit alignment padding; zero. */
    uint32_t reserved_padding;
    /**
     * Deduplicated per-export count of dependency-eligible non-null hard
     * package-index references found in decoded payloads. Native engine import
     * targets (/Script/CoreUObject and /Script/Engine) and null references are
     * excluded, matching DependsMap eligibility. Repeated references to the
     * same package index from one export count once.
     */
    uint64_t hard_reference_count;
    /** Number of decoded name references in payloads. */
    uint64_t name_reference_count;
    /** Number of decoded soft-object-path values in payloads. */
    uint64_t soft_path_reference_count;
    /** Number of local lazy object reference targets in payloads. */
    uint32_t lazy_reference_target_count;
    /** Reserved padding; zero. */
    uint32_t reserved2;
} uasset_package_reference_coverage_info;

/**
 * Explicit reference index maps applied to variable-size tables.
 *
 * Each array maps old zero-based table rows to target rows. For this pure
 * reference-remap entry point the table inventory is unchanged: every count
 * must equal the package's current table count, every target must be in range
 * [0, count), duplicate targets are rejected conservatively (no two old rows
 * may alias one target, including target 0), and -1 removal entries are rejected with
 * UASSET_ERROR_INVALID_ARGUMENT. Index 0 is a valid ordinary row index (the
 * None name, or row zero of an import/export/soft-path table); null wire
 * package indices are preserved separately by remapping and are not encoded in
 * these maps. A NULL array with count zero represents an empty table; a NULL
 * array with nonzero count is invalid. Table additions, removals, -1 mappings
 * and reordering must use package transactions.
 */
typedef struct uasset_package_reference_maps {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** Reserved padding; must be zero. */
    uint32_t reserved;
    /** Number of entries in names or zero when names is NULL. */
    uint32_t name_count;
    /** Number of entries in imports or zero when imports is NULL. */
    uint32_t import_count;
    /** Number of entries in soft_paths or zero when soft_paths is NULL. */
    uint32_t soft_path_count;
    /** Number of entries in exports or zero when exports is NULL. */
    uint32_t export_count;
    /** Old name index to new name index; -1 and duplicate targets are rejected. */
    const int32_t* names;
    /** Old import index to new import index; -1 and duplicate targets are rejected. */
    const int32_t* imports;
    /** Old soft-object-path index to new index; -1 and duplicate targets are rejected. */
    const int32_t* soft_paths;
    /** Old export index to new export index; -1 and duplicate targets are rejected. */
    const int32_t* exports;
} uasset_package_reference_maps;

/**
 * Scans typed reference sites of a package and reports payload coverage.
 *
 * Outputs remain unchanged on error. Reserved output padding is always zeroed.
 * Opaque or unsupported export payloads increment undecoded_payload_count and
 * clear payloads_fully_covered; lazy targets count only local decoded lazy
 * references.
 *
 * @param package Package to scan; must be non-NULL.
 * @param out_info Receives the coverage summary on success; unchanged on error.
 * @param error Optional error output; NULL is accepted.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments, or a
 *         scanning failure status.
 */
UASSET_API uasset_status uasset_package_scan_references(
    const uasset_package* package, uasset_package_reference_coverage_info* out_info,
    uasset_error* error);

/**
 * Remaps all typed references of a package using explicit index maps.
 *
 * Only pure reference remapping over an unchanged table inventory is supported
 * through this entry point; table row additions, removals (-1 targets) and
 * duplicate targets are rejected. The remap runs on an isolated copy and is
 * published only after the whole reference rewrite succeeds, so failure leaves
 * the package and outputs unchanged. Opaque or undecoded payloads that would need rewriting
 * cause a preservation error. Outputs and package state remain unchanged on
 * error. Index 0 is retained as a valid row target rather than removing or
 * aliasing a row.
 *
 * @param package Package to remap in place; must be non-NULL.
 * @param maps Explicit map arrays; non-NULL and struct_size/reserved validated.
 * @param error Optional error output; NULL is accepted.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for malformed maps/arguments,
 *         or a preservation/remap failure status.
 */
UASSET_API uasset_status uasset_package_remap_references(uasset_package* package,
                                                         const uasset_package_reference_maps* maps,
                                                         uasset_error* error);

/**
 * Rebuilds all export dependency rows (DependsMap) from typed payload
 * references.
 *
 * Rebuilds loaded packages transactionally so they remain writable with valid
 * section provenance, then serializes and reopens loaded packages as a fresh
 * baseline. Runs on an isolated copy and leaves the package unchanged on error.
 * error may be NULL.
 *
 * @param package Package whose dependency rows are rebuilt; must be non-NULL.
 * @param error Optional error output; NULL is accepted.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL package, or a
 *         preservation/validation/serialization failure status.
 */
UASSET_API uasset_status uasset_package_refresh_dependencies(uasset_package* package,
                                                             uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_REFERENCES_H */
