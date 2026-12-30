// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_TRANSACTION_H
#define LIBUASSET_ADVANCED_PACKAGE_TRANSACTION_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Opaque transactional editor over one live package.
 *
 * Changes are staged on an isolated copy. The live package is not modified
 * until commit validates and serializes the staged state successfully. The
 * live package must outlive the transaction. A transaction is closed by
 * commit, rollback or release; closing repeatedly is safe, and every operation
 * other than release and rollback reports UASSET_ERROR_UNSUPPORTED_OPERATION
 * on a closed transaction (with or without an error output).
 */
typedef struct uasset_package_transaction uasset_package_transaction;

/** Field-selection bits for uasset_transaction_export_patch. */
enum {
    /** Apply class_index. */
    UASSET_TRANSACTION_PATCH_CLASS_INDEX = 1U << 0,
    /** Apply super_index. */
    UASSET_TRANSACTION_PATCH_SUPER_INDEX = 1U << 1,
    /** Apply template_index. */
    UASSET_TRANSACTION_PATCH_TEMPLATE_INDEX = 1U << 2,
    /** Apply outer_index. */
    UASSET_TRANSACTION_PATCH_OUTER_INDEX = 1U << 3,
    /** Apply object_name. */
    UASSET_TRANSACTION_PATCH_OBJECT_NAME = 1U << 4,
    /** Apply object_flags. */
    UASSET_TRANSACTION_PATCH_OBJECT_FLAGS = 1U << 5,
    /** Apply forced_export. */
    UASSET_TRANSACTION_PATCH_FORCED_EXPORT = 1U << 6,
    /** Apply not_for_client. */
    UASSET_TRANSACTION_PATCH_NOT_FOR_CLIENT = 1U << 7,
    /** Apply not_for_server. */
    UASSET_TRANSACTION_PATCH_NOT_FOR_SERVER = 1U << 8,
    /** Apply is_inherited_instance. */
    UASSET_TRANSACTION_PATCH_IS_INHERITED_INSTANCE = 1U << 9,
    /** Apply package_flags. */
    UASSET_TRANSACTION_PATCH_PACKAGE_FLAGS = 1U << 10,
    /** Apply not_always_loaded_for_editor_game. */
    UASSET_TRANSACTION_PATCH_NOT_ALWAYS_LOADED_FOR_EDITOR_GAME = 1U << 11,
    /** Apply is_asset. */
    UASSET_TRANSACTION_PATCH_IS_ASSET = 1U << 12,
    /** Apply generate_public_hash. */
    UASSET_TRANSACTION_PATCH_GENERATE_PUBLIC_HASH = 1U << 13,
    /** Apply script_start. */
    UASSET_TRANSACTION_PATCH_SCRIPT_START = 1U << 14,
    /** Apply script_end. */
    UASSET_TRANSACTION_PATCH_SCRIPT_END = 1U << 15
};

/** Selected export fields to modify; only bits in field_flags are applied. */
typedef struct uasset_transaction_export_patch {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** UASSET_TRANSACTION_PATCH_* bit mask selecting fields to apply. */
    uint32_t field_flags;
    /** Replacement class package index. */
    int32_t class_index;
    /** Replacement super package index. */
    int32_t super_index;
    /** Replacement template/archetype package index. */
    int32_t template_index;
    /** Replacement outer package index. */
    int32_t outer_index;
    /** Replacement object name reference. */
    uasset_name_ref object_name;
    /** Replacement persisted object flags. */
    uint32_t object_flags;
    /** Nonzero when the forced-export flag is set. */
    uint8_t forced_export;
    /** Nonzero when the not-for-client flag is set. */
    uint8_t not_for_client;
    /** Nonzero when the not-for-server flag is set. */
    uint8_t not_for_server;
    /** Nonzero when the inherited-instance flag is set. */
    uint8_t is_inherited_instance;
    /** Nonzero when not always loaded for editor game. */
    uint8_t not_always_loaded_for_editor_game;
    /** Nonzero when the export is marked as an asset. */
    uint8_t is_asset;
    /** Nonzero when a public hash should be generated. */
    uint8_t generate_public_hash;
    /** Reserved padding; must be zero. */
    uint8_t reserved;
    /** Replacement export-level package flags. */
    uint32_t package_flags;
    /** Replacement script serialization start offset. */
    int64_t script_start;
    /** Replacement script serialization end offset. */
    int64_t script_end;
} uasset_transaction_export_patch;

