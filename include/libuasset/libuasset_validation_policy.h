#ifndef LIBUASSET_LIBUASSET_VALIDATION_POLICY_H
#define LIBUASSET_LIBUASSET_VALIDATION_POLICY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Semantic validation policy for package loading and layered reports.
 *
 * Lenient mode preserves the historical behavior: semantic anomalies reported
 * by Specifications/27-Validation.md sections 4-5 remain warning diagnostics
 * and do not reject an otherwise structurally valid package. Strict mode
 * escalates those semantic diagnostics to structured errors and rejects open
 * when strict validation applies. Suppress-warnings mode hides semantic warning
 * diagnostics from published package diagnostics without treating them as
 * errors while retaining findings for later layered validation reports;
 * structural and compatibility findings are unchanged.
 */
typedef enum lu_validation_mode {
    /** Keep semantic anomalies as warnings (default). */
    LU_VALIDATION_MODE_LENIENT = 0,
    /** Escalate semantic anomalies to errors and reject on open. */
    LU_VALIDATION_MODE_STRICT = 1,
    /** Suppress semantic warning diagnostics without failing. */
    LU_VALIDATION_MODE_SUPPRESS_WARNINGS = 2
} lu_validation_mode;

/**
 * Options controlling how a package is opened.
 *
 * Initialize with lu_open_options_init; zero-initialization is also accepted.
 * struct_size may be 0 or at least sizeof(lu_open_options).
 */
typedef struct lu_open_options {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Nonzero requests verification of the stored SavedHash while opening. */
    uint8_t verify_saved_hash;
    /** Nonzero enables the target-engine compatibility gate. */
    uint8_t require_compatible_engine;
    /** Reserved padding; must be zero when the compatibility gate is enabled. */
    uint8_t reserved[2];
    /** Target engine major version. */
    uint16_t target_engine_major;
    /** Target engine minor version. */
    uint16_t target_engine_minor;
    /** Target engine patch version. */
    uint16_t target_engine_patch;
    /** Reserved padding; must be zero when the compatibility gate is enabled. */
    uint16_t reserved2;
    /** Target engine changelist including any licensee high bit. */
    uint32_t target_engine_changelist;
    /**
     * Optional NUL-terminated UTF-8 target branch; NULL means empty.
     * The documented engine compatibility predicate compares numeric version
     * fields and changelist ordering, not the branch string.
     */
    const char* target_engine_branch;
    /** lu_validation_mode value; zero selects lenient validation. */
    uint8_t validation_mode;
    /** Reserved padding; must be zero. */
    uint8_t reserved3[7];
} lu_open_options;

/**
 * Options controlling package serialization.
 *
 * Initialize with lu_write_options_init; zero-initialization is also accepted.
 * struct_size may be 0 or at least sizeof(lu_write_options).
 */
typedef struct lu_write_options {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Nonzero re-parses and validates the serialized bytes before returning. */
    uint8_t verify_after_write;
    /** Nonzero also verifies the stored SavedHash during self-validation. */
    uint8_t verify_saved_hash;
    /**
     * Nonzero explicitly opts in to relocating opaque unmodified exports and
     * opaque bulk/tail bytes at caller risk. Default zero refuses them.
     */
    uint8_t allow_opaque_export_relocation;
    /** Reserved padding; must be zero. */
    uint8_t reserved[5];
} lu_write_options;

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_VALIDATION_POLICY_H */
