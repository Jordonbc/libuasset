// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_LIBUASSET_H
#define LIBUASSET_LIBUASSET_H

#include <stddef.h>
#include <stdint.h>

/**
 * Shared-library symbol visibility/export macro for the public C ABI.
 */
#if defined(_WIN32) || defined(__CYGWIN__)
#if defined(LIBUASSET_BUILD_SHARED)
#if defined(LIBUASSET_EXPORTS)
#define UASSET_API __declspec(dllexport)
#else
#define UASSET_API __declspec(dllimport)
#endif
#else
#define UASSET_API
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define UASSET_API __attribute__((visibility("default")))
#else
#define UASSET_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Version of the public package-info structure layout.
 */
#define UASSET_PACKAGE_INFO_VERSION 1U

/**
 * Status codes returned by the public C API.
 */
typedef enum uasset_status {
    /** Operation succeeded. */
    UASSET_OK = 0,
    /** A required pointer, index, option, or input value was invalid. */
    UASSET_ERROR_INVALID_ARGUMENT = 1,
    /** A filesystem, stream, or memory operation failed. */
    UASSET_ERROR_IO = 2,
    /** Package or custom version is outside the supported range. */
    UASSET_ERROR_UNSUPPORTED_VERSION = 3,
    /** Cooked package content or cooked/filtered package flags are unsupported. */
    UASSET_ERROR_UNSUPPORTED_COOKED = 4,
    /** A cooked split segment or companion segment is unsupported. */
    UASSET_ERROR_UNSUPPORTED_SEGMENT = 5,
    /** Unversioned properties or a zero-version package are unsupported. */
    UASSET_ERROR_UNSUPPORTED_UNVERSIONED = 6,
    /** A container format or sidecar input type is unsupported. */
    UASSET_ERROR_UNSUPPORTED_CONTAINER = 7,
    /** A text structured-archive input format is unsupported. */
    UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT = 8,
    /** Legacy package compression fields or chunks are unsupported. */
    UASSET_ERROR_UNSUPPORTED_COMPRESSION = 9,
    /** Input bytes violate package structure or bounds. */
    UASSET_ERROR_MALFORMED_STRUCTURE = 10,
    /** A tagged property stream violates property encoding rules. */
    UASSET_ERROR_MALFORMED_PROPERTY = 11,
    /** A schema required to interpret the requested data is unresolved. */
    UASSET_ERROR_SCHEMA_UNRESOLVED = 12,
    /** Recomputed SavedHash does not match the stored value. */
    UASSET_ERROR_HASH_MISMATCH = 13,
    /** The operation could not preserve opaque or original package bytes. */
    UASSET_ERROR_PRESERVATION = 14,
    /** The requested mutation is unsupported for this package. */
    UASSET_ERROR_UNSUPPORTED_OPERATION = 15,
    /** Internal failure, including output allocation failure. */
    UASSET_ERROR_INTERNAL = 16
} uasset_status;

/**
 * Severity of a package diagnostic.
 */
typedef enum uasset_severity {
    UASSET_SEVERITY_INFO = 0,
    UASSET_SEVERITY_WARNING = 1,
    UASSET_SEVERITY_ERROR = 2
} uasset_severity;

/**
 * Classification of an index in the package import/export tables.
 */
typedef enum uasset_reference_kind {
    UASSET_REFERENCE_NULL = 0,
    UASSET_REFERENCE_EXPORT = 1,
    UASSET_REFERENCE_IMPORT = 2,
    UASSET_REFERENCE_INVALID = 3
} uasset_reference_kind;

/**
 * Semantic validation policy used when opening packages and building reports.
 */
typedef enum uasset_validation_mode {
    /** Keep semantic anomalies as warnings (default) and accept otherwise structurally valid
       packages. */
    UASSET_VALIDATION_MODE_LENIENT = 0,
    /** Escalate semantic anomalies to errors and reject on open. */
    UASSET_VALIDATION_MODE_STRICT = 1,
    /** Suppress semantic warning diagnostics without failing while retaining findings for later
       reports. */
    UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS = 2
} uasset_validation_mode;

/**
 * Bounded error diagnostic returned by public API functions.
 *
 * Library functions initialize the struct (or uasset_error_clear does); callers
 * may pass NULL wherever an error output is accepted. String fields are
 * NUL-terminated and truncated to their fixed capacities when necessary.
 */
typedef struct uasset_error {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Status code corresponding to category. */
    uasset_status code;
    /** Severity of the recorded failure (UASSET_SEVERITY_ERROR for failures). */
    uasset_severity severity;
    /** Short machine-readable error category name. */
    char category[64];
    /** Human-readable error message. */
    char message[1024];
    /** Package section or logical component associated with the failure. */
    char section[64];
    /** Byte offset associated with the failure when has_offset is nonzero. */
    uint64_t offset;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Nonzero when the failure produced no output or partial modification. */
    uint8_t no_output;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Logical section/object/property path when known; NUL-terminated. */
    char path[256];
    /** Offending value/limit description when known; NUL-terminated. */
    char limit[128];
    /** Nonzero when custom-version context fields are populated. */
    uint8_t has_custom_version;
    /** Nonzero when custom_version_bound is meaningful. */
    uint8_t has_custom_version_bound;
    /** Reserved padding; zero. */
    uint8_t custom_version_reserved[2];
    /** Custom-version GUID key words A..D when has_custom_version is nonzero. */
    uint32_t custom_version_key_words[4];
    /** Stored custom-version revision when has_custom_version is nonzero. */
    int32_t custom_version_stored;
    /** Allowed custom-version bound when has_custom_version_bound is nonzero. */
    int32_t custom_version_bound;
} uasset_error;