/** Flag bits for uasset_transaction_duplicate_options. */
enum {
    /** Use object_name_text instead of deriving a unique name. */
    UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME = 1U << 0,
    /** Use outer_index instead of keeping the source outer. */
    UASSET_TRANSACTION_DUPLICATE_HAS_OUTER_INDEX = 1U << 1,
    /** Remap references to the source export inside the duplicate. */
    UASSET_TRANSACTION_DUPLICATE_REMAP_SOURCE_REFERENCES = 1U << 2,
    /**
     * Clone the transitive descendant chain (parent-first) with unique names
     * under cloned parents. Cloned descendant outers always point at their
     * cloned parent; class/super/template and payload references remap to
     * clones only when REMAP_SOURCE_REFERENCES is also set. Fails closed on
     * opaque/unprovable payloads or lazy-object GUID annotations.
     */
    UASSET_TRANSACTION_DUPLICATE_INCLUDE_DESCENDANTS = 1U << 3
};

/** Options for duplicating one export row. */
typedef struct uasset_transaction_duplicate_options {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** UASSET_TRANSACTION_DUPLICATE_* bit mask. */
    uint32_t flags;
    /** NUL-terminated UTF-8 object name when HAS_OBJECT_NAME is set. */
    const char* object_name_text;
    /** Replacement outer package index when HAS_OUTER_INDEX is set. */
    int32_t outer_index;
    /** Reserved padding; must be zero. */
    uint32_t reserved;
} uasset_transaction_duplicate_options;

/** Flag bits for transaction removal option structures. */
enum {
    /** Redirect references to replacement_import_index or replacement_export_index. */
    UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT = 1U << 0,
    /**
     * Also remove owned descendant exports. Export-only: this bit is rejected
     * for import removal options.
     */
    UASSET_TRANSACTION_REMOVE_DESCENDANTS = 1U << 1
};

/** Options for removing one import row. */
typedef struct uasset_transaction_remove_import_options {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** UASSET_TRANSACTION_REMOVE_* bit mask; DESCENDANTS is export-only. */
    uint32_t flags;
    /** Replacement import index when HAS_REPLACEMENT is set. */
    uint32_t replacement_import_index;
} uasset_transaction_remove_import_options;

/** Options for removing one export row. */
typedef struct uasset_transaction_remove_export_options {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** UASSET_TRANSACTION_REMOVE_* bit mask. */
    uint32_t flags;
    /** Replacement export index when HAS_REPLACEMENT is set. */
    uint32_t replacement_export_index;
} uasset_transaction_remove_export_options;

/**
 * Soft object path encoding variant used when appending one table entry.
 *
 * The package version gates each variant. The modern direct variant requires
 * the UE5 soft-object-path table and asset-path-FName-removal versions; legacy
 * variants require the legacy gates that predate the modern table, so on
 * modern packages they are rejected as invalid arguments. Because the table
 * itself requires UE5 >= 1008 while legacy variants require UE5 < 1007, legacy
 * variants are refused for every package that serializes the table. Version-gate
 * failures report UASSET_ERROR_UNSUPPORTED_OPERATION for an unavailable table
 * or UASSET_ERROR_INVALID_ARGUMENT for a variant that does not match the
 * package version gate.
 */
typedef enum uasset_transaction_soft_path_variant {
    /** Modern two-FName path plus UTF-8 sub-path (UE5 >= 1007). */
    UASSET_TRANSACTION_SOFT_PATH_MODERN = 0,
    /** Legacy FName asset path plus FString sub-path. */
    UASSET_TRANSACTION_SOFT_PATH_LEGACY_FNAME_FSTRING = 1,
    /** Legacy single FString full path. */
    UASSET_TRANSACTION_SOFT_PATH_LEGACY_FSTRING_ONLY = 2
} uasset_transaction_soft_path_variant;

