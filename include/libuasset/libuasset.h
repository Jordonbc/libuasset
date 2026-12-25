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
    /** A filesystem, stream, or memory operation failed. */
    LU_ERROR_IO = 2,
    /** Package or custom version is outside the supported range. */
    LU_ERROR_UNSUPPORTED_VERSION = 3,
    /** Cooked package content or cooked/filtered package flags are unsupported. */
    LU_ERROR_UNSUPPORTED_COOKED = 4,
    /** A cooked split segment or companion segment is unsupported. */
    LU_ERROR_UNSUPPORTED_SEGMENT = 5,
    /** Unversioned properties or a zero-version package are unsupported. */
    LU_ERROR_UNSUPPORTED_UNVERSIONED = 6,
    /** A container format or sidecar input type is unsupported. */
    LU_ERROR_UNSUPPORTED_CONTAINER = 7,
    /** A text structured-archive input format is unsupported. */
    LU_ERROR_UNSUPPORTED_TEXT_FORMAT = 8,
    /** Legacy package compression fields or chunks are unsupported. */
    LU_ERROR_UNSUPPORTED_COMPRESSION = 9,
    /** Input bytes violate package structure or bounds. */
    LU_ERROR_MALFORMED_STRUCTURE = 10,
    /** A tagged property stream violates property encoding rules. */
    LU_ERROR_MALFORMED_PROPERTY = 11,
    /** A schema required to interpret the requested data is unresolved. */
    LU_ERROR_SCHEMA_UNRESOLVED = 12,
    /** Recomputed SavedHash does not match the stored value. */
    LU_ERROR_HASH_MISMATCH = 13,
    /** The operation could not preserve opaque or original package bytes. */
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
 * Semantic validation policy used when opening packages and building reports.
 *
 * Lenient mode keeps semantic anomalies as warnings and accepts otherwise
 * structurally valid packages. Strict mode escalates semantic diagnostics to
 * errors and rejects at open. Suppress-warnings hides semantic warning
 * diagnostics without failing while retaining findings for later reports.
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
 * Bounded error diagnostic returned by public API functions.
 *
 * Library functions initialize the struct (or lu_error_clear does); callers
 * may pass NULL wherever an error output is accepted. String fields are
 * NUL-terminated and truncated to their fixed capacities when necessary.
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
} lu_error;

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
 * In-package FName reference: a name-table index plus a disambiguating number.
 */
typedef struct lu_name_ref {
    /** Name table index; must be non-negative. */
    int32_t index;
    /** FName number suffix; zero for an unsuffixed name. */
    int32_t number;
} lu_name_ref;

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
     * Compatibility compares numeric versions and changelist ordering.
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
} lu_write_options;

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
    /** Nonzero when the export is a localized (inherited) instance. */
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

/* Version, error, string, and option helpers. */
/** Returns the static project name constant ("libuasset"). */
LU_API const char* lu_project_name(void);
/** Returns the static library version string. */
LU_API const char* lu_version_string(void);
/** Returns a stable machine-readable name for a status code. */
LU_API const char* lu_status_name(lu_status status);
/** Clears an error struct and sets its struct_size; NULL is ignored. */
LU_API void lu_error_clear(lu_error* error);
/** Releases a library-allocated lu_string; NULL is ignored. */
LU_API void lu_string_release(lu_string* string);
/** Releases a buffer returned by lu_package_write_memory; NULL is ignored. */
LU_API void lu_buffer_release(uint8_t* data);
/** Initializes open options to defaults (all zero); NULL is ignored. */
LU_API void lu_open_options_init(lu_open_options* options);
/** Initializes write options with verification enabled; NULL is ignored. */
LU_API void lu_write_options_init(lu_write_options* options);

/*
 * Package lifetime and thread safety:
 * - A lu_package returned by open/create is owned by the caller and must be
 *   released with lu_package_release. Functions taking lu_package* do not
 *   transfer ownership.
 * - Error outputs may be NULL; when non-NULL they are cleared on success and
 *   filled with a bounded diagnostic on failure.
 * - Operations on independent handles are safe to run concurrently. Read-only
 *   queries on one handle are safe concurrently while no thread mutates or
 *   releases it. Concurrent mutation or mutation mixed with any other access
 *   requires caller serialization. Custom-version registration is internally
 *   synchronized. Error structs, owned outputs, callback contexts and returned
 *   borrowed pointers must not be shared between concurrent calls.
 */
/** Opens and parses a package from a UTF-8 file path. */
LU_API lu_package* lu_package_open_file(const char* path_utf8, const lu_open_options* options,
                                        lu_error* error);