/**
 * UTF-8 string whose data buffer is owned by the library.
 *
 * Results allocated by the library must be released with uasset_string_release.
 */
typedef struct uasset_string {
    /** NUL-terminated UTF-8 bytes; NULL after release. */
    char* data;
    /** Length of data in bytes, excluding the NUL terminator. */
    size_t length;
} uasset_string;

/**
 * Options controlling how a package is opened.
 *
 * Initialize with uasset_open_options_init; zero-initialization is also accepted.
 * struct_size may be 0 or at least sizeof(uasset_open_options).
 */
typedef struct uasset_open_options {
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
     * Compatibility compares numeric versions and changelist ordering.
     */
    const char* target_engine_branch;
    /** uasset_validation_mode value; zero selects lenient validation. */
    uint8_t validation_mode;
    /** Reserved padding; must be zero. */
    uint8_t reserved3[7];
} uasset_open_options;

/**
 * Options controlling package serialization.
 *
 * Initialize with uasset_write_options_init; zero-initialization is also accepted.
 * struct_size may be 0 or at least sizeof(uasset_write_options).
 */
typedef struct uasset_write_options {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Nonzero re-parses and validates serialized bytes before returning. */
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
} uasset_write_options;

/**
 * Opaque handle to a parsed or programmatically created package.
 */
typedef struct uasset_package uasset_package;

/* Version, error, string, and option helpers. */
/** Returns the static project name constant ("libuasset"). */
UASSET_API const char* uasset_project_name(void);
/** Returns the static library version string. */
UASSET_API const char* uasset_version_string(void);
/** Returns a stable machine-readable name for a status code. */
UASSET_API const char* uasset_status_name(uasset_status status);
/** Clears an error struct and sets its struct_size; NULL is ignored. */
UASSET_API void uasset_error_clear(uasset_error* error);
/** Releases a library-allocated uasset_string; NULL is ignored. */
UASSET_API void uasset_string_release(uasset_string* string);
/** Releases a buffer returned by uasset_package_write_memory; NULL is ignored. */
UASSET_API void uasset_buffer_release(uint8_t* data);
/** Initializes open options to defaults (all zero); NULL is ignored. */
UASSET_API void uasset_open_options_init(uasset_open_options* options);
/** Initializes write options with verification enabled; NULL is ignored. */
UASSET_API void uasset_write_options_init(uasset_write_options* options);

/*
 * Package lifetime and thread safety:
 * - A uasset_package returned by open/create is owned by the caller and must be
 * released with uasset_package_release. Functions taking uasset_package* do not
 * transfer ownership.
 * - Error outputs may be NULL; when non-NULL they are cleared on success and
 * filled with a bounded diagnostic on failure. Unless documented otherwise,
 * output parameters are unchanged on error.
 * - Operations on independent handles are safe to run concurrently. Read-only
 * queries on one handle are safe concurrently while no thread mutates or
 * releases it. Concurrent mutation or mutation mixed with any other access
 * requires caller serialization. Custom-version registration is internally
 * synchronized. Error structs, owned outputs, callback contexts and returned
 * borrowed pointers must not be shared between concurrent calls.
 */
/** Opens and parses a package from a UTF-8 file path. */
UASSET_API uasset_package* uasset_package_open_file(const char* path_utf8,
                                                    const uasset_open_options* options,
                                                    uasset_error* error);
/** Opens and parses a package from a copied in-memory buffer. */
UASSET_API uasset_package* uasset_package_open_memory(const uint8_t* data, size_t size,
                                                      const uasset_open_options* options,
                                                      uasset_error* error);
/** Creates an empty programmatic package suitable for table additions. */
UASSET_API uasset_package* uasset_package_create(uasset_error* error);
/** Releases a package handle and all memory it owns; NULL is ignored. */
UASSET_API void uasset_package_release(uasset_package* package);

/* Reference and dependency queries. */
/** Classifies a raw package index as null, local export, import, or invalid. */
UASSET_API uasset_status uasset_package_classify_reference(uasset_package* package,
                                                           int32_t package_index,
                                                           uasset_reference_kind* out_kind,
                                                           int32_t* out_resolved_index,
                                                           uasset_error* error);
/** Resolves a package index to its stored canonical dotted object path. */
UASSET_API uasset_status uasset_package_resolve_reference(uasset_package* package,
                                                          int32_t package_index,
                                                          uasset_string* out_path,
                                                          uasset_error* error);
/**
 * Resolves a zero-based export index to its stored canonical dotted/colon path.
 * On success out_path owns a UTF-8 buffer released with uasset_string_release;
 * redirects and external loading are not applied. Fails with
 * UASSET_ERROR_INVALID_ARGUMENT for NULL outputs or an out-of-range export and
 * UASSET_ERROR_MALFORMED_STRUCTURE for an unresolvable name or outer chain.
 */
UASSET_API uasset_status uasset_package_get_export_path(uasset_package* package,
                                                        uint32_t export_index,
                                                        uasset_string* out_path,
                                                        uasset_error* error);
