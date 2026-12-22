#ifndef LIBUASSET_LIBUASSET_H
#define LIBUASSET_LIBUASSET_H

#include <stddef.h>
#include <stdint.h>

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

#define LU_PACKAGE_INFO_VERSION 1U

typedef enum lu_status {
    LU_OK = 0,
    LU_ERROR_INVALID_ARGUMENT = 1,
    LU_ERROR_IO = 2,
    LU_ERROR_UNSUPPORTED_VERSION = 3,
    LU_ERROR_UNSUPPORTED_COOKED = 4,
    LU_ERROR_UNSUPPORTED_SEGMENT = 5,
    LU_ERROR_UNSUPPORTED_UNVERSIONED = 6,
    LU_ERROR_UNSUPPORTED_CONTAINER = 7,
    LU_ERROR_UNSUPPORTED_TEXT_FORMAT = 8,
    LU_ERROR_UNSUPPORTED_COMPRESSION = 9,
    LU_ERROR_MALFORMED_STRUCTURE = 10,
    LU_ERROR_MALFORMED_PROPERTY = 11,
    LU_ERROR_SCHEMA_UNRESOLVED = 12,
    LU_ERROR_HASH_MISMATCH = 13,
    LU_ERROR_PRESERVATION = 14,
    LU_ERROR_UNSUPPORTED_OPERATION = 15,
    LU_ERROR_INTERNAL = 16
} lu_status;

typedef enum lu_severity {
    LU_SEVERITY_INFO = 0,
    LU_SEVERITY_WARNING = 1,
    LU_SEVERITY_ERROR = 2
} lu_severity;

typedef enum lu_reference_kind {
    LU_REFERENCE_NULL = 0,
    LU_REFERENCE_EXPORT = 1,
    LU_REFERENCE_IMPORT = 2,
    LU_REFERENCE_INVALID = 3
} lu_reference_kind;

typedef struct lu_error {
    uint32_t struct_size;
    lu_status code;
    char category[64];
    char message[1024];
    char section[64];
    uint64_t offset;
    uint8_t has_offset;
    uint8_t reserved[7];
} lu_error;

typedef struct lu_open_options {
    uint32_t struct_size;
    uint8_t verify_saved_hash;
    uint8_t reserved[7];
} lu_open_options;

typedef struct lu_write_options {
    uint32_t struct_size;
    uint8_t verify_after_write;
    uint8_t verify_saved_hash;
    uint8_t reserved[6];
} lu_write_options;

typedef struct lu_string {
    char* data;
    size_t length;
} lu_string;

typedef struct lu_name_ref {
    int32_t index;
    int32_t number;
} lu_name_ref;

typedef struct lu_package_info {
    uint32_t struct_size;
    uint32_t package_flags;
    uint32_t effective_package_flags;
    int32_t legacy_file_version;
    int32_t legacy_ue3_version;
    int32_t file_version_ue4;
    int32_t file_version_ue5;
    int32_t file_version_licensee;
    uint32_t custom_version_count;
    uint32_t name_count;
    uint32_t import_count;
    uint32_t export_count;
    uint32_t depends_export_count;
    uint32_t soft_package_reference_count;
    uint32_t soft_object_path_count;
    int32_t total_header_size;
    int64_t bulk_data_start_offset;
    int64_t payload_toc_offset;
    int32_t data_resource_offset;
    uint32_t has_saved_hash;
    uint32_t saved_hash_verified;
    uint8_t saved_hash[20];
    uint8_t has_trailer;
    uint8_t byte_swapped;
    uint8_t reserved[2];
    uint32_t diagnostic_count;
} lu_package_info;

typedef struct lu_import_info {
    lu_name_ref class_package;
    lu_name_ref class_name;
    int32_t outer_index;
    lu_name_ref object_name;
    lu_name_ref package_name;
    uint8_t has_package_name;
    uint8_t import_optional;
    uint8_t reserved[2];
} lu_import_info;

typedef struct lu_export_info {
    int32_t class_index;
    int32_t super_index;
    int32_t template_index;
    int32_t outer_index;
    lu_name_ref object_name;
    uint32_t object_flags;
    int64_t serial_size;
    int64_t serial_offset;
    uint8_t forced_export;
    uint8_t not_for_client;
    uint8_t not_for_server;
    uint8_t is_inherited_instance;
    uint8_t not_always_loaded_for_editor_game;
    uint8_t is_asset;
    uint8_t generate_public_hash;
    uint8_t has_script_offsets;
    uint32_t package_flags;
    int32_t first_export_dependency;
    int32_t serialization_before_serialization_dependencies;
    int32_t create_before_serialization_dependencies;
    int32_t serialization_before_create_dependencies;
    int32_t create_before_create_dependencies;
    int64_t script_serialization_start_offset;
    int64_t script_serialization_end_offset;
} lu_export_info;

typedef struct lu_package lu_package;

