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
#define LU_API __declspec(dllexport)
#else
#define LU_API __declspec(dllimport)
#endif
#else
#define LU_API
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define LU_API __attribute__((visibility("default")))
#else
#define LU_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Version of the public package-info structure layout.
 */
#define LU_PACKAGE_INFO_VERSION 1U

/**
 * Status codes returned by the public C API.
 */
typedef enum lu_status {
    /** Operation succeeded. */
    LU_OK = 0,
    /** A required pointer, index, option, or input value was invalid. */
    LU_ERROR_INVALID_ARGUMENT = 1,
    /** A filesystem or stream read/write operation failed. */
    LU_ERROR_IO = 2,
    /** Package or custom version is outside the supported range. */
    LU_ERROR_UNSUPPORTED_VERSION = 3,
    /** Cooked package content or cooked/filtered package flags are unsupported. */
    LU_ERROR_UNSUPPORTED_COOKED = 4,
    /** A cooked split segment (or companion segment) is unsupported. */
    LU_ERROR_UNSUPPORTED_SEGMENT = 5,
    /** Unversioned properties or a zero-version package are unsupported. */
    LU_ERROR_UNSUPPORTED_UNVERSIONED = 6,
    /** A container format or sidecar input type is unsupported. */
    LU_ERROR_UNSUPPORTED_CONTAINER = 7,
    /** A text structured-archive input format is unsupported. */
    LU_ERROR_UNSUPPORTED_TEXT_FORMAT = 8,
    /** Legacy package compression fields/chunks are unsupported. */
    LU_ERROR_UNSUPPORTED_COMPRESSION = 9,
    /** Input bytes violate the package structure or bounds. */
    LU_ERROR_MALFORMED_STRUCTURE = 10,
    /** A tagged property stream violates property encoding rules. */
    LU_ERROR_MALFORMED_PROPERTY = 11,
    /** A schema required to interpret the requested data is unresolved. */
    LU_ERROR_SCHEMA_UNRESOLVED = 12,
    /** Recomputed SavedHash does not match the stored value. */
    LU_ERROR_HASH_MISMATCH = 13,
    /** The operation would fail to preserve opaque or original package bytes. */
    LU_ERROR_PRESERVATION = 14,
    /** The requested mutation is unsupported for this package. */
    LU_ERROR_UNSUPPORTED_OPERATION = 15,
    /** Internal failure, including output allocation failure. */
    LU_ERROR_INTERNAL = 16
} lu_status;

/**
 * Severity of a package diagnostic.
 */
typedef enum lu_severity {
    LU_SEVERITY_INFO = 0,
    LU_SEVERITY_WARNING = 1,
    LU_SEVERITY_ERROR = 2
} lu_severity;

/**
 * Classification of an index in the package import/export tables.
 */
typedef enum lu_reference_kind {
    LU_REFERENCE_NULL = 0,
    LU_REFERENCE_EXPORT = 1,
    LU_REFERENCE_IMPORT = 2,
    LU_REFERENCE_INVALID = 3
} lu_reference_kind;

/**
 * Bounded error diagnostic returned by public API functions.
 *
 * The struct is initialized by library functions (or lu_error_clear); callers
 * may pass NULL where an error output is accepted. String fields are
 * NUL-terminated and truncated to their fixed capacities if necessary.
 */
typedef struct lu_error {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Status code corresponding to category. */
    lu_status code;
    /** Severity of the recorded failure (LU_SEVERITY_ERROR for failures). */
    lu_severity severity;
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
    /** Reserved padding; must be zero. */
    uint8_t reserved[6];
    /** Logical section/object/property path when known; NUL-terminated. */
    char path[256];
    /** Offending value/limit description when known; NUL-terminated. */
    char limit[128];
    /** Nonzero when this failure carries custom-version context fields. */
    uint8_t has_custom_version;
    /** Nonzero when custom_version_bound is meaningful. */
    uint8_t has_custom_version_bound;
    /** Reserved padding; must be zero. */
    uint8_t custom_version_reserved[2];
    /** Custom-version GUID key words A..D when has_custom_version is nonzero. */
    uint32_t custom_version_key_words[4];
    /** Stored custom-version revision value when has_custom_version is nonzero. */
    int32_t custom_version_stored;
    /**
     * Allowed custom-version bound when has_custom_version_bound is nonzero:
     * zero for a negative-revision minimum, or the registered latest supported
     * revision for a newer-revision failure.
     */
    int32_t custom_version_bound;
} lu_error;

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
    /** Reserved padding; must be zero. */
    uint8_t reserved[6];
} lu_write_options;