/** Caller-supplied soft object path table entry description. */
typedef struct uasset_transaction_soft_path_desc {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** One uasset_transaction_soft_path_variant value; unknown values are invalid. */
    uint32_t variant;
    /** Modern package-name reference; must exist in the staged name table. */
    uasset_name_ref package_name;
    /** Modern asset-name reference; must exist in the staged name table. */
    uasset_name_ref asset_name;
    /** Legacy FName asset-path reference; must exist in the staged name table. */
    uasset_name_ref legacy_asset_path;
    /**
     * NUL-terminated UTF-8 modern sub-path; NULL means empty. The bytes must be
     * valid UTF-8; embedded NUL bytes cannot be represented.
     */
    const char* sub_path;
    /** NUL-terminated UTF-8 legacy sub-path suffix; NULL means empty. */
    const char* legacy_sub_path;
    /** NUL-terminated UTF-8 legacy full path; NULL means empty. */
    const char* legacy_full_path;
} uasset_transaction_soft_path_desc;

/**
 * Begins a transaction over package.
 *
 * Nested transactions on the same live package and transactions over a
 * transaction-scoped borrowed package handle are rejected with
 * UASSET_ERROR_UNSUPPORTED_OPERATION. The live package is serialized as a
 * baseline so commit can reject concurrent live mutations. On failure
 * out_transaction is unchanged. Release the transaction with
 * uasset_package_transaction_release.
 *
 * @param package Live package to edit; must outlive the transaction.
 * @param out_transaction Receives the new owned transaction handle on success.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for nested/borrowed targets, or a
 *         classified baseline-serialization failure status.
 */
UASSET_API uasset_status uasset_package_transaction_begin(
    uasset_package* package, uasset_package_transaction** out_transaction, uasset_error* error);

/**
 * Releases a transaction handle. Releasing an open transaction discards staged
 * changes and unregisters it without modifying the live package. NULL is
 * accepted; repeated release of a handle is not valid because the handle is
 * freed. This entry point does not allocate or throw.
 *
 * @param transaction Transaction handle to release, or NULL.
 */
UASSET_API void uasset_package_transaction_release(uasset_package_transaction* transaction);

/**
 * Returns a borrowed transaction-scoped package handle for use with existing
 * read/authoring APIs. The handle is valid only until commit, rollback or
 * release; mutations to it are staged and only published by commit.
 *
 * The returned handle is a non-owning borrowed view. Passing it to
 * uasset_package_release is a safe no-op that never deletes the embedded
 * transaction state, but callers must not use the pointer after the
 * transaction is released. Starting another transaction on the borrowed handle
 * is rejected. The borrowed handle carries a distinct edit-owner token that is
 * invalidated on commit or rollback, so snapshots captured from it cannot
 * validate against later transaction states.
 *
 * @param transaction Transaction handle to query.
 * @return Borrowed staged package handle, or NULL for NULL/closed transactions.
 */
UASSET_API uasset_package*
uasset_package_transaction_package(uasset_package_transaction* transaction);

/**
 * Adds or reuses a name in the staged package.
 *
 * Name text must be valid UTF-8. On failure the staged package and output
 * index are unchanged.
 *
 * @param transaction Open transaction handle.
 * @param utf8_name NUL-terminated UTF-8 name text.
 * @param out_name_index Receives the existing or appended name index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or an
 *         authoring preservation/argument failure status.
 */
UASSET_API uasset_status
uasset_package_transaction_add_name(uasset_package_transaction* transaction, const char* utf8_name,
                                    uint32_t* out_name_index, uasset_error* error);

/**
 * Renames one existing non-None name entry in the staged package.
 *
 * Renaming is refused while the staged package contains exports or asset
 * registry objects because tag/schema names may be reinterpreted.
 *
 * @param transaction Open transaction handle.
 * @param name_index Existing non-None name index.
 * @param utf8_name NUL-terminated UTF-8 replacement name text.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation/authoring failure status.
 */
