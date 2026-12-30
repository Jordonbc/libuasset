// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_OBJECT_TABLES_H
#define LIBUASSET_ADVANCED_PACKAGE_OBJECT_TABLES_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Import table entry exposed through the public C ABI.
 */
typedef struct uasset_import_info {
    /** Class package name. */
    uasset_name_ref class_package;
    /** Class name. */
    uasset_name_ref class_name;
    /** Outer import/export index, negative for imports, positive for exports. */
    int32_t outer_index;
    /** Object name. */
    uasset_name_ref object_name;
    /** Package name when has_package_name is nonzero. */
    uasset_name_ref package_name;
    /** Nonzero when package_name is serialized. */
    uint8_t has_package_name;
    /** Nonzero when the import is optional. */
    uint8_t import_optional;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
} uasset_import_info;

/**
 * Export table entry exposed through the public C ABI.
 */
typedef struct uasset_export_info {
    /** Class object package index. */
    int32_t class_index;
    /** Super object package index. */
    int32_t super_index;
    /** Template object package index. */
    int32_t template_index;
    /** Outer object package index. */
    int32_t outer_index;
    /** Object name. */
    uasset_name_ref object_name;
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
    /** Reserved padding; must be zero. */
    uint8_t reserved[3];
} uasset_export_info;

/**
 * Returns the import count, or 0 for NULL package.
 */
UASSET_API uint32_t uasset_package_import_count(uasset_package* package);

/**
 * Returns the export count, or 0 for NULL package.
 */
UASSET_API uint32_t uasset_package_export_count(uasset_package* package);

/**
 * Copies an import table entry into out_info.
 */
UASSET_API uasset_status uasset_package_get_import(uasset_package* package, uint32_t import_index,
                                                   uasset_import_info* out_info,
                                                   uasset_error* error);

/**
 * Copies an export table entry into out_info.
 */
UASSET_API uasset_status uasset_package_get_export(uasset_package* package, uint32_t export_index,
                                                   uasset_export_info* out_info,
                                                   uasset_error* error);

/**
 * Appends an import entry. info reserved padding must be zero. Loaded packages
 * accept append-only imports only when the existing layout satisfies the
 * writer's safe relocation proof; offset-table, trailer, opaque-tail, bulk and
 * unknown layouts are refused.
 */
UASSET_API uasset_status uasset_package_add_import(uasset_package* package,
                                                   const uasset_import_info* info,
                                                   uint32_t* out_import_index, uasset_error* error);

/**
 * Appends an export and payload. info reserved padding must be zero and
 * payload_size must fit supported span bounds. Loaded packages require the
 * canonical offset-independent UObject payload proof; arbitrary opaque bytes
 * and offset-table, trailer, opaque-tail, bulk and unknown layouts are refused.
 */
UASSET_API uasset_status uasset_package_add_export(uasset_package* package,
                                                   const uasset_export_info* info,
                                                   const uint8_t* payload, size_t payload_size,
                                                   uint32_t* out_export_index, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_OBJECT_TABLES_H */