/**
 * Finds the first export whose canonical path equals path (ASCII
 * case-insensitive, no redirects or external loading). On match out_found is 1
 * and out_export_index receives the zero-based index; when not found out_found
 * is 0 and out_export_index is unchanged; both return UASSET_OK. NULL arguments are
 * invalid; unresolvable export paths return UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_package_find_export_by_path(uasset_package* package,
                                                            const char* path, uint8_t* out_found,
                                                            uint32_t* out_export_index,
                                                            uasset_error* error);
/** Compares canonical object/package paths ASCII case-insensitively. */
UASSET_API uasset_status uasset_object_paths_equal(const char* left, const char* right,
                                                   uint8_t* out_equal, uasset_error* error);

/**
 * Hard: imports, class packages and DependsMap imports. Soft: soft package
 * declarations, soft object path package parts and registry-derived non-hard names.
 */
typedef enum uasset_dependency_category {
    /** Hard dependencies. */
    UASSET_DEPENDENCY_CATEGORY_HARD = 0,
    /** Soft and registry-derived non-hard dependencies. */
    UASSET_DEPENDENCY_CATEGORY_SOFT = 1
} uasset_dependency_category;

/** Opaque immutable, package-independent snapshot of aggregated external dependencies. */
typedef struct uasset_dependency_snapshot uasset_dependency_snapshot;

/**
 * Builds an independent owned snapshot from parsed sections without loading
 * external packages. Names are deduplicated ASCII case-insensitively within and
 * across categories in first-discovery order, excluding self-names; a non-NULL
 * out_snapshot is rejected without modification. Release with
 * uasset_dependency_snapshot_release; the snapshot can outlive the package.
 */
UASSET_API uasset_status uasset_package_read_dependencies(const uasset_package* package,
                                                          uasset_dependency_snapshot** out_snapshot,
                                                          uasset_error* error);
/** Releases a dependency snapshot; NULL is ignored. */
UASSET_API void uasset_dependency_snapshot_release(uasset_dependency_snapshot* snapshot);
/** Returns the deduplicated dependency count for a category, or 0 for NULL/invalid. */
UASSET_API uint32_t uasset_dependency_snapshot_count(const uasset_dependency_snapshot* snapshot,
                                                     uasset_dependency_category category);
/** Copies one deduplicated dependency name as a caller-owned UTF-8 string. */
UASSET_API uasset_status uasset_dependency_snapshot_get(const uasset_dependency_snapshot* snapshot,
                                                        uasset_dependency_category category,
                                                        uint32_t index,
                                                        uasset_string* out_package_name,
                                                        uasset_error* error);

/* Diagnostics and validation. */
/** Returns the diagnostic count, or 0 for NULL package. */
UASSET_API uint32_t uasset_package_diagnostic_count(uasset_package* package);
/** Copies a diagnostic's severity and message. */
UASSET_API uasset_status uasset_package_get_diagnostic(uasset_package* package, uint32_t index,
                                                       uasset_severity* out_severity,
                                                       uasset_string* out_message,
                                                       uasset_error* error);
/**
 * Validates effective in-memory structure and semantics; returns UASSET_OK when
 * valid. verify_saved_hash additionally checks SavedHash and is unsupported on
 * modified or programmatic packages. Never writes or loads external packages;
 * layered details are exposed only by the advanced report and are not persisted.
 */
UASSET_API uasset_status uasset_package_validate(uasset_package* package, uint8_t verify_saved_hash,
                                                 uasset_error* error);

/*
 * Serialization. uasset_package_write_memory allocates a buffer released with
 * uasset_buffer_release. uasset_package_write_file writes a sibling temporary file
 * and atomically replaces the destination only after verification succeeds.
 */
/** Serializes a package into a newly allocated memory buffer. */
UASSET_API uasset_status uasset_package_write_memory(uasset_package* package,
                                                     const uasset_write_options* options,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error);
/** Serializes a package and atomically replaces a destination file. */
UASSET_API uasset_status uasset_package_write_file(uasset_package* package, const char* path_utf8,
                                                   const uasset_write_options* options,
                                                   uasset_error* error);

/* Semantic object metadata, lookup, property access and safe edits. */

/** Outcome of a lookup that distinguishes absence from ambiguity. */
typedef enum uasset_lookup_result {
    /** No entry matched the query. */
    UASSET_LOOKUP_ABSENT = 0,
    /** Exactly one entry matched the query. */
    UASSET_LOOKUP_FOUND = 1,
    /** More than one entry matched the query. */
    UASSET_LOOKUP_AMBIGUOUS = 2
} uasset_lookup_result;

/** Package object table selected by object metadata and lookup helpers. */
typedef enum uasset_object_kind {
    /** Import table entry. */
    UASSET_OBJECT_IMPORT = 1,
    /** Export table entry. */
    UASSET_OBJECT_EXPORT = 2
} uasset_object_kind;

/**
 * Semantic package-level metadata from the effective in-memory package state.
 */
typedef struct uasset_package_metadata {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored package flags. */
    uint32_t package_flags;
    /** Package flags with transient bits masked out. */
    uint32_t effective_package_flags;
    /** UE4 object version, or 0 when absent. */
    int32_t file_version_ue4;
    /** UE5 object version, or 0 when absent. */
    int32_t file_version_ue5;
    /** Number of name table entries. */
    uint32_t name_count;
    /** Number of import table entries. */
    uint32_t import_count;
    /** Number of export table entries. */
    uint32_t export_count;
    /** Owned UTF-8 package name; release with uasset_string_release. */
    uasset_string package_name;
} uasset_package_metadata;

