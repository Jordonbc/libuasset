#ifndef LIBUASSET_ADVANCED_PACKAGE_NAME_TABLE_H
#define LIBUASSET_ADVANCED_PACKAGE_NAME_TABLE_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Duplicate-name comparison rule selected by the package UE4 version. */
typedef enum lu_name_table_comparison_mode {
    /** Exact case-sensitive comparison (FileVersionUE4 >= 400). */
    LU_NAME_TABLE_COMPARISON_CASE_SENSITIVE = 0,
    /** ASCII case-insensitive comparison (FileVersionUE4 < 400). */
    LU_NAME_TABLE_COMPARISON_CASE_INSENSITIVE = 1
} lu_name_table_comparison_mode;

/**
 * Structured read-only summary of name-table duplicate and hash behavior.
 *
 * Duplicate groups are computed from the stored names using the version-gated
 * comparison rule. Stored entries are never rewritten or deduplicated. Hash
 * words are reported as stored on load and remain ignored for name resolution.
 * Only structurally valid loaded tables are described; malformed entries are
 * rejected while decoding rather than represented here.
 */
typedef struct lu_name_table_diagnostics_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored FileVersionUE4 value used for the comparison and hash gates. */
    int32_t file_version_ue4;
    /** lu_name_table_comparison_mode used for duplicate grouping. */
    uint32_t comparison_mode;
    /** Total name-table entries in stored order. */
    uint32_t entry_count;
    /** Entries whose decoded UTF-8 name text is empty. */
    uint32_t empty_entry_count;
    /** Entries comparing equal to an earlier entry under comparison_mode. */
    uint32_t duplicate_entry_count;
    /** Distinct comparison groups containing more than one entry. */
    uint32_t duplicate_group_count;
    /** Entries whose source carried the two serialized hash words. */
    uint32_t hash_entry_count;
    /** Entries carrying at least one nonzero stored hash word. */
    uint32_t nonzero_hash_entry_count;
    /** Nonzero when FileVersionUE4 >= 504 serializes hash words per entry. */
    uint8_t hashes_serialized;
    /** Nonzero when duplicate_entry_count is nonzero. */
    uint8_t has_duplicates;
    /** Nonzero when empty_entry_count is nonzero. */
    uint8_t has_empty_entries;
    /** Reserved padding; zero. */
    uint8_t reserved[5];
} lu_name_table_diagnostics_info;

/**
 * Structured read-only diagnostics for one stored name-table entry.
 *
 * Names stay accessible in stored form through lu_package_get_name or
 * lu_package_get_name_view. Hash words are the values carried by the entry;
 * readers ignore them for resolution and writers preserve or recompute them.
 */
typedef struct lu_name_table_entry_diagnostics_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based name-table index. */
    uint32_t index;
    /** First earlier equal entry for a duplicate, or UINT32_MAX otherwise. */
    uint32_t duplicate_of_index;
    /** Number of entries in the comparison group, including this entry. */
    uint32_t duplicate_group_size;
    /** Stored non-case-preserving hash word. */
    uint16_t non_case_preserving_hash;
    /** Stored case-preserving hash word. */
    uint16_t case_preserving_hash;
    /** Nonzero when this entry carried the serialized hash words. */
    uint8_t has_hashes;
    /** Nonzero when the decoded UTF-8 name text is empty. */
    uint8_t is_empty;
    /** Nonzero when the text is the conventional "None" name ignoring ASCII case. */
    uint8_t is_none;
    /** Nonzero when this entry equals an earlier entry under comparison_mode. */
    uint8_t is_duplicate;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} lu_name_table_entry_diagnostics_info;

/**
 * Computes duplicate/hash diagnostics for the loaded package name table.
 *
 * Does not mutate the package, deduplicate names or load standalone name maps.
 * Outputs remain unchanged on error. error may be NULL.
 */
LU_API lu_status lu_package_get_name_table_diagnostics(const lu_package* package,
                                                       lu_name_table_diagnostics_info* out_info,
                                                       lu_error* error);

/**
 * Computes diagnostics for one name-table entry including duplicate-group
 * membership under the package's version-gated comparison rule.
 *
 * Outputs remain unchanged on error. error may be NULL.
 */
LU_API lu_status lu_package_get_name_table_entry_diagnostics(
    const lu_package* package, uint32_t index, lu_name_table_entry_diagnostics_info* out_info,
    lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_NAME_TABLE_H */
