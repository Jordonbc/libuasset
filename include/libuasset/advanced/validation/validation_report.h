#ifndef LIBUASSET_ADVANCED_VALIDATION_VALIDATION_REPORT_H
#define LIBUASSET_ADVANCED_VALIDATION_VALIDATION_REPORT_H

#include <libuasset/libuasset.h>

typedef struct uasset_property_value uasset_property_value;

#ifdef __cplusplus
extern "C" {
#endif

/** Validation layer from Specifications/27-Validation.md section 1. */
typedef enum uasset_validation_layer {
    /** Mandatory structural validation performed by package readers. */
    UASSET_VALIDATION_LAYER_STRUCTURAL = 0,
    /** Semantic/schema validation and recoverable consistency findings. */
    UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA = 1,
    /** Compatibility/scope classification of stored versions and flags. */
    UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE = 2
} uasset_validation_layer;

/** Aggregate outcome of one validation layer. */
typedef enum uasset_validation_outcome {
    /** No warning or error findings in the layer. */
    UASSET_VALIDATION_OUTCOME_PASS = 0,
    /** Recoverable warnings only. */
    UASSET_VALIDATION_OUTCOME_WARNING = 1,
    /** At least one error-level finding. */
    UASSET_VALIDATION_OUTCOME_ERROR = 2
} uasset_validation_outcome;

/** Summary of findings for one validation layer. */
typedef struct uasset_validation_layer_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_validation_layer value. */
    uint32_t layer;
    /** uasset_validation_outcome value. */
    uint32_t outcome;
    /** Number of findings in this layer across the whole report. */
    uint32_t finding_count;
} uasset_validation_layer_info;

/** Independent SavedHash verification outcome for a validation report. */
typedef enum uasset_saved_hash_state {
    /** Summary does not carry a SavedHash field (legacy GUID layout). */
    UASSET_SAVED_HASH_ABSENT = 0,
    /** SavedHash field is present but verification was not requested. */
    UASSET_SAVED_HASH_UNVERIFIED = 1,
    /** Recomputed Blake3 digest matches the stored SavedHash. */
    UASSET_SAVED_HASH_VERIFIED = 2,
    /** Recomputed Blake3 digest differs from the stored SavedHash. */
    UASSET_SAVED_HASH_MISMATCH = 3,
    /** SavedHash field or coverage range is outside package bounds. */
    UASSET_SAVED_HASH_INVALID = 4,
    /** Package bytes are not available for read-only recomputation. */
    UASSET_SAVED_HASH_UNSUPPORTED = 5
} uasset_saved_hash_state;

/** Summary of SavedHash field location, coverage and verification result. */
typedef struct uasset_validation_saved_hash_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_saved_hash_state value. */
    uint32_t state;
    /** File offset of the stored 20-byte SavedHash field, or zero when absent. */
    uint64_t field_offset;
    /** Start offset of the hashed coverage range (zero for the specified format). */
    uint64_t coverage_offset;
    /** Byte length of the hashed coverage range; zero when absent or invalid. */
    uint64_t coverage_size;
    /** Stored 20-byte Blake3 SavedHash digest; zero-filled when absent. */
    uint8_t stored_hash[20];
    /** Recomputed 20-byte digest for verified/mismatch states; otherwise zero. */
    uint8_t computed_hash[20];
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_validation_saved_hash_info;

/** One read-only validation finding with layer separation. */
typedef struct uasset_validation_finding_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_validation_layer value. */
    uint32_t layer;
    /** Finding severity. */
    uasset_severity severity;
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
} uasset_validation_finding_info;

/** Owned read-only layered validation report for one package. */
typedef struct uasset_validation_report uasset_validation_report;

/**
 * Options controlling optional checks in a layered validation report.
 *
 * Initialize with uasset_validation_report_options_init. struct_size may be 0 or
 * at least sizeof(uasset_validation_report_options).
 */
typedef struct uasset_validation_report_options {
    /** Size of this structure in bytes, set by uasset_validation_report_options_init. */
    uint32_t struct_size;
    /** Nonzero requests SavedHash coverage validation and digest verification. */
    uint8_t verify_saved_hash;
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
    /** uasset_validation_mode value controlling semantic findings; zero is lenient. */
    uint8_t validation_mode;
    /** Reserved padding; must be zero. */
    uint8_t reserved2[3];
} uasset_validation_report_options;

/** Initializes validation report options with SavedHash verification disabled. */
UASSET_API void uasset_validation_report_options_init(uasset_validation_report_options* options);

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
 * uasset_validation_report_release. On failure *out_report is unchanged;
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_validate_layers(const uasset_package* package,
                                            uasset_validation_report** out_report, uasset_error* error);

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
UASSET_API uasset_status uasset_package_validate_layers_with_value(const uasset_package* package,
                                                       const uasset_property_value* value,
                                                       uasset_validation_report** out_report,
                                                       uasset_error* error);

/**
 * Builds the layered report with optional value diagnostics and report options.
 *
 * value may be NULL for the package-only report. options may be NULL or
 * zero-initialized for defaults. When verify_saved_hash is nonzero and the
 * package carries a SavedHash field backed by original source bytes, the
 * stored 20-byte Blake3 digest is recomputed over the specification coverage
 * range [0, PayloadTocOffset) or [0, fileSize) with the hash field zeroed; a
 * mismatch adds a structural hash-mismatch finding, while an out-of-bounds
 * hash field or coverage range adds a structural malformed-structure finding
 * without comparing digests. Either records the corresponding
 * uasset_saved_hash_state. Default verification remains disabled so existing
 * report behavior and finding lists are unchanged.
 *
 * On success caller owns *out_report and releases it with
 * uasset_validation_report_release. On failure *out_report is unchanged;
 * error may be NULL.
 */
UASSET_API uasset_status
uasset_package_validate_layers_with_options(const uasset_package* package, const uasset_property_value* value,
                                        const uasset_validation_report_options* options,
                                        uasset_validation_report** out_report, uasset_error* error);

/** Returns the total number of findings, or 0 for NULL. */
UASSET_API uint32_t uasset_validation_report_count(const uasset_validation_report* report);

/**
 * Copies aggregate status for one validation layer.
 *
 * Output remains unchanged on invalid arguments or layer values.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_validation_report_layer_info(const uasset_validation_report* report, uint32_t layer,
                                                 uasset_validation_layer_info* out_info,
                                                 uasset_error* error);

/**
 * Copies the report's SavedHash field, coverage and verification summary.
 *
 * The SavedHash state defaults to UASSET_SAVED_HASH_UNVERIFIED when the field is
 * present and verification was not requested. Output remains unchanged on
 * invalid arguments; error may be NULL.
 */
UASSET_API uasset_status uasset_validation_report_saved_hash_info(const uasset_validation_report* report,
                                                      uasset_validation_saved_hash_info* out_info,
                                                      uasset_error* error);

/**
 * Copies one finding in layer-ordered report order.
 *
 * out_message receives an owned string released with uasset_string_release.
 * Outputs remain unchanged on failure; error may be NULL.
 */
UASSET_API uasset_status uasset_validation_report_get(const uasset_validation_report* report, uint32_t index,
                                          uasset_validation_finding_info* out_info,
                                          uasset_string* out_message, uasset_error* error);

/** Releases a report; NULL is accepted. */
UASSET_API void uasset_validation_report_release(uasset_validation_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_VALIDATION_VALIDATION_REPORT_H */