/* Version and error helpers. */
LU_API const char* lu_project_name(void);
LU_API const char* lu_version_string(void);
LU_API const char* lu_status_name(lu_status status);
LU_API void lu_error_clear(lu_error* error);
LU_API void lu_string_release(lu_string* string);
LU_API void lu_buffer_release(uint8_t* data);
LU_API void lu_open_options_init(lu_open_options* options);
LU_API void lu_write_options_init(lu_write_options* options);

/*
 * Package lifetime:
 * - A lu_package returned by an open/create function is owned by the caller
 *   and must be released with lu_package_release.
 * - Functions taking lu_package* do not transfer ownership.
 * - Error outputs may be NULL; when non-NULL they are cleared on success and
 *   filled with a bounded diagnostic on failure.
 */
LU_API lu_package* lu_package_open_file(const char* path_utf8, const lu_open_options* options,
                                        lu_error* error);
LU_API lu_package* lu_package_open_memory(const uint8_t* data, size_t size,
                                          const lu_open_options* options, lu_error* error);
LU_API lu_package* lu_package_create(lu_error* error);
LU_API void lu_package_release(lu_package* package);

/* Package metadata and table queries. */
LU_API lu_status lu_package_get_info(lu_package* package, lu_package_info* out_info,
                                     lu_error* error);
LU_API uint32_t lu_package_name_count(lu_package* package);
LU_API uint32_t lu_package_import_count(lu_package* package);
LU_API uint32_t lu_package_export_count(lu_package* package);

/*
 * Returned lu_string values own heap memory allocated by the library and must
 * be released with lu_string_release.
 */
LU_API lu_status lu_package_get_name(lu_package* package, uint32_t name_index,
                                     lu_string* out_string, lu_error* error);
LU_API lu_status lu_package_resolve_name(lu_package* package, lu_name_ref name,
                                         lu_string* out_string, lu_error* error);
LU_API lu_status lu_package_get_import(lu_package* package, uint32_t import_index,
                                       lu_import_info* out_info, lu_error* error);
LU_API lu_status lu_package_get_export(lu_package* package, uint32_t export_index,
                                       lu_export_info* out_info, lu_error* error);

/*
 * Raw export payload access. The returned pointer is owned by the package and
 * is valid until the package is released or any modification operation on the
 * package is called. Do not free the returned pointer.
 */
LU_API lu_status lu_package_get_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t** out_data, size_t* out_size,
                                               lu_error* error);

/* Reference and dependency queries. */
LU_API lu_status lu_package_classify_reference(lu_package* package, int32_t package_index,
                                               lu_reference_kind* out_kind,
                                               int32_t* out_resolved_index, lu_error* error);
LU_API lu_status lu_package_resolve_reference(lu_package* package, int32_t package_index,
                                              lu_string* out_path, lu_error* error);
LU_API uint32_t lu_package_depends_export_count(lu_package* package);
LU_API uint32_t lu_package_depends_count(lu_package* package, uint32_t export_index,
                                         lu_error* error);
LU_API lu_status lu_package_get_depends(lu_package* package, uint32_t export_index,
                                        uint32_t dependency_index, int32_t* out_package_index,
                                        lu_error* error);
LU_API uint32_t lu_package_soft_package_reference_count(lu_package* package);
LU_API lu_status lu_package_get_soft_package_reference(lu_package* package, uint32_t index,
                                                       lu_name_ref* out_name, lu_error* error);
LU_API uint32_t lu_package_soft_object_path_count(lu_package* package);
LU_API lu_status lu_package_get_soft_object_path(lu_package* package, uint32_t index,
                                                 lu_string* out_path, lu_error* error);

/* Diagnostics and validation. */
LU_API uint32_t lu_package_diagnostic_count(lu_package* package);
LU_API lu_status lu_package_get_diagnostic(lu_package* package, uint32_t index,
                                           lu_severity* out_severity, lu_string* out_message,
                                           lu_error* error);
LU_API lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash,
                                     lu_error* error);

/* Supported package modifications (programmatic packages allow table additions). */
LU_API lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                               const uint8_t* data, size_t size,
                                               int64_t script_start, int64_t script_end,
                                               lu_error* error);
LU_API lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags,
                                              lu_error* error);

/* Programmatic package creation helpers. */
LU_API lu_status lu_package_add_name(lu_package* package, const char* utf8_name,
                                     uint32_t* out_name_index, lu_error* error);
LU_API lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                       uint32_t* out_import_index, lu_error* error);
LU_API lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                       const uint8_t* payload, size_t payload_size,
                                       uint32_t* out_export_index, lu_error* error);

/*
 * Serialization. lu_package_write_memory allocates a buffer that must be
 * released with lu_buffer_release. lu_package_write_file writes a temporary
 * file next to the target and atomically replaces the destination only after
 * serialization and verification succeed.
 */
LU_API lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                         uint8_t** out_data, size_t* out_size, lu_error* error);
LU_API lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                       const lu_write_options* options, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_H */