UASSET_API uasset_status
uasset_package_transaction_rename_name(uasset_package_transaction* transaction, uint32_t name_index,
                                       const char* utf8_name, uasset_error* error);

/**
 * Removes one name entry and remaps references in the staged package.
 *
 * Removal is refused with a preservation error when any header or payload
 * reference is opaque or cannot be remapped. The sentinel None entry at index
 * zero cannot be removed.
 *
 * @param transaction Open transaction handle.
 * @param name_index Old name index to remove.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation/authoring failure status.
 */
UASSET_API uasset_status uasset_package_transaction_remove_name(
    uasset_package_transaction* transaction, uint32_t name_index, uasset_error* error);

/**
 * Appends one import entry to the staged package.
 *
 * The info reserved padding must be zero. Import field name references and the
 * outer index are validated against the staged tables; loaded packages require
 * the stock canonical layout without trailer or offset table. On failure the
 * staged package and output index are unchanged.
 *
 * @param transaction Open transaction handle.
 * @param info Import description to validate and append.
 * @param out_import_index Receives the appended import index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid/reserved fields,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_add_import(
    uasset_package_transaction* transaction, const uasset_import_info* info,
    uint32_t* out_import_index, uasset_error* error);

/**
 * Adds an import, or returns an existing structurally equal import index.
 *
 * Reuses the first structurally equal staged import without appending a row.
 * Reserved padding and field validation match add_import.
 *
 * @param transaction Open transaction handle.
 * @param info Import description to find or append.
 * @param out_import_index Receives the existing or appended import index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid/reserved fields,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_add_or_reuse_import(
    uasset_package_transaction* transaction, const uasset_import_info* info,
    uint32_t* out_import_index, uasset_error* error);

/**
 * Replaces one existing import entry after field validation.
 *
 * @param transaction Open transaction handle.
 * @param import_index Existing import index to replace.
 * @param replacement Replacement import description; reserved padding must be zero.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments/reserved
 *         fields, UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or
 *         a preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_modify_import(
    uasset_package_transaction* transaction, uint32_t import_index,
    const uasset_import_info* replacement, uasset_error* error);

/**
 * Removes one import and compacts/remaps references in the staged package.
 *
 * The staged package must have no thumbnail or asset-registry path-keyed rows;
 * removal is refused otherwise. DESCENDANTS is export-only and rejected here.
 *
 * @param transaction Open transaction handle.
 * @param import_index Old import index to remove.
 * @param options Optional removal options; NULL means no replacement redirect.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid options/arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_remove_import(
    uasset_package_transaction* transaction, uint32_t import_index,
    const uasset_transaction_remove_import_options* options, uasset_error* error);

/**
 * Appends one export and its payload to the staged package.
 *
 * The payload is proved as a complete supported ordinary object frame rather
 * than accepting arbitrary raw bytes; opaque payloads, unsupported native
 * tails, blueprint/kismet layouts and malformed frames are refused with a
 * preservation error. The export info reserved padding must be zero. Template
 * index must be zero for a new uncooked export, script offsets must respect the
 * package version and payload bounds, and the object name must exist in the
 * staged name table. Loaded packages additionally require the stock canonical
 * layout. On failure the staged package and output index are unchanged.
 *
 * @param transaction Open transaction handle.
 * @param info Export description to validate and append.
 * @param payload Payload bytes; may be NULL only when payload_size is zero.
 * @param payload_size Payload byte count; must fit supported size bounds.
 * @param out_export_index Receives the appended export index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments/reserved
 *         fields/oversized payloads, UASSET_ERROR_UNSUPPORTED_OPERATION for a
 *         closed transaction, or a preservation/authoring failure status.
 */
UASSET_API uasset_status uasset_package_transaction_add_export(
    uasset_package_transaction* transaction, const uasset_export_info* info, const uint8_t* payload,
    size_t payload_size, uint32_t* out_export_index, uasset_error* error);

