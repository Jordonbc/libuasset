#ifndef LIBUASSET_ADVANCED_VALIDATION_DEPENDENCY_VALIDATION_H
#define LIBUASSET_ADVANCED_VALIDATION_DEPENDENCY_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Semantic finding kind for soft package reference and soft path dependencies. */
typedef enum uasset_soft_dependency_finding_kind {
    /** Empty/None entry in the soft package reference list. */
    UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION = 1,
    /** Duplicate package name in the soft package reference list. */
    UASSET_SOFT_DEPENDENCY_DUPLICATE_DECLARATION = 2,
    /** Soft declaration or soft object path targets the current package itself. */
    UASSET_SOFT_DEPENDENCY_SELF_REFERENCE = 3,
    /** Non-null soft object path has no collectable non-None package part. */
    UASSET_SOFT_DEPENDENCY_PATH_WITHOUT_PACKAGE = 4,
    /** Soft path package is absent from the soft package reference declarations. */
    UASSET_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE = 5,
    /** External soft target package is unresolved from this package alone. */
    UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET = 6
} uasset_soft_dependency_finding_kind;

/** Source bits attached to soft dependency findings. */
typedef enum uasset_soft_dependency_source_flag {
    /** Target is declared in the soft package reference list. */
    UASSET_SOFT_DEPENDENCY_SOURCE_DECLARATION = 1U << 0,
    /** Target was extracted from a soft object path table entry. */
    UASSET_SOFT_DEPENDENCY_SOURCE_SOFT_PATH = 1U << 1,
    /** Target package is also present in the distinct hard dependency class. */
    UASSET_SOFT_DEPENDENCY_SOURCE_HARD_IMPORT = 1U << 2
} uasset_soft_dependency_source_flag;

/** One owned semantic finding from soft dependency validation. */
typedef struct uasset_soft_dependency_finding_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Finding kind value (uasset_soft_dependency_finding_kind). */
    uint32_t kind;
    /** Bitmask of uasset_soft_dependency_source_flag. */
    uint32_t source_flags;
    /** Original soft reference/path index, or target ordinal for unresolved targets. */
    uint32_t entry_index;
} uasset_soft_dependency_finding_info;

/** Owned read-only report of soft dependency findings for one package. */
typedef struct uasset_soft_dependency_report uasset_soft_dependency_report;

/**
 * Validates soft package reference and soft object path dependency semantics.
 *
 * Normalizes declarations as unique case-insensitive package names excluding
 * empty/None and self references, and extracts package parts only from soft
 * object path entries with a non-None package-name part. Hard imports remain a
 * distinct class; overlap is reported via source flags rather than collapsing
 * classes. Missing external targets are reported as semantic findings, never
 * as structural failures, and no external packages are loaded or guessed.
 *
 * On success caller owns *out_report and releases it with
 * uasset_soft_dependency_report_release. On failure *out_report is unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_validate_soft_dependencies(const uasset_package* package,
                                                       uasset_soft_dependency_report** out_report,
                                                       uasset_error* error);

/** Returns the number of findings, or 0 for NULL report. */
UASSET_API uint32_t uasset_soft_dependency_report_count(const uasset_soft_dependency_report* report);

/**
 * Copies one soft dependency finding.
 *
 * All outputs are required. On success package_name is empty for an empty
 * declaration; detail is a concise technical explanation. Both strings are
 * released with uasset_string_release. Invalid arguments leave outputs unchanged.
 */
UASSET_API uasset_status uasset_soft_dependency_report_get(const uasset_soft_dependency_report* report,
                                               uint32_t index,
                                               uasset_soft_dependency_finding_info* out_info,
                                               uasset_string* out_package_name, uasset_string* out_detail,
                                               uasset_error* error);

/** Releases a soft dependency report. NULL is accepted. */
UASSET_API void uasset_soft_dependency_report_release(uasset_soft_dependency_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_VALIDATION_DEPENDENCY_VALIDATION_H */