/** Opens and parses a package from a copied in-memory buffer. */
LU_API lu_package* lu_package_open_memory(const uint8_t* data, size_t size,
                                          const lu_open_options* options, lu_error* error);
/** Creates an empty programmatic package suitable for table additions. */
LU_API lu_package* lu_package_create(lu_error* error);
/** Releases a package handle and all memory it owns; NULL is ignored. */
LU_API void lu_package_release(lu_package* package);

/* Package summary and table queries. */
/** Copies summary metadata for a package into out_info. */
LU_API lu_status lu_package_get_info(lu_package* package, lu_package_info* out_info,
                                     lu_error* error);
/** Returns the name count, or 0 for NULL package. */
LU_API uint32_t lu_package_name_count(lu_package* package);
/** Returns the import count, or 0 for NULL package. */
LU_API uint32_t lu_package_import_count(lu_package* package);
/** Returns the export count, or 0 for NULL package. */
LU_API uint32_t lu_package_export_count(lu_package* package);
/** Resolves a raw name table index to a UTF-8 string. */
LU_API lu_status lu_package_get_name(lu_package* package, uint32_t name_index,
                                     lu_string* out_string, lu_error* error);
/** Resolves an FName reference, appending "_<number>" when number is nonzero. */
LU_API lu_status lu_package_resolve_name(lu_package* package, lu_name_ref name,
                                         lu_string* out_string, lu_error* error);
/** Copies an import table entry into out_info. */
LU_API lu_status lu_package_get_import(lu_package* package, uint32_t import_index,
                                       lu_import_info* out_info, lu_error* error);
/** Copies an export table entry into out_info. */
LU_API lu_status lu_package_get_export(lu_package* package, uint32_t export_index,
                                       lu_export_info* out_info, lu_error* error);
/*
 * Returns a borrowed view of an export's raw serialized payload. The pointer is
 * owned by the package and remains valid until release or any modification.
 */
/** Returns a borrowed raw export payload view. */
LU_API lu_status lu_package_get_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t** out_data, size_t* out_size,
                                               lu_error* error);

/* Reference and dependency queries. */
/** Classifies a raw package index as null, local export, import, or invalid. */
LU_API lu_status lu_package_classify_reference(lu_package* package, int32_t package_index,
                                               lu_reference_kind* out_kind,
                                               int32_t* out_resolved_index, lu_error* error);
/** Resolves a package index to its stored canonical dotted object path. */
LU_API lu_status lu_package_resolve_reference(lu_package* package, int32_t package_index,
                                              lu_string* out_path, lu_error* error);
/**
 * Resolves a zero-based export index to its stored canonical dotted/colon path.
 * On success out_path owns a UTF-8 buffer released with lu_string_release;
 * redirects and external loading are not applied. Fails with
 * LU_ERROR_INVALID_ARGUMENT for NULL outputs or an out-of-range export and
 * LU_ERROR_MALFORMED_STRUCTURE for an unresolvable name or outer chain. Outputs
 * are unchanged on error.
 */
LU_API lu_status lu_package_get_export_path(lu_package* package, uint32_t export_index,
                                            lu_string* out_path, lu_error* error);
/**
 * Finds the first export whose canonical path equals path (ASCII
 * case-insensitive, no redirects or external loading). On match out_found is 1
 * and out_export_index receives the zero-based index; when not found out_found
 * is 0 and out_export_index is unchanged; both return LU_OK. NULL arguments are
 * invalid; unresolvable export paths return LU_ERROR_MALFORMED_STRUCTURE.
 * Outputs are unchanged on error.
 */
LU_API lu_status lu_package_find_export_by_path(lu_package* package, const char* path,
                                                uint8_t* out_found, uint32_t* out_export_index,
                                                lu_error* error);
/**
 * Compares canonical object/package paths case-insensitively (ASCII).
 * Redirects and external package loading are never applied implicitly.
 */
LU_API lu_status lu_object_paths_equal(const char* left, const char* right, uint8_t* out_equal,
                                       lu_error* error);
/** Returns the number of exports with dependency lists, or 0 for NULL package. */
LU_API uint32_t lu_package_depends_export_count(lu_package* package);
/** Returns the dependency count for an export, or 0 on NULL/invalid input. */
LU_API uint32_t lu_package_depends_count(lu_package* package, uint32_t export_index,
                                         lu_error* error);
/** Returns one package index from an export's dependency list. */
LU_API lu_status lu_package_get_depends(lu_package* package, uint32_t export_index,
                                        uint32_t dependency_index, int32_t* out_package_index,
                                        lu_error* error);
