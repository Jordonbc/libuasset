#ifndef LIBUASSET_VALIDATION_REPORT_H
#define LIBUASSET_VALIDATION_REPORT_H

#include <libuasset/libuasset.h>

typedef struct lu_property_value lu_property_value;

#ifdef __cplusplus
extern "C" {
#endif

/** Validation layer from Specifications/27-Validation.md section 1. */
typedef enum lu_validation_layer {
    /** Mandatory structural validation performed by package readers. */
    LU_VALIDATION_LAYER_STRUCTURAL = 0,
    /** Semantic/schema validation and recoverable consistency findings. */
    LU_VALIDATION_LAYER_SEMANTIC_SCHEMA = 1,
    /** Compatibility/scope classification of stored versions and flags. */
    LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE = 2
} lu_validation_layer;

/** Aggregate outcome of one validation layer. */
typedef enum lu_validation_outcome {
    /** No warning or error findings in the layer. */
    LU_VALIDATION_OUTCOME_PASS = 0,
    /** Recoverable warnings only. */
    LU_VALIDATION_OUTCOME_WARNING = 1,
    /** At least one error-level finding. */
    LU_VALIDATION_OUTCOME_ERROR = 2
} lu_validation_outcome;

/** Summary of findings for one validation layer. */
typedef struct lu_validation_layer_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_validation_layer value. */
    uint32_t layer;
    /** lu_validation_outcome value. */
    uint32_t outcome;
    /** Number of findings in this layer across the whole report. */
    uint32_t finding_count;
} lu_validation_layer_info;

/** One read-only validation finding with layer separation. */
typedef struct lu_validation_finding_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_validation_layer value. */
    uint32_t layer;
    /** Finding severity. */
    lu_severity severity;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Nonzero when the finding guarantees no output/partial modification. */
    uint8_t no_output;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Byte offset when has_offset is nonzero. */
    uint64_t offset;
    /** Machine-readable category name from the validation taxonomy. */
    char category[64];
    /** Logical section name when known. */
    char section[64];
    /** Object/property/section path when known. */
    char path[256];
    /** Offending value or limit description when known. */
    char limit[128];
} lu_validation_finding_info;

/** Owned read-only layered validation report for one package. */
typedef struct lu_validation_report lu_validation_report;

/**
 * Builds a read-only layered validation report for an already parsed package.
 *
 * The mandatory structural validation performed by package readers is not
 * replaced: this report rechecks loaded-package structural invariants without
 * mutating package bytes, merges recorded package diagnostics, runs read-only
 * semantic consistency and soft-dependency checks without loading external
 * packages, and classifies stored compatibility/scope constraints. Findings
 * are ordered by layer (structural, semantic/schema, compatibility/scope) and
 * insertion order within each layer. No serialized code is executed and no
 * external package is loaded.
 *
 * On success caller owns *out_report and releases it with
 * lu_validation_report_release. On failure *out_report is unchanged;
 * error may be NULL.
 */
LU_API lu_status lu_package_validate_layers(const lu_package* package,
                                            lu_validation_report** out_report, lu_error* error);

/**
 * Builds the layered report and incorporates diagnostics already recorded on a
 * decoded/converted property value snapshot.
 *
 * value may be NULL for the package-only report. When non-NULL, no additional
 * decoding or conversion is performed and no default conversion policy is
 * inferred: diagnostics recorded by the value snapshot are classified into the
 * semantic/schema layer using the same severity/category/offset/message fields.
 * This is intended to surface load-time numeric/struct/string conversion and
 * normalization diagnostics through the layered validation report without
 * mutating the package or value.
 */
LU_API lu_status lu_package_validate_layers_with_value(const lu_package* package,
                                                       const lu_property_value* value,
                                                       lu_validation_report** out_report,
                                                       lu_error* error);

/** Returns the total number of findings, or 0 for NULL. */
LU_API uint32_t lu_validation_report_count(const lu_validation_report* report);

/**
 * Copies aggregate status for one validation layer.
 *
 * Output remains unchanged on invalid arguments or layer values.
 * error may be NULL.
 */
LU_API lu_status lu_validation_report_layer_info(const lu_validation_report* report,
                                                 uint32_t layer,
                                                 lu_validation_layer_info* out_info,
                                                 lu_error* error);

/**
 * Copies one finding in layer-ordered report order.
 *
 * out_message receives an owned string released with lu_string_release.
 * Outputs remain unchanged on failure; error may be NULL.
 */
LU_API lu_status lu_validation_report_get(const lu_validation_report* report, uint32_t index,
                                          lu_validation_finding_info* out_info,
                                          lu_string* out_message, lu_error* error);

/** Releases a report; NULL is accepted. */
LU_API void lu_validation_report_release(lu_validation_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_VALIDATION_REPORT_H */