/** Semantic metadata for one import or export object. */
typedef struct uasset_object_metadata {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_object_kind value. */
    uint32_t kind;
    /** Zero-based index in the selected object table. */
    uint32_t index;
    /** Nonzero when the export is marked as an asset (exports only). */
    uint8_t is_asset;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Owned UTF-8 short object name. */
    uasset_string name;
    /** Owned UTF-8 canonical object path. */
    uasset_string path;
    /** Owned UTF-8 canonical class path; empty when absent. */
    uasset_string class_path;
} uasset_object_metadata;

/** Copies semantic package metadata; outputs are unchanged on error. */
UASSET_API uasset_status uasset_package_get_metadata(uasset_package* package,
                                                     uasset_package_metadata* out_metadata,
                                                     uasset_error* error);

/** Copies semantic metadata for one import or export object; strings are caller-owned. */
UASSET_API uasset_status uasset_package_get_object_metadata(uasset_package* package,
                                                            uasset_object_kind kind, uint32_t index,
                                                            uasset_object_metadata* out_metadata,
                                                            uasset_error* error);

/**
 * Looks up a name table entry by exact UTF-8 name text.
 *
 * out_result and out_match_count are always written on success. out_name_index
 * receives the first matching index when the result is FOUND or AMBIGUOUS and is
 * unchanged when ABSENT.
 */
UASSET_API uasset_status uasset_package_find_name(uasset_package* package, const char* name,
                                                  uasset_lookup_result* out_result,
                                                  uint32_t* out_name_index,
                                                  uint32_t* out_match_count, uasset_error* error);

/**
 * Looks up import and export objects by exact resolved object name.
 *
 * Imports are scanned in table order and then exports in table order; the first
 * match is reported with out_kind and out_index, which are unchanged when ABSENT.
 * out_result and out_match_count are always written on success.
 */
UASSET_API uasset_status uasset_package_find_object_by_name(
    uasset_package* package, const char* name, uasset_lookup_result* out_result,
    uasset_object_kind* out_kind, uint32_t* out_index, uint32_t* out_match_count,
    uasset_error* error);

/**
 * Looks up import and export objects by canonical object path using the scan
 * order and output rules of uasset_package_find_object_by_name.
 */
UASSET_API uasset_status uasset_package_find_object_by_path(
    uasset_package* package, const char* path, uasset_lookup_result* out_result,
    uasset_object_kind* out_kind, uint32_t* out_index, uint32_t* out_match_count,
    uasset_error* error);

/**
 * Immutable snapshot of one export's retained parsed property stream and names; discovery
 * (count/get_info/find) can outlive the package, but decode and edits require the live,
 * unmutated origin. Stale, mutated or other-handle inputs return UASSET_ERROR_PRESERVATION
 * unchanged; success stales it. Release with uasset_property_snapshot_release.
 */
typedef struct uasset_property_snapshot uasset_property_snapshot;

/** One top-level property descriptor. */
typedef struct uasset_property_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based non-terminating property ordinal in wire order. */
    uint32_t ordinal;
    /** Effective static array index; zero when absent. */
    int32_t array_index;
    /** Nonzero when the tag formally carried an ArrayIndex field. */
    uint8_t has_array_index;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Owned UTF-8 resolved property name. */
    uasset_string name;
    /** Owned UTF-8 resolved root property type name. */
    uasset_string type_name;
} uasset_property_info;

/**
 * Named property query with optional static array index; name matches the
 * resolved property name text exactly. struct_size may be 0 or at least
 * sizeof(uasset_property_query).
 */
typedef struct uasset_property_query {
    /** Size of this structure in bytes, or 0. */
    uint32_t struct_size;
    /** Required UTF-8 resolved property name. */
    const char* name;
    /** Nonzero to require array_index to match. */
    uint8_t has_array_index;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Required effective static array index when has_array_index is nonzero. */
    int32_t array_index;
} uasset_property_query;

/**
 * Reads one immutable property snapshot for an export using the authoritative
 * object framing and top-level property list; release success with
 * uasset_property_snapshot_release.
 */
UASSET_API uasset_status uasset_package_read_properties(uasset_package* package,
                                                        uint32_t export_index,
                                                        uasset_property_snapshot** out_snapshot,
                                                        uasset_error* error);

/** Releases a property snapshot; NULL is ignored. */
UASSET_API void uasset_property_snapshot_release(uasset_property_snapshot* snapshot);

/** Returns the number of top-level properties, or 0 for NULL. */
UASSET_API uint32_t uasset_property_snapshot_count(const uasset_property_snapshot* snapshot);

/** Copies one top-level property descriptor into out_info; strings are caller-owned. */
UASSET_API uasset_status uasset_property_snapshot_get_info(const uasset_property_snapshot* snapshot,
                                                           uint32_t ordinal,
                                                           uasset_property_info* out_info,
                                                           uasset_error* error);

/**
 * Finds a top-level property by name and optional static array index. On success
 * out_result and out_match_count are always written; out_ordinal receives the
 * first match for FOUND or AMBIGUOUS and is unchanged for ABSENT.
 */
UASSET_API uasset_status uasset_property_snapshot_find(const uasset_property_snapshot* snapshot,
                                                       const uasset_property_query* query,
                                                       uasset_lookup_result* out_result,
                                                       uint32_t* out_ordinal,
                                                       uint32_t* out_match_count,
                                                       uasset_error* error);

/**
 * Opaque immutable decoded value tree for one property. It owns all decoded text
 * and wire bytes, can outlive the package and is indexed depth-first with node
 * zero as the root; release with uasset_value_tree_release.
 */
typedef struct uasset_value_tree uasset_value_tree;