/** Returns the soft package reference count, or 0 for NULL package. */
LU_API uint32_t lu_package_soft_package_reference_count(lu_package* package);
/** Copies a soft package reference name. */
LU_API lu_status lu_package_get_soft_package_reference(lu_package* package, uint32_t index,
                                                       lu_name_ref* out_name, lu_error* error);
/** Returns the soft object path count, or 0 for NULL package. */
LU_API uint32_t lu_package_soft_object_path_count(lu_package* package);
/** Formats a soft object path as a UTF-8 string. */
LU_API lu_status lu_package_get_soft_object_path(lu_package* package, uint32_t index,
                                                 lu_string* out_path, lu_error* error);

/* Diagnostics and validation. */
/** Returns the diagnostic count, or 0 for NULL package. */
LU_API uint32_t lu_package_diagnostic_count(lu_package* package);
/** Copies a diagnostic's severity and message. */
LU_API lu_status lu_package_get_diagnostic(lu_package* package, uint32_t index,
                                           lu_severity* out_severity, lu_string* out_message,
                                           lu_error* error);
/**
 * Validates the package, optionally recomputing its SavedHash. A zero
 * verify_saved_hash returns LU_OK.
 */
LU_API lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash,
                                     lu_error* error);

/* Supported package modifications and safe append helpers. */
/**
 * Replaces an export's payload and script range. Use exactly (0,0) for no
 * script; otherwise the package must store these fields and
 * 0 <= script_start < script_end <= size.
 */
LU_API lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t* data, size_t size,
                                               int64_t script_start, int64_t script_end,
                                               lu_error* error);
/** Sets package flags, rejecting unversioned/cooked flags. */
LU_API lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags, lu_error* error);
/**
 * Adds or reuses a UTF-8 name. Loaded packages append new entries at the end
 * of the name table so existing indices, slots and bytes stay valid; existing
 * names return their index unchanged.
 */
LU_API lu_status lu_package_add_name(lu_package* package, const char* utf8_name,
                                     uint32_t* out_name_index, lu_error* error);
/**
 * Appends an import entry. Loaded packages accept append-only imports only
 * when the existing layout satisfies the writer's safe relocation proof;
 * offset-table, trailer, opaque-tail, bulk and unknown layouts are refused.
 */
LU_API lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                       uint32_t* out_import_index, lu_error* error);
/**
 * Appends an export and payload. Loaded packages require the canonical
 * offset-independent UObject payload proof; arbitrary opaque bytes and
 * offset-table, trailer, opaque-tail, bulk and unknown layouts are refused.
 */
LU_API lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                       const uint8_t* payload, size_t payload_size,
                                       uint32_t* out_export_index, lu_error* error);

/*
 * Serialization. lu_package_write_memory allocates a buffer released with
 * lu_buffer_release. lu_package_write_file writes a sibling temporary file
 * and atomically replaces the destination only after verification succeeds.
 */
/** Serializes a package into a newly allocated memory buffer. */
LU_API lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                         uint8_t** out_data, size_t* out_size, lu_error* error);
/** Serializes a package and atomically replaces a destination file. */
LU_API lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                       const lu_write_options* options, lu_error* error);

/* Simple typed property access on the current export payload. */
/**
 * Counts top-level tagged properties of an export using the same authoritative
 * object framing as the advanced property API. out_count is unchanged on error.
 */
LU_API lu_status lu_package_property_count(lu_package* package, uint32_t export_index,
                                           uint32_t* out_count, lu_error* error);
/** Copies one property's resolved name; ordinal zero is the first property. */
LU_API lu_status lu_package_get_property_name(lu_package* package, uint32_t export_index,
                                              uint32_t ordinal, lu_string* out_name,
                                              lu_error* error);
/** Reads one plain inline BoolProperty as 0 or 1. */
LU_API lu_status lu_package_get_property_bool(lu_package* package, uint32_t export_index,
                                              uint32_t ordinal, uint8_t* out_value,
                                              lu_error* error);
/** Edits one plain inline BoolProperty in place; value must be 0 or 1. */
LU_API lu_status lu_package_set_property_bool(lu_package* package, uint32_t export_index,
                                              uint32_t ordinal, uint8_t value, lu_error* error);
/** Reads one exact plain IntProperty as a 32-bit signed integer. */
LU_API lu_status lu_package_get_property_int32(lu_package* package, uint32_t export_index,
                                               uint32_t ordinal, int32_t* out_value,
                                               lu_error* error);
/** Edits one exact plain IntProperty in place without moving offsets or bytes. */
LU_API lu_status lu_package_set_property_int32(lu_package* package, uint32_t export_index,
                                               uint32_t ordinal, int32_t value, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_H */