/**
 * UTF-8 string whose data buffer is owned by the library.
 *
 * Results allocated by the library must be released with lu_string_release.
 */
typedef struct lu_string {
    /** NUL-terminated UTF-8 bytes; NULL after release. */
    char* data;
    /** Length of data in bytes, excluding the NUL terminator. */
    size_t length;
} lu_string;

/**
 * In-package FName reference consisting of an index into the name table and
 * an instance number used to disambiguate names.
 */
typedef struct lu_name_ref {
    /** Name table index; must be non-negative. */
    int32_t index;
    /** FName number suffix; zero for an unsuffixed name. */
    int32_t number;
} lu_name_ref;

/**
 * Snapshot of package summary metadata returned by lu_package_get_info.
 *
 * All fields are filled by the library, which also sets struct_size.
 */
typedef struct lu_package_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Raw package flags stored in the summary. */
    uint32_t package_flags;
    /** Package flags with transient bits masked out. */
    uint32_t effective_package_flags;
    /** Legacy (-9 style) file version value. */
    int32_t legacy_file_version;
    /** Legacy UE3 version value. */
    int32_t legacy_ue3_version;
    /** UE4 object version, or 0 when not present. */
    int32_t file_version_ue4;
    /** UE5 object version, or 0 when not present. */
    int32_t file_version_ue5;
    /** Licensee version. */
    int32_t file_version_licensee;
    /** Number of custom version entries. */
    uint32_t custom_version_count;
    /** Number of name table entries. */
    uint32_t name_count;
    /** Number of import table entries. */
    uint32_t import_count;
    /** Number of export table entries. */
    uint32_t export_count;
    /** Number of per-export dependency lists present in the depends map. */
    uint32_t depends_export_count;
    /** Number of soft package references. */
    uint32_t soft_package_reference_count;
    /** Number of soft object paths. */
    uint32_t soft_object_path_count;
    /** Total serialized header size in bytes. */
    int32_t total_header_size;
    /** File offset of bulk data, or negative when absent. */
    int64_t bulk_data_start_offset;
    /** File offset of the payload TOC, or negative when absent. */
    int64_t payload_toc_offset;
    /**
     * File offset of data resources. Both -1 and 0 are treated as absent for
     * accepted packages; positive values are rejected as cooked.
     */
    int32_t data_resource_offset;
    /** Nonzero when the package carries a SavedHash field. */
    uint32_t has_saved_hash;
    /** Nonzero when the SavedHash was verified during load or validation. */
    uint32_t saved_hash_verified;
    /** Stored 20-byte Blake3 SavedHash digest. */
    uint8_t saved_hash[20];
    /** Nonzero when a package trailer is present. */
    uint8_t has_trailer;
    /** Nonzero when the package uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Reserved padding. */
    uint8_t reserved[2];
    /** Number of diagnostics attached to the package. */
    uint32_t diagnostic_count;
} lu_package_info;

/**
 * Import table entry exposed through the public C ABI.
 */
typedef struct lu_import_info {
    /** Class package name. */
    lu_name_ref class_package;
    /** Class name. */
    lu_name_ref class_name;
    /** Outer import/export index, negative for imports, positive for exports. */
    int32_t outer_index;
    /** Object name. */
    lu_name_ref object_name;
    /** Package name when has_package_name is nonzero. */
    lu_name_ref package_name;
    /** Nonzero when package_name is serialized. */
    uint8_t has_package_name;
    /** Nonzero when the import is optional. */
    uint8_t import_optional;
    /** Reserved padding. */
    uint8_t reserved[2];
} lu_import_info;

/**
 * Export table entry exposed through the public C ABI.
 */