/** Semantic category of a decoded value node. */
typedef enum uasset_value_category {
    /** No value. */
    UASSET_VALUE_CATEGORY_NONE = 0,
    /** Boolean scalar. */
    UASSET_VALUE_CATEGORY_BOOL,
    /** Signed integer scalar. */
    UASSET_VALUE_CATEGORY_INTEGER,
    /** Unsigned integer scalar. */
    UASSET_VALUE_CATEGORY_UNSIGNED,
    /** Floating-point scalar. */
    UASSET_VALUE_CATEGORY_FLOAT,
    /** String scalar (FString, UTF-8 string or ANSI string). */
    UASSET_VALUE_CATEGORY_STRING,
    /** Name scalar. */
    UASSET_VALUE_CATEGORY_NAME,
    /** Enum name scalar. */
    UASSET_VALUE_CATEGORY_ENUM,
    /** Text value with decoded text fields as children. */
    UASSET_VALUE_CATEGORY_TEXT,
    /** Object or soft object reference. */
    UASSET_VALUE_CATEGORY_REFERENCE,
    /** Delegate value. */
    UASSET_VALUE_CATEGORY_DELEGATE,
    /** Field path value. */
    UASSET_VALUE_CATEGORY_FIELD_PATH,
    /** Struct value. */
    UASSET_VALUE_CATEGORY_STRUCT,
    /** Array value. */
    UASSET_VALUE_CATEGORY_ARRAY,
    /** Set value. */
    UASSET_VALUE_CATEGORY_SET,
    /** Map value. */
    UASSET_VALUE_CATEGORY_MAP,
    /** Single map entry pair. */
    UASSET_VALUE_CATEGORY_MAP_ENTRY,
    /** Optional value. */
    UASSET_VALUE_CATEGORY_OPTIONAL,
    /** Byte array value. */
    UASSET_VALUE_CATEGORY_BYTE_ARRAY,
    /** Unsupported or unknown value preserving exact wire bytes. */
    UASSET_VALUE_CATEGORY_UNKNOWN
} uasset_value_category;

/** Semantic role of a decoded value node inside its parent. */
typedef enum uasset_value_node_role {
    /** Root of the decoded value tree. */
    UASSET_VALUE_NODE_ROLE_ROOT = 0,
    /** Array element. */
    UASSET_VALUE_NODE_ROLE_ELEMENT,
    /** Removed set element. */
    UASSET_VALUE_NODE_ROLE_SET_REMOVAL,
    /** Set element. */
    UASSET_VALUE_NODE_ROLE_SET_ELEMENT,
    /** Removed map entry. */
    UASSET_VALUE_NODE_ROLE_MAP_REMOVAL,
    /** Map entry pair. */
    UASSET_VALUE_NODE_ROLE_MAP_ENTRY,
    /** Map key child. */
    UASSET_VALUE_NODE_ROLE_MAP_KEY,
    /** Map value child. */
    UASSET_VALUE_NODE_ROLE_MAP_VALUE,
    /** Optional value child. */
    UASSET_VALUE_NODE_ROLE_OPTIONAL_VALUE,
    /** Struct field. */
    UASSET_VALUE_NODE_ROLE_FIELD,
    /** Text field. */
    UASSET_VALUE_NODE_ROLE_TEXT_FIELD,
    /** Delegate field. */
    UASSET_VALUE_NODE_ROLE_DELEGATE_FIELD,
    /** Replaced override value. */
    UASSET_VALUE_NODE_ROLE_OVERRIDE_REPLACED,
    /** Removed override value. */
    UASSET_VALUE_NODE_ROLE_OVERRIDE_REMOVED,
    /** Modified override value. */
    UASSET_VALUE_NODE_ROLE_OVERRIDE_MODIFIED,
    /** Shadowed override value. */
    UASSET_VALUE_NODE_ROLE_OVERRIDE_SHADOWED,
    /** Added override value. */
    UASSET_VALUE_NODE_ROLE_OVERRIDE_ADDED,
    /** Field path segment. */
    UASSET_VALUE_NODE_ROLE_PATH_SEGMENT
} uasset_value_node_role;

/** Structural description and scalar value of one decoded value node. */
typedef struct uasset_value_node {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_value_category value. */
    uint32_t category;
    /** uasset_value_node_role value. */
    uint32_t role;
    /** Parent node index, or UINT32_MAX for the root. */
    uint32_t parent_index;
    /** First child node index, or UINT32_MAX when none. */
    uint32_t first_child;
    /** Next sibling node index, or UINT32_MAX when none. */
    uint32_t next_sibling;
    /** Number of direct children. */
    uint32_t child_count;
    /** Effective static array index of the property tag carrying this node. */
    int32_t array_index;
    /** Declared element count for container and byte-array nodes; else zero. */
    uint64_t element_count;
    /** Boolean value as 0 or 1 for BOOL nodes; else zero. */
    uint8_t boolean;
    /** Nonzero when array_index was formally serialized. */
    uint8_t has_array_index;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Signed value for INTEGER nodes widened to 64 bits; else zero. */
    int64_t signed_integer;
    /** Unsigned value for UNSIGNED nodes widened to 64 bits; else zero. */
    uint64_t unsigned_integer;
    /** Floating-point value as double for FLOAT nodes; else zero. */
    double floating_point;
} uasset_value_node;

/**
 * Decodes one property value into an immutable value tree from the originating
 * live package, applying limits (64 depth levels, 65536 nodes, 8 MiB saved bytes,
 * 4 MiB text); release success with uasset_value_tree_release.
 */