/**
 * Duplicates one existing export row in the staged package.
 *
 * Duplicating an export with owned descendants is refused unless
 * INCLUDE_DESCENDANTS is set; when set, the transitive descendant chain is
 * cloned parent-first under cloned parents with derived unique names. Cloned
 * descendant outers always point at their cloned parent; class/super/template
 * header references and typed payload references are remapped to clones only
 * when REMAP_SOURCE_REFERENCES is set (otherwise they are preserved). Every
 * cloned payload is validated as a complete proved ordinary object frame in
 * both modes, so opaque/unprovable payloads fail closed and any in-chain
 * lazy-object GUID annotation is refused. Duplicating an export that carries
 * a lazy-object GUID annotation or asset identity requiring asset registry
 * regeneration is refused; when cloning a chain this guard applies to every
 * node in the chain (any export flagged as an asset or matched by a registry
 * record). The options reserved field must be zero.
 *
 * @param transaction Open transaction handle.
 * @param source_export_index Existing export index to duplicate.
 * @param options Optional duplicate options; NULL derives a unique name and
 *        keeps the source outer.
 * @param out_export_index Receives the new export index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid options/arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation/unsupported failure status.
 */
UASSET_API uasset_status uasset_package_transaction_duplicate_export(
    uasset_package_transaction* transaction, uint32_t source_export_index,
    const uasset_transaction_duplicate_options* options, uint32_t* out_export_index,
    uasset_error* error);

/**
 * Updates selected fields of one export entry in the staged package.
 *
 * Only fields selected by field_flags are applied. class/name changes require
 * the existing payload to remain a grounded ordinary frame. The patch
 * struct_size must equal sizeof and reserved must be zero. Supported object
 * flags are limited to the documented persisted CDO bit mask.
 *
 * @param transaction Open transaction handle.
 * @param export_index Export index to update.
 * @param patch Field replacement selection; non-NULL.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation/authoring failure status.
 */
UASSET_API uasset_status uasset_package_transaction_modify_export(
    uasset_package_transaction* transaction, uint32_t export_index,
    const uasset_transaction_export_patch* patch, uasset_error* error);

/**
 * Replaces one export payload and script span in the staged package.
 *
 * The replacement payload must be a complete supported ordinary object frame;
 * opaque or malformed bytes are refused. Script offsets must obey the package
 * version and payload bounds, and payload_size must fit supported size bounds.
 *
 * @param transaction Open transaction handle.
 * @param export_index Existing export index to update.
 * @param payload Replacement payload bytes; may be NULL only when payload_size is zero.
 * @param payload_size Replacement payload byte count.
 * @param script_start New script serialization start offset.
 * @param script_end New script serialization end offset.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation/authoring failure status.
 */
UASSET_API uasset_status uasset_package_transaction_set_export_payload(
    uasset_package_transaction* transaction, uint32_t export_index, const uint8_t* payload,
    size_t payload_size, int64_t script_start, int64_t script_end, uasset_error* error);