typedef struct lu_export_info {
    /** Class object package index. */
    int32_t class_index;
    /** Super object package index. */
    int32_t super_index;
    /** Template object package index. */
    int32_t template_index;
    /** Outer object package index. */
    int32_t outer_index;
    /** Object name. */
    lu_name_ref object_name;
    /** Raw object flags. */
    uint32_t object_flags;
    /** Serialized payload size in bytes. */
    int64_t serial_size;
    /** Serialized payload file offset. */
    int64_t serial_offset;
    /** Nonzero when the export is forced. */
    uint8_t forced_export;
    /** Nonzero when the export is not for client. */
    uint8_t not_for_client;
    /** Nonzero when the export is not for server. */
    uint8_t not_for_server;
    /** Nonzero when the export is an inherited instance. */
    uint8_t is_inherited_instance;
    /** Nonzero when not always loaded for editor game. */
    uint8_t not_always_loaded_for_editor_game;
    /** Nonzero when the export is an asset. */
    uint8_t is_asset;
    /** Nonzero when a public hash should be generated. */
    uint8_t generate_public_hash;
    /** Nonzero when script serialization offsets are present. */
    uint8_t has_script_offsets;
    /** Export-level package flags. */
    uint32_t package_flags;
    /** First preload index in a loaded export, or -1 when none. When creating an
     * uncooked export, explicitly set this to -1 and keep all four counts zero. */
    int32_t first_export_dependency;
    /** Count of serialization-before-serialization dependencies. */
    int32_t serialization_before_serialization_dependencies;
    /** Count of create-before-serialization dependencies. */
    int32_t create_before_serialization_dependencies;
    /** Count of serialization-before-create dependencies. */
    int32_t serialization_before_create_dependencies;
    /** Count of create-before-create dependencies. */
    int32_t create_before_create_dependencies;
    /** Script serialization start offset within the payload. */
    int64_t script_serialization_start_offset;
    /** Script serialization end offset within the payload. */
    int64_t script_serialization_end_offset;
    /** Legacy per-export PackageGuid words A..D when has_package_guid is nonzero. */
    uint32_t package_guid_words[4];
    /** Nonzero when the legacy PackageGuid field was serialized (UE5 < 1005). */
    uint8_t has_package_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_export_info;

/**
 * Opaque handle to a parsed or programmatically created package.
 */
typedef struct lu_package lu_package;

/* Version and error helpers. */
/**
 * Returns the project name constant ("libuasset").
 *
 * The returned pointer points to static storage and must not be freed.
 */
LU_API const char* lu_project_name(void);
/**
 * Returns the library version string.
 *
 * The returned pointer remains valid for the lifetime of the process and must
 * not be freed.
 */
LU_API const char* lu_version_string(void);
/**
 * Returns a stable machine-readable name for a status code.
 *
 * @param status Status value to name.
 * @return Static string; unknown values map to "internal-error".
 */
LU_API const char* lu_status_name(lu_status status);
/**
 * Resets an error struct to the empty state and sets its struct_size.
 *
 * @param error Error struct to clear; NULL is ignored.
 */
LU_API void lu_error_clear(lu_error* error);
/**
 * Frees the heap buffer of a string returned by the library.
 *
 * @param string String to release; NULL is ignored. The struct is reset.
 */
LU_API void lu_string_release(lu_string* string);
/**
 * Frees a buffer returned by lu_package_write_memory.
 *
 * @param data Buffer pointer returned by the library; NULL is ignored.
 */
LU_API void lu_buffer_release(uint8_t* data);
/**
 * Initializes open options to all zero with the current struct_size.
 *
 * @param options Options to initialize; NULL is ignored.
 */
LU_API void lu_open_options_init(lu_open_options* options);
/**
 * Initializes write options with verification enabled and current struct_size.
 *
 * @param options Options to initialize; NULL is ignored.
 */
LU_API void lu_write_options_init(lu_write_options* options);

/*
 * Package lifetime:
 * - A lu_package returned by an open/create function is owned by the caller
 *   and must be released with lu_package_release.
 * - Functions taking lu_package* do not transfer ownership.
 * - Error outputs may be NULL; when non-NULL they are cleared on success and
 *   filled with a bounded diagnostic on failure.
 *
 * Thread-safety contract:
 * - Operations on independent lu_package handles are safe to run concurrently,
 *   including open/create/write/query/validate/release of separate handles.
 * - Read-only queries on the same handle are safe to run concurrently provided
 *   no other thread mutates or releases that handle.
 * - The same handle is NOT safe for concurrent mutation, or concurrent
 *   mutation and any other operation. Callers must serialize such access.
 * - Process-global custom-version registration is internally synchronized;
 *   callers do not need an external lock for that registration API.
 * - Error structs, output strings/buffers and callback contexts must not be
 *   shared between concurrent calls.
 */
/**
 * Opens and parses a package from a file path encoded as UTF-8.
 *
 * @param path_utf8 Non-empty UTF-8 path to a package file.
 * @param options Optional open options; NULL uses defaults.
 * @param error Optional error output.
 * @return New package handle owned by the caller, or NULL on failure.
 */
LU_API lu_package* lu_package_open_file(const char* path_utf8, const lu_open_options* options,
                                        lu_error* error);
/**
 * Opens and parses a package from an in-memory buffer.
 *
 * The package retains its own copy of the bytes, so the caller may reuse the
 * input buffer after this function returns.
 *
 * @param data Input bytes; may be NULL only when size is 0.
 * @param size Number of input bytes.
 * @param options Optional open options; NULL uses defaults.
 * @param error Optional error output.
 * @return New package handle owned by the caller, or NULL on failure.
 */
LU_API lu_package* lu_package_open_memory(const uint8_t* data, size_t size,
                                          const lu_open_options* options, lu_error* error);
/**
 * Creates an empty programmatic package suitable for table additions.
 *
 * @param error Optional error output.
 * @return New package handle owned by the caller, or NULL on failure.
 */
LU_API lu_package* lu_package_create(lu_error* error);
/**
 * Releases a package handle and all memory it owns.
 *
 * @param package Package to release; NULL is ignored.
 */
LU_API void lu_package_release(lu_package* package);

/* Package metadata and table queries. */
/**
 * Copies summary metadata for a package into out_info.
 *
 * @param package Non-NULL package handle.
 * @param out_info Non-NULL output struct overwritten by the library.
 * @param error Optional error output.
 * @return LU_OK on success or LU_ERROR_INVALID_ARGUMENT on invalid arguments.
 */
LU_API lu_status lu_package_get_info(lu_package* package, lu_package_info* out_info,
                                     lu_error* error);
/**
 * Returns the number of names, or 0 for NULL package.
 */
LU_API uint32_t lu_package_name_count(lu_package* package);
/**
 * Returns the number of imports, or 0 for NULL package.
 */
LU_API uint32_t lu_package_import_count(lu_package* package);
/**
 * Returns the number of exports, or 0 for NULL package.
 */
LU_API uint32_t lu_package_export_count(lu_package* package);

/*
 * Returned lu_string values own heap memory allocated by the library and must
 * be released with lu_string_release.
 */
/**
 * Resolves a raw name table index to a UTF-8 string.
 *
 * @param package Non-NULL package handle.
 * @param name_index Index into the name table.
 * @param out_string Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT for invalid arguments/index, or
 *         LU_ERROR_INTERNAL if allocation fails.
 */
LU_API lu_status lu_package_get_name(lu_package* package, uint32_t name_index,
                                     lu_string* out_string, lu_error* error);
/**
 * Resolves an FName reference to a UTF-8 string, appending "_<number>" when
 * the reference number is nonzero.
 *
 * @param package Non-NULL package handle.
 * @param name FName reference to resolve.
 * @param out_string Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or a status describing the invalid reference/allocation error.
 */
LU_API lu_status lu_package_resolve_name(lu_package* package, lu_name_ref name,
                                         lu_string* out_string, lu_error* error);
/**
 * Copies an import table entry into out_info.
 *
 * @param package Non-NULL package handle.
 * @param import_index Index into the import table.
 * @param out_info Non-NULL output struct overwritten by the library.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_import(lu_package* package, uint32_t import_index,
                                       lu_import_info* out_info, lu_error* error);
/**
 * Copies an export table entry into out_info.
 *
 * @param package Non-NULL package handle.
 * @param export_index Index into the export table.
 * @param out_info Non-NULL output struct overwritten by the library.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_export(lu_package* package, uint32_t export_index,
                                       lu_export_info* out_info, lu_error* error);

/*
 * Raw export payload access. The returned pointer is owned by the package and
 * is valid until the package is released or any modification operation on the
 * package is called. Do not free the returned pointer.
 */
/**
 * Returns a borrowed view of an export's raw serialized payload.
 *
 * @param package Non-NULL package handle.
 * @param export_index Index into the export table.
 * @param out_data Non-NULL output pointer receiving package-owned bytes.
 * @param out_size Non-NULL output receiving the byte count.
 * @param error Optional error output.
 * @return LU_OK, or LU_ERROR_INVALID_ARGUMENT when arguments are invalid or
 *         the export index/payload is unavailable.
 */
LU_API lu_status lu_package_get_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t** out_data, size_t* out_size,
                                               lu_error* error);