UASSET_API uasset_status uasset_property_snapshot_decode(uasset_package* package,
                                                         const uasset_property_snapshot* snapshot,
                                                         uint32_t ordinal,
                                                         uasset_value_tree** out_tree,
                                                         uasset_error* error);

/** Releases a decoded value tree; NULL is ignored. */
UASSET_API void uasset_value_tree_release(uasset_value_tree* tree);

/** Returns the number of nodes in the decoded tree, or 0 for NULL. */
UASSET_API uint32_t uasset_value_tree_node_count(const uasset_value_tree* tree);

/** Copies the structural description of one decoded node into out_node. */
UASSET_API uasset_status uasset_value_tree_get_node(const uasset_value_tree* tree,
                                                    uint32_t node_index,
                                                    uasset_value_node* out_node,
                                                    uasset_error* error);

/** Text aspect selected by uasset_value_tree_get_text. */
typedef enum uasset_value_text_field {
    /** Decoded string text of a STRING node; unsupported for other categories. */
    UASSET_VALUE_TEXT_STRING = 0,
    /** Resolved name text of a NAME, ENUM or DELEGATE node; unsupported otherwise. */
    UASSET_VALUE_TEXT_NAME = 1,
    /** Resolved canonical path of a REFERENCE node (empty for null references). */
    UASSET_VALUE_TEXT_REFERENCE = 2,
    /** Resolved field name of a struct field or root node; empty when absent. */
    UASSET_VALUE_TEXT_FIELD_NAME = 3
} uasset_value_text_field;

/** Copies one text aspect of a decoded node as a caller-owned UTF-8 string. */
UASSET_API uasset_status uasset_value_tree_get_text(const uasset_value_tree* tree,
                                                    uint32_t node_index,
                                                    uasset_value_text_field field,
                                                    uasset_string* out_text, uasset_error* error);

/** Kinds of supported scalar and text edits. */
typedef enum uasset_property_edit_kind {
    /** Boolean replacement in boolean. */
    UASSET_PROPERTY_EDIT_BOOL = 1,
    /** Signed integer replacement in integer. */
    UASSET_PROPERTY_EDIT_INT64 = 2,
    /** Unsigned integer replacement in unsigned_integer. */
    UASSET_PROPERTY_EDIT_UINT64 = 3,
    /** Floating-point replacement in floating_point. */
    UASSET_PROPERTY_EDIT_FLOAT64 = 4,
    /** Same-width string replacement in text (UTF-8); differing width is allowed
     * only when unrelated package layout and data can be preserved. */
    UASSET_PROPERTY_EDIT_STRING = 5,
    /** Existing package name replacement in text (UTF-8). */
    UASSET_PROPERTY_EDIT_NAME = 6,
    /** Existing package object replacement in text (UTF-8) or NULL for null. */
    UASSET_PROPERTY_EDIT_REFERENCE = 7
} uasset_property_edit_kind;

/**
 * One typed replacement for a selected top-level property. struct_size may be 0 or at least
 * sizeof(uasset_property_edit); the stored type must match the edit kind. Nested, container,
 * skipped, extended, unsupported layouts and unverifiable FString resizes are refused.
 */
typedef struct uasset_property_edit {
    /** Size of this structure in bytes, or 0. */
    uint32_t struct_size;
    /** uasset_property_edit_kind value. */
    uint32_t kind;
    /** Replacement for UASSET_PROPERTY_EDIT_BOOL; must be 0 or 1. */
    uint8_t boolean;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Replacement for UASSET_PROPERTY_EDIT_INT64. */
    int64_t integer;
    /** Replacement for UASSET_PROPERTY_EDIT_UINT64. */
    uint64_t unsigned_integer;
    /** Replacement for UASSET_PROPERTY_EDIT_FLOAT64. */
    double floating_point;
    /** NUL-terminated UTF-8 text for STRING or NAME edits, or the canonical object
     * path for REFERENCE edits; NULL requests a null reference. */
    const char* text;
} uasset_property_edit;

/**
 * Applies a typed edit to an originating live package's top-level property. Fixed scalars, names,
 * references are same-size; FString resizes only if preservation verifies. REFERENCE edits match
 * stored object, class, interface, weak/lazy tags and resolve text to existing import/export path;
 * lazy references accept only null/unchanged values. Stale/other-handle edits yield
 * UASSET_ERROR_PRESERVATION unchanged; unsupported layouts emit UASSET_ERROR_UNSUPPORTED_OPERATION.
 */
UASSET_API uasset_status uasset_property_snapshot_apply_edit(
    uasset_package* package, const uasset_property_snapshot* snapshot, uint32_t ordinal,
    const uasset_property_edit* edit, uasset_error* error);
/**
 * Applies one fixed-width numeric leaf edit (INT64, UINT64 or FLOAT64) to a node decoded from
 * that exact snapshot. Requires originating live package, snapshot and matching tree; wrong
 * identity/stale inputs return UASSET_ERROR_PRESERVATION unchanged; success stales the snapshot.
 */
UASSET_API uasset_status uasset_property_snapshot_apply_nested_numeric_edit(
    uasset_package* package, const uasset_property_snapshot* snapshot,
    const uasset_value_tree* tree, uint32_t node_index, const uasset_property_edit* edit,
    uasset_error* error);

