#ifndef LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H
#define LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned read-only list of semantic consistency warnings for one package. */
typedef struct uasset_semantic_validation_report uasset_semantic_validation_report;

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
 * uasset_semantic_validation_report_release. On failure *out_report is unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_validate_semantic_consistency(
    const uasset_package* package, uasset_semantic_validation_report** out_report, uasset_error* error);

/** Returns the number of semantic consistency warnings, or 0 for NULL. */
UASSET_API uint32_t uasset_semantic_validation_report_count(const uasset_semantic_validation_report* report);

/**
 * Copies one semantic consistency warning.
 *
 * All outputs are required. On success out_severity receives UASSET_SEVERITY_WARNING
 * and out_section/out_message receive owned strings released with
 * uasset_string_release. On failure outputs are unchanged or empty as documented
 * by uasset_string allocation failure semantics. error may be NULL.
 */
UASSET_API uasset_status uasset_semantic_validation_report_get(const uasset_semantic_validation_report* report,
                                                   uint32_t index, uasset_severity* out_severity,
                                                   uasset_string* out_section, uasset_string* out_message,
                                                   uasset_error* error);

/** Releases a report created by uasset_package_validate_semantic_consistency. */
UASSET_API void uasset_semantic_validation_report_release(uasset_semantic_validation_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_VALIDATION_SEMANTIC_VALIDATION_H */