/* Reference and dependency queries. */
/**
 * Classifies a package index as null, local export, import, or invalid.
 *
 * @param package Non-NULL package handle.
 * @param package_index Raw package index to classify.
 * @param out_kind Non-NULL output classification.
 * @param out_resolved_index Non-NULL output receiving the resolved table index
 *        (-1 when there is no resolved index).
 * @param error Optional error output.
 * @return LU_OK, or LU_ERROR_INVALID_ARGUMENT when pointer arguments are NULL.
 */
LU_API lu_status lu_package_classify_reference(lu_package* package, int32_t package_index,
                                               lu_reference_kind* out_kind,
                                               int32_t* out_resolved_index, lu_error* error);
/**
 * Resolves a package index to its dotted object path string.
 *
 * @param package Non-NULL package handle.
 * @param package_index Package index to resolve.
 * @param out_path Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK, an error status for malformed/cyclic outer chains, or
 *         LU_ERROR_INVALID_ARGUMENT for invalid arguments.
 */
LU_API lu_status lu_package_resolve_reference(lu_package* package, int32_t package_index,
                                              lu_string* out_path, lu_error* error);
/*
 * Path equality and redirect policy:
 * - lu_package_resolve_reference returns the stored canonical path; core
 *   redirects, redirector fix-ups and external package loading are never
 *   applied implicitly, and stored reference bytes are preserved.
 * - Identity comparison is case-insensitive for package/name path segments
 *   while stored case is retained for rewrite. Use lu_object_paths_equal for
 *   that comparison.
 */