/* Transactional semantic editing and object authoring. */
/** Opaque transactional edit session over a live package. */
typedef struct uasset_edit_session uasset_edit_session;
/** Semantic location kind of one property path step. */
typedef enum uasset_edit_path_step_kind {
    UASSET_EDIT_PATH_FIELD = 0,         /**< Tagged field by name and static array index. */
    UASSET_EDIT_PATH_ELEMENT = 1,       /**< Array/set element or map entry position. */
    UASSET_EDIT_PATH_MAP_KEY = 2,       /**< Key of the selected map entry. */
    UASSET_EDIT_PATH_MAP_VALUE = 3,     /**< Value of the selected map entry. */
    UASSET_EDIT_PATH_OPTIONAL_VALUE = 4 /**< Present optional value; index zero. */
} uasset_edit_path_step_kind;
/** One step in a semantic property path; pointers are borrowed for one call. */
typedef struct uasset_edit_path_step {
    /** Size (0 = sizeof); all steps must declare the same normalized value. */
    uint32_t struct_size;
    /** uasset_edit_path_step_kind value. */
    uint32_t kind;
    /** Resolved field name for FIELD steps; NULL otherwise. */
    const char* name;
    /** Effective static array index matched for FIELD steps. */
    int32_t array_index;
    /** Zero-based container/map entry position or optional value index. */
    uint32_t index;
    /** Reserved padding; must be zero. */
    uint32_t reserved;
} uasset_edit_path_step;
/** Semantic value kinds accepted by property edits; text is UTF-8. */
typedef enum uasset_edit_value_kind {
    UASSET_EDIT_VALUE_BOOL = 0,               /**< Boolean in boolean (0 or 1). */
    UASSET_EDIT_VALUE_INTEGER = 1,            /**< Signed integer in integer. */
    UASSET_EDIT_VALUE_UNSIGNED = 2,           /**< Unsigned integer in unsigned_integer. */
    UASSET_EDIT_VALUE_FLOAT = 3,              /**< Float/double in floating_point. */
    UASSET_EDIT_VALUE_STRING = 4,             /**< Standard string property from text. */
    UASSET_EDIT_VALUE_UTF8_STRING = 5,        /**< UTF-8 compact string property from text. */
    UASSET_EDIT_VALUE_ANSI_STRING = 6,        /**< ANSI compact string property from text. */
    UASSET_EDIT_VALUE_NAME = 7,               /**< Existing package name selected by text. */
    UASSET_EDIT_VALUE_ENUM = 8,               /**< Enum entry text; requires enum_resolver. */
    UASSET_EDIT_VALUE_REFERENCE = 9,          /**< Reference path text or reference_is_null. */
    UASSET_EDIT_VALUE_SOFT_REFERENCE = 10,    /**< Soft reference text or reference_is_null. */
    UASSET_EDIT_VALUE_TEXT = 11,              /**< TextProperty source string from text. */
    UASSET_EDIT_VALUE_TEXT_NONE = 12,         /**< TextProperty None history. */
    UASSET_EDIT_VALUE_DELEGATE_FUNCTION = 13, /**< Bound delegate "object-path:function". */
    UASSET_EDIT_VALUE_DELEGATE_UNBOUND = 14,  /**< Payload-free unbound delegate. */
    UASSET_EDIT_VALUE_FIELD_PATH = 15         /**< FieldPathProperty dot-separated text. */
} uasset_edit_value_kind;
/** Self-contained semantic value; pointers are borrowed for one call only. */
typedef struct uasset_edit_value {
    /** Size (0 = sizeof); when in an array, first record sets normalized stride. */
    uint32_t struct_size;
    /** uasset_edit_value_kind value. */
    uint32_t kind;
    /** Boolean payload for BOOL values; must be 0 or 1. */
    uint8_t boolean;
    /** Nonzero when REFERENCE/SOFT_REFERENCE requests an explicit null. */
    uint8_t reference_is_null;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
    /** Signed value for INTEGER values. */
    int64_t integer;
    /** Unsigned value for UNSIGNED values. */
    uint64_t unsigned_integer;
    /** Floating-point value for FLOAT values. */
    double floating_point;
    /** NUL-terminated UTF-8 text for kinds that require text. */
    const char* text;
    /** Independent map key value required for map entry insertion. */
    const struct uasset_edit_value* map_key;
    /** Independent map value required for map entry insertion. */
    const struct uasset_edit_value* map_value;
} uasset_edit_value;
/** Mutation operation applied at the end of a semantic path. */
typedef enum uasset_edit_operation {
    UASSET_EDIT_REPLACE = 0,       /**< Replace an existing value. */
    UASSET_EDIT_INSERT = 1,        /**< Insert a container element or map entry. */
    UASSET_EDIT_REMOVE = 2,        /**< Remove a field, element or map entry. */
    UASSET_EDIT_OPTIONAL_SET = 3,  /**< Make an optional property present with a value. */
    UASSET_EDIT_OPTIONAL_UNSET = 4 /**< Make an optional property absent. */
} uasset_edit_operation;
/**
 * Optional enum membership callback for ENUM values; must not re-enter the
 * session (no apply/commit/rollback; release defers). Return UASSET_OK when
 * entry_name is a valid entry of enum_type_path, otherwise failure status.
 */
typedef uasset_status (*uasset_edit_enum_resolver)(void* user_data, const char* enum_type_path,
                                                   const char* entry_name, uasset_error* error);