/**
 * Removes one export and compacts/remaps references in the staged package.
 *
 * Removal is refused with a preservation error when opaque payloads or
 * path-keyed registry/thumbnail rows prevent safe remapping. DESCENDANTS
 * removes owned descendants and cannot be combined with HAS_REPLACEMENT.
 *
 * @param transaction Open transaction handle.
 * @param export_index Old export index to remove.
 * @param options Optional removal options; NULL means no replacement redirect.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid options/arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_remove_export(
    uasset_package_transaction* transaction, uint32_t export_index,
    const uasset_transaction_remove_export_options* options, uasset_error* error);

/**
 * Appends one soft object path table entry to the staged package.
 *
 * The desc struct_size must equal sizeof. The variant must be known, modern
 * sub_path bytes must be valid UTF-8, and referenced names must exist in the
 * staged name table. Variant/version mismatches are rejected with
 * UASSET_ERROR_UNSUPPORTED_OPERATION when the table version gate is absent or
 * UASSET_ERROR_INVALID_ARGUMENT for a mismatched variant. Adding the first
 * entry to an empty table may
 * require complete typed payload coverage when existing payloads store inline
 * soft paths.
 *
 * @param transaction Open transaction handle.
 * @param desc Soft object path description; non-NULL.
 * @param out_soft_path_index Receives the new table index.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments/UTF-8,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction or
 *         unsupported version/layout, or a preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_add_soft_object_path(
    uasset_package_transaction* transaction, const uasset_transaction_soft_path_desc* desc,
    uint32_t* out_soft_path_index, uasset_error* error);

/**
 * Removes one soft object path entry and compacts/remaps typed references.
 *
 * Removal fails with a preservation error when a payload or metadata reference
 * to the removed entry is opaque or cannot be represented after compaction.
 *
 * @param transaction Open transaction handle.
 * @param soft_path_index Old soft object path table index to remove.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_remove_soft_object_path(
    uasset_package_transaction* transaction, uint32_t soft_path_index, uasset_error* error);

/**
 * Rebuilds all DependsMap rows from typed references in the staged package.
 *
 * Fails with a preservation error when any payload is not completely decoded
 * typed data.
 *
 * @param transaction Open transaction handle.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_UNSUPPORTED_OPERATION for a closed
 *         transaction, or a preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_refresh_dependencies(
    uasset_package_transaction* transaction, uasset_error* error);

/**
 * Sets package flags on the staged package using the supported-flag policy.
 *
 * Rejects PKG_UnversionedProperties with UASSET_ERROR_UNSUPPORTED_UNVERSIONED
 * and cooked/filtered/load-uncooked/cook-generated flags with
 * UASSET_ERROR_UNSUPPORTED_COOKED; other bits are accepted as stored.
 *
 * @param transaction Open transaction handle.
 * @param flags Replacement package flags.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_UNSUPPORTED_OPERATION for a closed
 *         transaction, or a classified flag-policy failure status.
 */
UASSET_API uasset_status uasset_package_transaction_set_package_flags(
    uasset_package_transaction* transaction, uint32_t flags, uasset_error* error);

/**
 * Validates the staged package without publishing it.
 *
 * @param transaction Open transaction handle.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_UNSUPPORTED_OPERATION for a closed
 *         transaction, or the first validation failure status.
 */
UASSET_API uasset_status
uasset_package_transaction_validate(uasset_package_transaction* transaction, uasset_error* error);

/**
 * Validates, serializes and publishes the staged package into the live package.
 *
 * The target live package is compared against the baseline captured at begin;
 * commit fails with UASSET_ERROR_PRESERVATION when the live package changed
 * while the transaction was open. On success out_data/out_size receive the
 * serialized package bytes (release with uasset_buffer_release) and the
 * transaction becomes closed with all prior edit-owner snapshots invalidated.
 * On any failure the live package, out_data/out_size and transaction open state
 * remain unchanged so the transaction stays closeable. When a loaded package
 * is republished, the fresh baseline is reparsed with the package's original
 * parse limits and semantic validation mode so caller strictness is preserved.
 * options may be NULL for default write options.
 *
 * @param transaction Open transaction handle.
 * @param options Optional write options; NULL selects defaults.
 * @param out_data Receives malloc-owned serialized bytes on success.
 * @param out_size Receives serialized byte count on success.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments/options,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a closed transaction, or a
 *         validation/serialization/conflict preservation failure status.
 */
UASSET_API uasset_status uasset_package_transaction_commit(uasset_package_transaction* transaction,
                                                           const uasset_write_options* options,
                                                           uint8_t** out_data, size_t* out_size,
                                                           uasset_error* error);

/**
 * Discards staged changes and closes the transaction. NULL and already-closed
 * transactions are accepted as no-ops. Rollback restores the staged view from
 * the begin snapshot without allocating, does not touch the live package or
 * its edit-owner token, and invalidates snapshots captured from the borrowed
 * staged handle. Repeated rollback/commit calls after close never dereference
 * the target.
 *
 * @param transaction Transaction handle to roll back, or NULL.
 */
UASSET_API void uasset_package_transaction_rollback(uasset_package_transaction* transaction);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_TRANSACTION_H */