/**
 * Compares two canonical object/package paths case-insensitively (ASCII).
 *
 * @param left Non-NULL UTF-8 path.
 * @param right Non-NULL UTF-8 path.
 * @param out_equal Non-NULL output receiving 1 when equal, 0 otherwise.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for NULL arguments.
 */
LU_API lu_status lu_object_paths_equal(const char* left, const char* right, uint8_t* out_equal,
                                       lu_error* error);
/**
 * Returns the number of exports with dependency lists, or 0 for NULL package.
 */
LU_API uint32_t lu_package_depends_export_count(lu_package* package);
/**
 * Returns the dependency count for an export, or 0 on NULL/invalid input.
 *
 * When package or export_index is invalid, an error is written if provided.
 *
 * @param package Package handle.
 * @param export_index Export whose dependency list is queried.
 * @param error Optional error output.
 */
LU_API uint32_t lu_package_depends_count(lu_package* package, uint32_t export_index,
                                         lu_error* error);
/**
 * Returns a package index from an export's dependency list.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export whose dependency list is queried.
 * @param dependency_index Index within that dependency list.
 * @param out_package_index Non-NULL output receiving the raw package index.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for NULL arguments/out-of-range.
 */
LU_API lu_status lu_package_get_depends(lu_package* package, uint32_t export_index,
                                        uint32_t dependency_index, int32_t* out_package_index,
                                        lu_error* error);
/**
 * Returns the number of soft package references, or 0 for NULL package.
 */
LU_API uint32_t lu_package_soft_package_reference_count(lu_package* package);
/**
 * Copies a soft package reference name.
 *
 * @param package Non-NULL package handle.
 * @param index Index into the soft package reference list.
 * @param out_name Non-NULL output name reference.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_soft_package_reference(lu_package* package, uint32_t index,
                                                       lu_name_ref* out_name, lu_error* error);
/**
 * Returns the number of soft object paths, or 0 for NULL package.
 */
LU_API uint32_t lu_package_soft_object_path_count(lu_package* package);
/**
 * Formats a soft object path as a UTF-8 string.
 *
 * @param package Non-NULL package handle.
 * @param index Index into the soft object path table.
 * @param out_path Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_soft_object_path(lu_package* package, uint32_t index,
                                                 lu_string* out_path, lu_error* error);

/* Diagnostics and validation. */
/**
 * Returns the number of diagnostics, or 0 for NULL package.
 */
LU_API uint32_t lu_package_diagnostic_count(lu_package* package);
/**
 * Copies a diagnostic's severity and message.
 *
 * @param package Non-NULL package handle.
 * @param index Index into the diagnostic list.
 * @param out_severity Non-NULL output severity.
 * @param out_message Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_diagnostic(lu_package* package, uint32_t index,
                                           lu_severity* out_severity, lu_string* out_message,
                                           lu_error* error);
/**
 * Validates the package, optionally recomputing its SavedHash.
 *
 * Verification applies when verify_saved_hash is nonzero and the package was
 * loaded from source without modification; otherwise the package is
 * self-serialized and validated. A zero verify_saved_hash returns LU_OK.
 *
 * @param package Non-NULL package handle.
 * @param verify_saved_hash Nonzero to verify the stored SavedHash.
 * @param error Optional error output.
 * @return LU_OK or a validation/serialization error status.
 */