/** One path-addressed property mutation request; inputs are borrowed for the call. */
typedef struct uasset_edit_property_request {
    /** Size of this structure in bytes; zero or at least sizeof(*this). */
    uint32_t struct_size;
    /** uasset_edit_operation value. */
    uint32_t operation;
    /** Reserved padding; must be zero. */
    uint32_t reserved;
    /** Contiguous path (>=1 step); stride is step zero's normalized struct_size; all equal. */
    const uasset_edit_path_step* path;
    /** Number of path steps. */
    size_t path_count;
    /** Value for replace/insert/optional-set; NULL for remove/optional-unset. */
    const uasset_edit_value* value;
    /** Opaque pointer passed unchanged to enum_resolver. */
    void* enum_user_data;
    /** Optional enum resolver; ENUM edits fail unresolved without it. */
    uasset_edit_enum_resolver enum_resolver;
} uasset_edit_property_request;
/** Object authoring operation applied by uasset_edit_session_apply_object. */
typedef enum uasset_edit_object_operation {
    UASSET_EDIT_OBJECT_CREATE = 0,    /**< Create a new empty ordinary object export. */
    UASSET_EDIT_OBJECT_DUPLICATE = 1, /**< Duplicate an existing export. */
    UASSET_EDIT_OBJECT_MODIFY = 2,    /**< Update selected fields of an export. */
    UASSET_EDIT_OBJECT_REMOVE = 3     /**< Remove an existing export. */
} uasset_edit_object_operation;
/** Field-selection and behavior bits for uasset_edit_object_request.flags. */
enum {
    UASSET_EDIT_OBJECT_HAS_CLASS = 1U << 0,         /**< Apply class_path. */
    UASSET_EDIT_OBJECT_HAS_SUPER = 1U << 1,         /**< Apply super_path. */
    UASSET_EDIT_OBJECT_HAS_TEMPLATE = 1U << 2,      /**< Apply template_path. */
    UASSET_EDIT_OBJECT_HAS_OUTER = 1U << 3,         /**< Apply outer_path. */
    UASSET_EDIT_OBJECT_HAS_FLAGS = 1U << 4,         /**< Apply object_flags. */
    UASSET_EDIT_OBJECT_HAS_IS_ASSET = 1U << 5,      /**< Apply is_asset. */
    UASSET_EDIT_OBJECT_REMAP_REFERENCES = 1U << 6,  /**< Remap duplicate source references. */
    UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS = 1U << 7 /**< Remove owned descendants too. */
};
/**
 * One semantic object authoring request; paths are canonical object paths
 * resolved ASCII case-insensitively. Missing names and imports are created
 * automatically; pointers are borrowed for the call only.
 */
typedef struct uasset_edit_object_request {
    /** Size of this structure in bytes; zero or at least sizeof(uasset_edit_object_request). */
    uint32_t struct_size;
    /** uasset_edit_object_operation value. */
    uint32_t operation;
    /** UASSET_EDIT_OBJECT_* field-selection and behavior bits. */
    uint32_t flags;
    /** Reserved padding; must be zero. */
    uint32_t reserved;
    /** Source/target object path (required for every operation). */
    const char* path;
    /** Duplicate destination or remove replacement path; NULL unused. */
    const char* destination;
    /** Class object path for create or modify. */
    const char* class_path;
    /** Super object path for create or modify. */
    const char* super_path;
    /** Template/archetype object path for modify or duplicate. */
    const char* template_path;
    /** Explicit outer object path; NULL derives outer from path. */
    const char* outer_path;
    /** Persisted object flags when HAS_FLAGS is set. */
    uint32_t object_flags;
    /** Nonzero when HAS_IS_ASSET marks the export as an asset. */
    uint8_t is_asset;
    /** Reserved padding; zero. */
    uint8_t reserved2[3];
} uasset_edit_object_request;
/**
 * Begins an isolated transactional edit session over package; the live package
 * must outlive it and stays unchanged until commit. Nested sessions are rejected
 * and on failure out_session is unchanged; release with
 * uasset_edit_session_release.
 */
UASSET_API uasset_status uasset_package_edit_begin(uasset_package* package,
                                                   uasset_edit_session** out_session,
                                                   uasset_error* error);
/**
 * Releases a session, discarding staged changes; NULL is ignored. Resolver
 * callback release defers until the outer call returns; session then closes.
 */
UASSET_API void uasset_edit_session_release(uasset_edit_session* session);
/**
 * Discards staged changes and closes the session; NULL/closed is a no-op and
 * resolver-callback calls are ignored while busy.
 */
UASSET_API void uasset_edit_session_rollback(uasset_edit_session* session);
/**
 * Validates, serializes and publishes staged changes into the live package. On
 * success the session closes; on failure it stays open, staged and live state
 * unchanged (concurrent live mutation gives UASSET_ERROR_PRESERVATION). Use the
 * normal writer afterwards.
 */
UASSET_API uasset_status uasset_edit_session_commit(uasset_edit_session* session,
                                                    const uasset_write_options* options,
                                                    uasset_error* error);
/**
 * Applies one atomic path-addressed property mutation to the staged export
 * named by export_path; failure leaves staged and live state unchanged.
 */
UASSET_API uasset_status uasset_edit_session_apply_property(
    uasset_edit_session* session, const char* export_path,
    const uasset_edit_property_request* request, uasset_error* error);
/**
 * Applies one object authoring operation to the staged package; missing names,
 * imports and payloads are created and unsupported layouts fail unchanged.
 */
UASSET_API uasset_status uasset_edit_session_apply_object(uasset_edit_session* session,
                                                          const uasset_edit_object_request* request,
                                                          uasset_error* error);
#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_H */
