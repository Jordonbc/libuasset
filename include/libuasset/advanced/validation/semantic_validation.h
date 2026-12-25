#ifndef LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H
#define LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned read-only list of semantic consistency warnings for one package. */
typedef struct lu_semantic_validation_report lu_semantic_validation_report;

/**
 * Runs semantic editor-metadata and asset-registry consistency validation.
 *
 * Inspects an already parsed package without modifying package bytes or
 * existing loader diagnostics. Reports warning-only observations for
 * present/empty editor metadata offsets, stale counts, duplicate
 * metadata/registry/searchable/thumbnail entries, metadata or registry object
 * paths that no longer resolve to a current import/export, and registry
 * dependency bitset counts that do not match table counts. Structural
 * corruptions remain the loader's responsibility; this validation never
 * rejects a package on stale editor data.
 *
 * On success caller owns *out_report and releases it with
 * lu_semantic_validation_report_release. On failure *out_report is unchanged.
 * error may be NULL.
 */
LU_API lu_status lu_package_validate_semantic_consistency(
    const lu_package* package, lu_semantic_validation_report** out_report, lu_error* error);

/** Returns the number of semantic consistency warnings, or 0 for NULL. */
LU_API uint32_t lu_semantic_validation_report_count(const lu_semantic_validation_report* report);

/**
 * Copies one semantic consistency warning.
 *
 * All outputs are required. On success out_severity receives LU_SEVERITY_WARNING
 * and out_section/out_message receive owned strings released with
 * lu_string_release. On failure outputs are unchanged or empty as documented
 * by lu_string allocation failure semantics. error may be NULL.
 */
LU_API lu_status lu_semantic_validation_report_get(const lu_semantic_validation_report* report,
                                                   uint32_t index, lu_severity* out_severity,
                                                   lu_string* out_section, lu_string* out_message,
                                                   lu_error* error);

/** Releases a report created by lu_package_validate_semantic_consistency. */
LU_API void lu_semantic_validation_report_release(lu_semantic_validation_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H */