LU_API lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash,
                                     lu_error* error);

/* Supported package modifications (programmatic packages allow table additions). */
/**
 * Replaces an export's serialized payload and script offset range.
 *
 * @param package Non-NULL package handle.
 * @param export_index Index into the export table.
 * @param data Payload bytes; may be NULL only when size is 0.
 * @param size Number of payload bytes.
 * @param script_start Script serialization start offset within the payload.
 * @param script_end Exclusive end offset. Use exactly (0,0) for no script;
 * otherwise the package must store these fields and 0 <= start < end <= size.
 * @param error Optional error output.
 * @return LU_OK or an error describing invalid arguments/ranges.
 */
LU_API lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t* data, size_t size,
                                               int64_t script_start, int64_t script_end,
                                               lu_error* error);
/**
 * Sets the package flags, rejecting unversioned/cooked flags.
 *
 * @param package Non-NULL package handle.
 * @param flags New package flag bits.
 * @param error Optional error output.
 * @return LU_OK, LU_ERROR_UNSUPPORTED_UNVERSIONED,
 *         LU_ERROR_UNSUPPORTED_COOKED, or an argument error.
 */
LU_API lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags,
                                              lu_error* error);

/* Programmatic package creation helpers. */
/**
 * Adds a UTF-8 name to a programmatic package, deduplicating equal names.
 *
 * @param package Non-NULL programmatic package handle.
 * @param utf8_name Non-NULL valid UTF-8 name.
 * @param out_name_index Non-NULL output receiving the table index.
 * @param error Optional error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT for invalid UTF-8/full table, or
 *         LU_ERROR_UNSUPPORTED_OPERATION for a loaded package.
 */
LU_API lu_status lu_package_add_name(lu_package* package, const char* utf8_name,
                                     uint32_t* out_name_index, lu_error* error);
/**
 * Appends an import entry to a programmatic package.
 *
 * @param package Non-NULL programmatic package handle.
 * @param info Non-NULL import description.
 * @param out_import_index Non-NULL output receiving the new index.
 * @param error Optional error output.
 * @return LU_OK or an error describing invalid references/package kind.
 */
LU_API lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                       uint32_t* out_import_index, lu_error* error);
/**
 * Appends an export entry and its initial payload to a programmatic package.
 *
 * @param package Non-NULL programmatic package handle.
 * @param info Non-NULL export description.
 * @param payload Payload bytes; may be NULL only when payload_size is 0.
 * @param payload_size Number of payload bytes.
 * @param out_export_index Non-NULL output receiving the new index.
 * @param error Optional error output.
 * @return LU_OK or an error describing invalid references/ranges/package kind.
 */
LU_API lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                       const uint8_t* payload, size_t payload_size,
                                       uint32_t* out_export_index, lu_error* error);

/*
 * Serialization. lu_package_write_memory allocates a buffer that must be
 * released with lu_buffer_release. lu_package_write_file writes a temporary
 * file next to the target and atomically replaces the destination only after
 * serialization and verification succeed.
 */
/**
 * Serializes a package into a newly allocated memory buffer.
 *
 * @param package Non-NULL package handle.
 * @param options Optional write options; NULL uses defaults.
 * @param out_data Non-NULL output receiving a malloc'd buffer to release with
 *        lu_buffer_release.
 * @param out_size Non-NULL output receiving the buffer size.
 * @param error Optional error output.
 * @return LU_OK or a serialization/argument/internal error status.
 */
LU_API lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                         uint8_t** out_data, size_t* out_size, lu_error* error);
/**
 * Serializes a package and atomically replaces a destination file.
 *
 * A temporary file is written beside path_utf8 and renamed over the target
 * only after serialization and any requested verification succeed.
 *
 * @param package Non-NULL package handle.
 * @param path_utf8 Non-empty UTF-8 destination path.
 * @param options Optional write options; NULL uses defaults.
 * @param error Optional error output.
 * @return LU_OK, an argument/serialization error, or LU_ERROR_IO.
 */
LU_API lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                       const lu_write_options* options, lu_error* error);

#ifdef __cplusplus
}
#endif

#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_metadata_sections.h>

#endif /* LIBUASSET_LIBUASSET_H */
