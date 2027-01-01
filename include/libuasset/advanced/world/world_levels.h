// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_LEVELS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_LEVELS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Gate flags for UWorld native decode/encode (spec gate names without listed ordinals). */
#define UASSET_WORLD_NATIVE_FLAG_LEGACY_EDITOR_VIEWS 0x1U
#define UASSET_WORLD_NATIVE_FLAG_LEGACY_SAVEGAME_SUMMARY 0x2U
#define UASSET_WORLD_NATIVE_FLAG_PIE_DUPLICATE 0x4U
#define UASSET_WORLD_NATIVE_FLAG_PERSISTENT_SAVE_EDITOR 0x8U

/** Explicit archive mode used to decode UWorld native/legacy fields. */
typedef enum uasset_world_archive_mode {
    /** Loading/saving archive: PersistentLevel, ExtraReferencedObjects, StreamingLevels. */
    UASSET_WORLD_ARCHIVE_LOADING_SAVING = 0,
    /** Non-persistent (!loading && !saving) archive with the full transient block. */
    UASSET_WORLD_ARCHIVE_NON_LOADING = 1,
    /** Very old legacy EditorViews prefix; layout not documented, rejected. */
    UASSET_WORLD_ARCHIVE_LEGACY_EDITOR_VIEWS = 2
} uasset_world_archive_mode;

/** Opaque decoded UWorld native/legacy prefix fields. */
typedef struct uasset_world_native uasset_world_native;

/**
 * Decodes UWorld native/legacy fields for the caller-specified archive mode.
 *
 * The export must resolve to class /Script/Engine.World. Loading/saving mode
 * accepts exactly the four-byte PersistentLevel prefix with authoritative UE5
 * script offsets. Non-loading mode decodes PersistentLevel, the Levels
 * reference array, CurrentLevel and URL FString; when script offsets are
 * recorded the script start must equal the decoded native end. Legacy
 * EditorViews mode is rejected as unsupported because its layout is not
 * specified. Persistent/level/current references are validated against the
 * package tables. Release success with uasset_world_native_release.
 */
UASSET_API uasset_status uasset_package_decode_world_native(const uasset_package* package,
                                                            uint32_t export_index,
                                                            uint32_t archive_mode,
                                                            uasset_world_native** out,
                                                            uasset_error* error);

/**
 * Decodes UWorld native/legacy fields with explicit gate flags.
 *
 * Same rules as uasset_package_decode_world_native; flags are validated
 * UASSET_WORLD_NATIVE_FLAG_* bits. Outputs remain unchanged on error. Release
 * success with uasset_world_native_release.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export index expected to be a World.
 * @param archive_mode Explicit uasset_world_archive_mode value.
 * @param flags UASSET_WORLD_NATIVE_FLAG_* gate bits.
 * @param out Required output receiving the owned handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_world_native_ex(
    const uasset_package* package, uint32_t export_index, uint32_t archive_mode, uint32_t flags,
    uasset_world_native** out, uasset_error* error);

/**
 * Returns the number of ExtraReferencedObjects references.
 *
 * @param native Decoded world native handle, or NULL.
 * @return Reference count, or 0 for NULL.
 */
UASSET_API uint32_t
uasset_world_native_extra_referenced_object_count(const uasset_world_native* native);

/**
 * Copies one ExtraReferencedObjects package index.
 *
 * @param native Non-NULL decoded world native handle.
 * @param index Zero-based reference index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_world_native_get_extra_referenced_object(
    const uasset_world_native* native, uint32_t index, int32_t* out_ref, uasset_error* error);

/**
 * Returns the number of StreamingLevels references.
 *
 * @param native Decoded world native handle, or NULL.
 * @return Reference count, or 0 for NULL.
 */
UASSET_API uint32_t uasset_world_native_streaming_level_count(const uasset_world_native* native);

/**
 * Copies one StreamingLevels package index.
 *
 * @param native Non-NULL decoded world native handle.
 * @param index Zero-based reference index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_world_native_get_streaming_level(const uasset_world_native* native,
                                                                 uint32_t index, int32_t* out_ref,
                                                                 uasset_error* error);

/** Returns the PersistentLevel package index or 0 for NULL. */
UASSET_API int32_t uasset_world_native_persistent_level(const uasset_world_native* native);

/** Returns the level reference count (0 for loading mode), or 0 for NULL. */
UASSET_API uint32_t uasset_world_native_level_count(const uasset_world_native* native);

/** Copies one Levels array package index. Out unchanged on error. */
UASSET_API uasset_status uasset_world_native_get_level_ref(const uasset_world_native* native,
                                                           uint32_t index, int32_t* out_ref,
                                                           uasset_error* error);

/** Returns the CurrentLevel package index (non-loading mode), or 0. */
UASSET_API int32_t uasset_world_native_current_level(const uasset_world_native* native);

/** Copies the decoded URL string as UTF-8 (empty for loading mode). */
UASSET_API uasset_status uasset_world_native_get_url(const uasset_world_native* native,
                                                     uasset_string* out_url, uasset_error* error);

/** Returns the payload-relative byte offset after the native prefix. */
UASSET_API uint64_t uasset_world_native_native_end_offset(const uasset_world_native* native);

/** Releases a world native handle. NULL is accepted. */
UASSET_API void uasset_world_native_release(uasset_world_native* native);

/** Structured input for the full UWorld native layout encoder. */
typedef struct uasset_world_native_encode_info {
    /** Size of this structure in bytes, set to sizeof(uasset_world_native_encode_info). */
    uint32_t struct_size;
    /** Archive mode (uasset_world_archive_mode). */
    uint32_t archive_mode;
    /** Gate flags (UASSET_WORLD_NATIVE_FLAG_*). */
    uint32_t flags;
    /** PersistentLevel package index. */
    int32_t persistent_level;
    /** Legacy savegame-summary dummy reference when the gate flag is set. */
    int32_t legacy_savegame_summary_ref;
    /** Non-persistent pre-super fields used only by mode 1. */
    uint32_t level_count;
    /** Levels array for mode 1. */
    const int32_t* level_refs;
    /** CurrentLevel reference for mode 1. */
    int32_t current_level;
    /** URL FString for mode 1 (NULL means canonical empty). */
    const uasset_fstring_value* url;
    /** NetDriver reference for mode 1. */
    int32_t net_driver;
    /** LineBatchers reference array for mode 1. */
    uint32_t line_batcher_count;
    /** LineBatchers references for mode 1. */
    const int32_t* line_batcher_refs;
    /** PhysicsField reference for mode 1. */
    int32_t physics_field;
    /** GameState reference for mode 1. */
    int32_t game_state;
    /** AuthorityGameMode reference for mode 1. */
    int32_t authority_game_mode;
    /** NetworkManager reference for mode 1. */
    int32_t network_manager;
    /** NavigationSystem reference for mode 1. */
    int32_t navigation_system;
    /** AvoidanceManager reference for mode 1. */
    int32_t avoidance_manager;
    /** ExtraReferencedObjects reference array (always emitted). */
    uint32_t extra_referenced_object_count;
    /** ExtraReferencedObjects references. */
    const int32_t* extra_referenced_object_refs;
    /** StreamingLevels reference array (always emitted). */
    uint32_t streaming_level_count;
    /** StreamingLevels references. */
    const int32_t* streaming_level_refs;
    /** PIE OriginLocation X,Y,Z. */
    int32_t pie_origin_location[3];
    /** PIE RequestedOriginLocation X,Y,Z. */
    int32_t pie_requested_origin_location[3];
    /** PIE OriginalWorldName FString. */
    const uasset_fstring_value* pie_original_world_name;
    /** Opaque bytes after CurrentLevel for non-loading mode (FURL and following fields). */
    const uint8_t* opaque_tail;
    /** Byte length of opaque_tail. */
    size_t opaque_tail_size;
} uasset_world_native_encode_info;

/**
 * Encodes the full UWorld native layout from a structured input.
 *
 * @param package Non-NULL package handle.
 * @param info Non-NULL structured encoder input.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_encode_world_native_full(
    const uasset_package* package, const uasset_world_native_encode_info* info, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Encodes a UWorld native/legacy prefix for the selected archive mode.
 *
 * Loading/saving mode (0) emits PersistentLevel plus empty
 * ExtraReferencedObjects and StreamingLevels arrays (current layout).
 * Non-loading mode (1) emits PersistentLevel, Levels array count/references,
 * CurrentLevel, URL FString and the documented non-persistent references,
 * followed by ExtraReferencedObjects and StreamingLevels. Legacy EditorViews
 * (2) is refused as unspecified. References use package byte order and are
 * validated against the package tables; counts are bounded by package limits.
 * Only the native layout is emitted; Super and package layout remain the
 * package writer's responsibility. Outputs unchanged on failure.
 */
UASSET_API uasset_status uasset_package_encode_world_native(
    const uasset_package* package, uint32_t archive_mode, int32_t persistent_level,
    const int32_t* level_refs, size_t level_count, int32_t current_level,
    const uasset_fstring_value* url, uint8_t** out_data, size_t* out_size, uasset_error* error);

/** AActor native archive flags (UASSET_ACTOR_NATIVE_FLAG_*). */
#define UASSET_ACTOR_NATIVE_FLAG_PIE_DUPLICATE 0x1U
#define UASSET_ACTOR_NATIVE_FLAG_COOKED_SAVE 0x2U
#define UASSET_ACTOR_NATIVE_FLAG_COOKED_LOAD 0x4U
#define UASSET_ACTOR_NATIVE_FLAG_MIGRATING_REMOTE_OBJECTS 0x8U
#define UASSET_ACTOR_NATIVE_FLAG_PERSISTENT_ARCHIVE 0x10U

/** Decoded AActor native sequence after UObject Super. */
typedef struct uasset_actor_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** UASSET_ACTOR_NATIVE_FLAG_* bits used for the decode. */
    uint32_t flags;
    /** Number of pre-Super owned component references. */
    uint32_t pre_super_owned_component_count;
    /** Nonzero when pre-Super owned components were present. */
    uint8_t has_pre_super_owned_components;
    /** Nonzero when a cooked actor label was decoded. */
    uint8_t has_cooked_label;
    /** Nonzero when the export is cooked. */
    uint8_t is_cooked;
    /** Nonzero when an actor instance GUID was present. */
    uint8_t has_actor_instance_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** FActorInstanceGuid words: 0..3 ActorGuid A..D, 4..7 ActorInstanceGuid A..D. */
    uint32_t actor_instance_guid_words[8];
    /** Opaque trailing byte count left after the actor native prefix. */
    uint32_t opaque_tail_size;
    /** Reserved padding; zero. */
    uint32_t reserved2;
} uasset_actor_native_info;

/**
 * Decodes an AActor export's native layout; label is returned as UTF-8.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export index expected to be an Actor.
 * @param flags UASSET_ACTOR_NATIVE_FLAG_* gate bits.
 * @param out_info Non-NULL destination receiving the decoded summary.
 * @param out_actor_label Required output receiving the decoded UTF-8 actor label.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_actor_native(const uasset_package* package,
                                                            uint32_t export_index, uint32_t flags,
                                                            uasset_actor_native_info* out_info,
                                                            uasset_string* out_actor_label,
                                                            uasset_error* error);

/**
 * Copies one pre-Super owned component reference.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export index expected to be an Actor.
 * @param flags UASSET_ACTOR_NATIVE_FLAG_* gate bits.
 * @param index Zero-based component reference index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_actor_native_get_pre_super_owned_component(
    const uasset_package* package, uint32_t export_index, uint32_t flags, uint32_t index,
    int32_t* out_ref, uasset_error* error);

/** Structured AActor native encode input. */
typedef struct uasset_actor_native_encode_info {
    /** Size of this structure in bytes, set to sizeof(uasset_actor_native_encode_info). */
    uint32_t struct_size;
    /** UASSET_ACTOR_NATIVE_FLAG_* gate bits. */
    uint32_t flags;
    /** Caller-supplied UObject Super bytes; may be NULL when super_size is zero. */
    const uint8_t* super_bytes;
    /** Byte length of super_bytes. */
    size_t super_size;
    /** Pre-Super owned component references; may be NULL when count is zero. */
    const int32_t* pre_super_owned_component_refs;
    /** Number of pre-Super owned component references. */
    uint32_t pre_super_owned_component_count;
    /** Nonzero to emit a cooked actor label. */
    uint8_t has_cooked_label;
    /** Nonzero when the encoded actor is cooked. */
    uint8_t is_cooked;
    /** Nonzero to emit an actor instance GUID. */
    uint8_t has_actor_instance_guid;
    /** Reserved padding; must be zero. */
    uint8_t reserved;
    /** Cooked actor label FString; NULL means canonical empty. */
    const uasset_fstring_value* actor_label;
    /** FActorInstanceGuid words: 0..3 ActorGuid A..D, 4..7 ActorInstanceGuid A..D. */
    uint32_t actor_instance_guid_words[8];
    /** Opaque trailing bytes appended after the encoded prefix. */
    const uint8_t* opaque_tail;
    /** Byte length of opaque_tail. */
    size_t opaque_tail_size;
} uasset_actor_native_encode_info;

/**
 * Encodes an AActor native layout including caller-supplied Super bytes.
 *
 * @param package Non-NULL package handle.
 * @param info Non-NULL structured encoder input.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_encode_actor_native(
    const uasset_package* package, const uasset_actor_native_encode_info* info, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** UActorComponent native archive flags. */
#define UASSET_ACTOR_COMPONENT_NATIVE_FLAG_MIGRATING_REMOTE_OBJECTS 0x1U

/** Decoded UActorComponent native summary. */
typedef struct uasset_actor_component_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** UASSET_ACTOR_COMPONENT_NATIVE_FLAG_* bits used for the decode. */
    uint32_t flags;
    /** Number of UCS ModifiedProperties entries. */
    uint32_t ucs_modified_property_count;
    /** Nonzero when UCS ModifiedProperties were present. */
    uint8_t has_ucs_modified_properties;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Opaque trailing byte count left after the component native prefix. */
    uint32_t opaque_tail_size;
    /** Reserved padding; zero. */
    uint32_t reserved2;
} uasset_actor_component_native_info;

/** Opaque decoded UCSModifiedProperties entries. */
typedef struct uasset_actor_component_native uasset_actor_component_native;

/**
 * Decodes a UActorComponent export's native layout.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export index expected to be an ActorComponent.
 * @param flags UASSET_ACTOR_COMPONENT_NATIVE_FLAG_* gate bits.
 * @param out Required output receiving the owned handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_actor_component_native(
    const uasset_package* package, uint32_t export_index, uint32_t flags,
    uasset_actor_component_native** out, uasset_error* error);

/**
 * Copies the component native summary.
 *
 * The library sets struct_size on the filled record.
 *
 * @param native Non-NULL component native handle.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_actor_component_native_get_info(
    const uasset_actor_component_native* native, uasset_actor_component_native_info* out,
    uasset_error* error);

/**
 * Copies one UCS ModifiedProperties FSimpleMemberReference entry.
 *
 * @param native Non-NULL component native handle.
 * @param index Zero-based UCS modified property index.
 * @param out_member_parent Receives the member parent package index.
 * @param out_member_name Receives the member FName reference.
 * @param out_member_guid_words Receives four FGuid words A..D.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_actor_component_native_get_ucs_modified_property(
    const uasset_actor_component_native* native, uint32_t index, int32_t* out_member_parent,
    uasset_name_ref* out_member_name, uint32_t out_member_guid_words[4], uasset_error* error);

/**
 * Releases a component native handle.
 *
 * @param native Handle to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_actor_component_native_release(uasset_actor_component_native* native);

/** Decoded AWorldSettings fixup-only native boundary and stored gate versions. */
typedef struct uasset_world_settings_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Native field byte count after the Super/lazy marker; always zero. */
    uint32_t native_size;
    /** Nonzero when release_version was stored in the package. */
    uint8_t has_release_version;
    /** Nonzero when enterprise_version was stored in the package. */
    uint8_t has_enterprise_version;
    /** Nonzero when world_setting_version was stored in the package. */
    uint8_t has_world_setting_version;
    /** Nonzero when the HLOD screen size fixup applies. */
    uint8_t fixup_convert_hlod_screen_size;
    /** Nonzero when the bookmark extensibility fixup applies. */
    uint8_t fixup_bookmark_extensibility;
    /** Nonzero when the deprecated hierarchical LOD fixup applies. */
    uint8_t fixup_deprecated_hierarchical_lod;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Stored FReleaseObjectVersion value when has_release_version is nonzero. */
    int32_t release_version;
    /** Stored FEnterpriseObjectVersion value when has_enterprise_version is nonzero. */
    int32_t enterprise_version;
    /** Stored FWorldSettingVersion value when has_world_setting_version is nonzero. */
    int32_t world_setting_version;
} uasset_world_settings_native_info;

/**
 * Decodes AWorldSettings native bytes (must be empty after Super/lazy marker).
 *
 * The library sets struct_size on the filled record.
 *
 * @param package Non-NULL package handle.
 * @param export_index Zero-based export index expected to be a WorldSettings object.
 * @param out Non-NULL destination receiving the decoded summary.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_world_settings_native(
    const uasset_package* package, uint32_t export_index, uasset_world_settings_native_info* out,
    uasset_error* error);

/**
 * Encodes AWorldSettings native bytes (always zero native field bytes).
 *
 * @param package Non-NULL package handle.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_encode_world_settings_native(const uasset_package* package,
                                                                     uint8_t** out_data,
                                                                     size_t* out_size,
                                                                     uasset_error* error);

/** Fixed summary of decoded UWorld member reference arrays. */
typedef struct uasset_world_members_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of StreamingLevels object references. */
    uint32_t streaming_level_count;
    /** Number of ExtraReferencedObjects object references. */
    uint32_t extra_referenced_object_count;
    /** Nonzero when StreamingLevels was present as a tagged property. */
    uint8_t has_streaming_levels;
    /** Nonzero when ExtraReferencedObjects was present as a tagged property. */
    uint8_t has_extra_referenced_objects;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Number of decoded editor-only Layers object references. */
    uint32_t layer_count;
    /** Nonzero when editor-only Layers was present as a tagged property. */
    uint8_t has_layers;
    /** Reserved padding; zero. */
    uint8_t reserved_layers[3];
} uasset_world_members_info;

/** Opaque decoded UWorld StreamingLevels/ExtraReferencedObjects references. */
typedef struct uasset_world_members uasset_world_members;

/**
 * Decodes UWorld member object-reference arrays from its tagged property stream.
 *
 * Reads top-level ArrayProperty values named StreamingLevels,
 * ExtraReferencedObjects and editor-only Layers (object-reference arrays),
 * preserving reference order. The export must be a UWorld-classed object with
 * a discoverable property frame. Missing properties succeed with the
 * corresponding has flag zero. Outputs are unchanged on failure. Release
 * success with uasset_world_members_release.
 */
UASSET_API uasset_status uasset_package_decode_world_members(const uasset_package* package,
                                                             uint32_t export_index,
                                                             uasset_world_members** out_members,
                                                             uasset_error* error);

/** Copies fixed world member counts and presence flags. */
UASSET_API uasset_status uasset_world_members_get_info(const uasset_world_members* members,
                                                       uasset_world_members_info* out,
                                                       uasset_error* error);

/** Copies one StreamingLevels package index. Out unchanged on error. */
UASSET_API uasset_status uasset_world_members_get_streaming_level(
    const uasset_world_members* members, uint32_t index, int32_t* out_ref, uasset_error* error);

/** Copies one ExtraReferencedObjects package index. Out unchanged on error. */
UASSET_API uasset_status uasset_world_members_get_extra_referenced_object(
    const uasset_world_members* members, uint32_t index, int32_t* out_ref, uasset_error* error);

/** Copies one editor-only Layers package index. Out unchanged on error. */
UASSET_API uasset_status uasset_world_members_get_layer(const uasset_world_members* members,
                                                        uint32_t index, int32_t* out_ref,
                                                        uasset_error* error);

/** Releases a world members handle. NULL is accepted. */
UASSET_API void uasset_world_members_release(uasset_world_members* members);

/** Decoded documented ULevel reflected members. */
typedef struct uasset_level_reflected_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when LevelScriptActor was present. */
    uint8_t has_level_script_actor;
    /** Nonzero when WorldSettings was present. */
    uint8_t has_world_settings;
    /** Nonzero when WorldDataLayers was present. */
    uint8_t has_world_data_layers;
    /** Nonzero when LevelBuildDataId was present. */
    uint8_t has_level_build_data_id;
    /** Nonzero when LightBuildLevelOffset was present. */
    uint8_t has_light_build_level_offset;
    /** Nonzero when LightmapTotalSize was present. */
    uint8_t has_lightmap_total_size;
    /** Nonzero when ShadowmapTotalSize was present. */
    uint8_t has_shadowmap_total_size;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** LevelScriptActor package index. */
    int32_t level_script_actor_ref;
    /** WorldSettings package index. */
    int32_t world_settings_ref;
    /** WorldDataLayers package index. */
    int32_t world_data_layers_ref;
    /** LevelBuildDataId words A..D. */
    uint32_t level_build_data_id_words[4];
    /** LightBuildLevelOffset X,Y,Z. */
    int32_t light_build_level_offset[3];
    /** LightmapTotalSize float value. */
    double lightmap_total_size;
    /** ShadowmapTotalSize float value. */
    double shadowmap_total_size;
    /** Nonzero when NavDataChunks was present. */
    uint8_t has_nav_data_chunks;
    /** Nonzero when StaticNavigableGeometry was present. */
    uint8_t has_static_navigable_geometry;
    /** Nonzero when MapBuildData was present. */
    uint8_t has_map_build_data;
    /** Nonzero when WorldPartitionRuntimeCell was present. */
    uint8_t has_world_partition_runtime_cell;
    /** Reserved padding; zero. */
    uint8_t reserved2[4];
    /** MapBuildData object package index. */
    int32_t map_build_data_ref;
    /** Stored NavDataChunks value node kind (uasset_value_kind). */
    uint32_t nav_data_chunks_kind;
    /** Bounded NavDataChunks element count from stored tagged metadata. */
    uint32_t nav_data_chunks_count;
    /** Stored NavDataChunks raw value byte size. */
    uint64_t nav_data_chunks_value_size;
    /** Decoded StaticNavigableGeometry byte count. */
    uint64_t static_navigable_geometry_size;
    /** Nonzero when StaticNavigableGeometry bytes were decoded as bytes. */
    uint8_t static_navigable_geometry_decoded;
    /** Nonzero when WorldPartitionRuntimeCell carried direct soft-path names. */
    uint8_t world_partition_runtime_cell_has_soft_path_names;
    /** Nonzero when WorldPartitionRuntimeCell value was decoded as a soft path. */
    uint8_t world_partition_runtime_cell_decoded;
    /** Reserved padding; zero. */
    uint8_t reserved3;
    /** Stored soft object path table index, or -1 for inline paths. */
    int32_t world_partition_runtime_cell_table_index;
    /** Stored soft path package FName when has_soft_path_names is nonzero. */
    uasset_name_ref world_partition_runtime_cell_package_name;
    /** Stored soft path asset FName when has_soft_path_names is nonzero. */
    uasset_name_ref world_partition_runtime_cell_asset_name;
} uasset_level_reflected_info;

/**
 * Decodes documented reflected ULevel member properties.
 *
 * Reads top-level tagged properties LevelScriptActor, WorldSettings,
 * WorldDataLayers, LevelBuildDataId (FGuid), LightBuildLevelOffset
 * (FIntVector), LightmapTotalSize, ShadowmapTotalSize, MapBuildData (object
 * reference), StaticNavigableGeometry (byte geometry payload),
 * WorldPartitionRuntimeCell (FSoftObjectPath) and NavDataChunks (generic
 * bounded metadata because its element schema is not specified). Missing
 * properties succeed with has flags zero; malformed present values fail with
 * outputs unchanged. Native ActorFolders/PIE/navigation ordering remains
 * unspecified and is not inferred here.
 */
UASSET_API uasset_status uasset_package_decode_level_reflected(const uasset_package* package,
                                                               uint32_t export_index,
                                                               uasset_level_reflected_info* out,
                                                               uasset_error* error);

/** Opaque variable payloads decoded from ULevel reflected properties. */
typedef struct uasset_level_reflected_extras uasset_level_reflected_extras;

/**
 * Decodes variable ULevel reflected payloads (NavDataChunks raw value,
 * StaticNavigableGeometry bytes and WorldPartitionRuntimeCell path text).
 *
 * Uses the same named-property rules as uasset_package_decode_level_reflected;
 * absent properties yield empty payloads. Outputs unchanged on failure.
 * Release success with uasset_level_reflected_extras_release.
 */
UASSET_API uasset_status uasset_package_decode_level_reflected_extras(
    const uasset_package* package, uint32_t export_index,
    uasset_level_reflected_extras** out_extras, uasset_error* error);

/** Borrows the exact stored NavDataChunks value bytes (may be NULL/0 when absent). */
UASSET_API uasset_status uasset_level_reflected_extras_get_nav_data_chunks_raw(
    const uasset_level_reflected_extras* extras, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Borrows decoded StaticNavigableGeometry bytes (may be NULL/0 when absent). */
UASSET_API uasset_status uasset_level_reflected_extras_get_static_navigable_geometry(
    const uasset_level_reflected_extras* extras, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Copies the decoded WorldPartitionRuntimeCell soft path text as UTF-8. */
UASSET_API uasset_status uasset_level_reflected_extras_get_world_partition_runtime_cell_path(
    const uasset_level_reflected_extras* extras, uasset_string* out_path, uasset_error* error);

/** Releases a level reflected extras handle. NULL is accepted. */
UASSET_API void uasset_level_reflected_extras_release(uasset_level_reflected_extras* extras);

/**
 * Discovers the persistent level's WorldSettings and WorldPartition references.
 *
 * Reads the ULevel reflected WorldSettings object reference and, when it is a
 * local export, decodes that AWorldSettings export's WorldPartition property.
 * A missing WorldSettings or non-local WorldSettings reference still succeeds
 * with has_world_settings=0 or is_local_world_settings=0 respectively. Outputs
 * are unchanged on failure.
 */
UASSET_API uasset_status uasset_package_discover_world_partition(
    const uasset_package* package, uint32_t level_export_index, uint8_t* out_has_world_settings,
    int32_t* out_world_settings_ref, uint8_t* out_is_local_world_settings,
    uint32_t* out_world_settings_export_index, uint8_t* out_has_world_partition,
    int32_t* out_world_partition_ref, uasset_error* error);

/** Decoded documented AActor reflected fields. */
typedef struct uasset_actor_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when RootComponent was present. */
    uint8_t has_root_component;
    /** Nonzero when ParentComponent was present. */
    uint8_t has_parent_component;
    /** Nonzero when FolderPath was present. */
    uint8_t has_folder_path;
    /** Nonzero when ActorGuid was present. */
    uint8_t has_actor_guid;
    /** Nonzero when ContentBundleGuid was present. */
    uint8_t has_content_bundle_guid;
    /** Nonzero when Tags was present. */
    uint8_t has_tags;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** RootComponent package index. */
    int32_t root_component_ref;
    /** ParentComponent package index. */
    int32_t parent_component_ref;
    /** FolderPath FName. */
    uasset_name_ref folder_path;
    /** ActorGuid words A..D. */
    uint32_t actor_guid_words[4];
    /** ContentBundleGuid words A..D. */
    uint32_t content_bundle_guid_words[4];
    /** Number of Tags FName entries. */
    uint32_t tag_count;
} uasset_actor_fields_info;

/** Opaque decoded AActor reflected fields (owns Tags array). */
typedef struct uasset_actor_fields uasset_actor_fields;

/**
 * Decodes documented AActor reflected fields from a tagged property frame.
 *
 * Reads RootComponent, ParentComponent, FolderPath, ActorGuid,
 * ContentBundleGuid and Tags (TArray<FName>). Missing properties succeed with
 * has flags zero. Outputs are unchanged on failure. Release success with
 * uasset_actor_fields_release.
 */
UASSET_API uasset_status uasset_package_decode_actor_fields(const uasset_package* package,
                                                            uint32_t export_index,
                                                            uasset_actor_fields** out_actor,
                                                            uasset_error* error);

/** Copies fixed decoded AActor fields. */
UASSET_API uasset_status uasset_actor_fields_get_info(const uasset_actor_fields* actor,
                                                      uasset_actor_fields_info* out,
                                                      uasset_error* error);

/** Copies one Tags FName reference. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_fields_get_tag(const uasset_actor_fields* actor,
                                                     uint32_t index, uasset_name_ref* out_name,
                                                     uasset_error* error);

/** Releases an actor fields handle. NULL is accepted. */
UASSET_API void uasset_actor_fields_release(uasset_actor_fields* actor);

/** Decoded documented UActorComponent reflected fields. */
typedef struct uasset_actor_component_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when CreationMethod was present. */
    uint8_t has_creation_method;
    /** Nonzero when CreationMethod was stored as a numeric scalar. */
    uint8_t has_creation_method_numeric;
    /** Nonzero when CreationMethod carried a stored FName. */
    uint8_t has_creation_method_name;
    /** Nonzero when bIsEditorOnly was present. */
    uint8_t has_is_editor_only;
    /** Decoded bIsEditorOnly. */
    uint8_t is_editor_only;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Stored CreationMethod enum FName when has_creation_method_name. */
    uasset_name_ref creation_method_name;
    /** Stored numeric CreationMethod value when has_creation_method_numeric. */
    int64_t creation_method_numeric;
} uasset_actor_component_fields_info;

/**
 * Decodes documented UActorComponent reflected fields from a tagged frame.
 *
 * Reads CreationMethod (stored enum name or numeric scalar without applying
 * an unspecified legacy fixup) and bIsEditorOnly. Missing properties succeed
 * with has flags zero. Outputs are unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_actor_component_fields(
    const uasset_package* package, uint32_t export_index, uasset_actor_component_fields_info* out,
    uasset_error* error);

/** Decoded ULevel Actors TArray prefix metadata. */
typedef struct uasset_level_actors_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of actor package indices. */
    uint32_t actor_count;
    /** Payload-relative offset of the first actor package index (4). */
    uint32_t actors_offset;
    /** Reserved padding; zero. */
    uint32_t reserved;
} uasset_level_actors_info;

/**
 * Decodes the ULevel Actors TArray package-index array from a verified range.
 *
 * Accepts the TArray form (int32 count >= 0 followed by count int32 package
 * indices). The legacy TTransArray form is rejected as unsupported because its
 * on-disk layout differs and is not fully specified. The entire array must fit
 * within the supplied bytes; out_consumed reports exact bytes consumed.
 */
UASSET_API uasset_status uasset_level_native_actors_decode(uint8_t swapped, const uint8_t* data,
                                                           size_t size, uint8_t legacy_trans_array,
                                                           uasset_level_actors_info* out,
                                                           size_t* out_consumed,
                                                           uasset_error* error);

/**
 * Reads one actor package index from decoded ULevel Actors bytes.
 */
UASSET_API uasset_status uasset_level_native_actor_ref(const uint8_t* data, size_t size,
                                                       uint8_t swapped, uint32_t index,
                                                       int32_t* out_ref, uasset_error* error);

/**
 * Decodes FActorInstanceGuid: two consecutive 16-byte FGuid values.
 *
 * Output words 0..3 are ActorGuid A..D and words 4..7 are ActorInstanceGuid
 * A..D. Consumes exactly 32 bytes.
 */
UASSET_API uasset_status uasset_actor_instance_guid_decode(uint8_t swapped, const uint8_t* data,
                                                           size_t size, uint32_t* out_guid_words,
                                                           size_t* out_consumed,
                                                           uasset_error* error);

/**
 * Decodes ALevelInstance::LevelInstanceActorGuid (one FGuid) from a verified
 * byte range. Consumes exactly 16 bytes.
 */
UASSET_API uasset_status uasset_level_instance_actor_guid_decode(uint8_t swapped,
                                                                 const uint8_t* data, size_t size,
                                                                 uint32_t* out_guid_words,
                                                                 size_t* out_consumed,
                                                                 uasset_error* error);

/**
 * Computes FLevelInstanceID::Hash from container and actor-name hash inputs.
 *
 * Computes seed = CityHash64(actor_fname_bytes), then
 * hash = CityHash64WithSeed(container_id[16], seed). The caller supplies the
 * serialized actor FName bytes; when the world is a game world the documented
 * formula includes the short package name bytes in that input. Container ID
 * bytes are the 16-byte FActorContainerID FGuid serialization.
 */
UASSET_API uasset_status uasset_level_instance_id_hash(const uint8_t* container_id,
                                                       size_t container_size,
                                                       const uint8_t* actor_fname_bytes,
                                                       size_t actor_fname_size, uint64_t* out_hash,
                                                       uasset_error* error);

/** Structured FLevelInstanceID identity fields and hash. */
typedef struct uasset_level_instance_id {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Computed FLevelInstanceID Hash value. */
    uint64_t hash;
    /** FActorContainerID serialized FGuid words A..D. */
    uint32_t container_id_words[4];
    /** Actor FName reference. */
    uasset_name_ref actor_name;
    /** Package short name reference. */
    uasset_name_ref package_short_name;
    /** Nonzero when game-world hash inclusion policy was used. */
    uint8_t is_game_world;
    /** Nonzero when hash was populated. */
    uint8_t has_hash;
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
} uasset_level_instance_id;

/**
 * Computes FLevelInstanceID::Hash with explicit game-world policy.
 *
 * The seed is CityHash64 over actor_fname_bytes; when is_game_world is
 * nonzero the package_short_name_bytes follow the actor FName bytes in that
 * seed input. The final hash is CityHash64WithSeed over container_id bytes
 * with that seed. Output unchanged on error.
 */
UASSET_API uasset_status uasset_level_instance_id_hash_policy(
    const uint8_t* container_id, size_t container_size, const uint8_t* actor_fname_bytes,
    size_t actor_fname_size, const uint8_t* package_short_name_bytes,
    size_t package_short_name_size, uint8_t is_game_world, uint64_t* out_hash, uasset_error* error);

/**
 * Builds a structured FLevelInstanceID from identity fields and hash inputs.
 *
 * Serializes container_id_words as sixteen little-endian bytes and applies
 * uasset_level_instance_id_hash_policy with is_game_world. Output unchanged on
 * error.
 */
UASSET_API uasset_status uasset_level_instance_id_build(
    const uint32_t container_id_words[4], const uint8_t* actor_fname_bytes, size_t actor_fname_size,
    const uint8_t* package_short_name_bytes, size_t package_short_name_size,
    uasset_name_ref actor_name, uasset_name_ref package_short_name, uint8_t is_game_world,
    uasset_level_instance_id* out_id, uasset_error* error);

/**
 * Compares two FLevelInstanceID values including Hash, ContainerID, ActorName
 * and PackageShortName. out_equal receives 1 on equality and 0 otherwise.
 */
UASSET_API uasset_status uasset_level_instance_id_equals(const uasset_level_instance_id* left,
                                                         const uasset_level_instance_id* right,
                                                         uint8_t* out_equal, uasset_error* error);

/**
 * Looks up the WorldSettingVer custom version in a package.
 *
 * Key words are 0x1ED048F4, 0x2F2E4C68, 0x89D053A4, 0xF18F102D. Outputs are
 * unchanged when the package is NULL.
 */
UASSET_API uasset_status uasset_package_get_world_setting_custom_version(
    const uasset_package* package, uint8_t* out_found, int32_t* out_version, uasset_error* error);

/** Availability of the reflected ULevel Actors object-reference array. */
typedef enum uasset_level_actor_list_state {
    /** A standard reflected Actors array was stored and decoded. */
    UASSET_LEVEL_ACTOR_LIST_STORED = 1,
    /** No top-level Actors tag was present in the authoritative tagged frame. */
    UASSET_LEVEL_ACTOR_LIST_ABSENT = 2,
    /** A top-level Actors tag was present with SkipSerialize and no value bytes. */
    UASSET_LEVEL_ACTOR_LIST_SKIPPED = 3
} uasset_level_actor_list_state;

/** Fixed summary of a decoded reflected ULevel Actors list. */
typedef struct uasset_level_actor_list_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Availability state (uasset_level_actor_list_state). */
    uint32_t state;
    /** Number of stored actor package indices; zero when absent or skipped. */
    uint32_t actor_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
} uasset_level_actor_list_info;

/** Opaque decoded ULevel reflected Actors package-index array. */
typedef struct uasset_level_actor_list uasset_level_actor_list;

/**
 * Decodes the reflected ULevel Actors array from its authoritative tagged frame.
 *
 * The export must be proved to be /Script/Engine.Level or a local subclass.
 * Only a top-level tag whose resolved name is exactly "Actors" is inspected;
 * duplicate, array-indexed, unknown-flag, binary/native, overridable/delta,
 * or nonstandard ArrayProperty/ObjectProperty type trees fail closed. Missing
 * and SkipSerialize tags succeed with ABSENT or SKIPPED state and zero actors;
 * an explicit empty array succeeds with STORED state and zero actors. The
 * standard array is decoded from its exact value bytes into raw package
 * indices, validating each against the package import/export tables while
 * preserving order, multiplicity, null, import and local references.
 *
 * This reflected stored array is not the native ULevel Actors range and does
 * not replace the existing uasset_level_native_actors_decode /
 * uasset_level_native_actor_ref API; native range bytes are never scanned.
 * Referenced actor classes are not classified. Outputs are unchanged on
 * failure. Release success with uasset_level_actor_list_release.
 */
UASSET_API uasset_status uasset_package_decode_level_reflected_actors(const uasset_package* package,
                                                                      uint32_t level_export_index,
                                                                      uasset_level_actor_list** out,
                                                                      uasset_error* error);

/**
 * Decodes the reflected ULevel Actors array with optional ancestry context.
 *
 * Identical to uasset_package_decode_level_reflected_actors except that the
 * Level class ancestry proof may resolve imported classes through the borrowed
 * external schema context. A NULL context is local-only. Context affects class
 * ancestry proof only; reflected array decoding and outputs are unchanged. The
 * context is borrowed for the duration of the call, is never retained or
 * released by the library, and its registered packages must remain alive and
 * immutable. On success the caller owns *out and must release it with
 * uasset_level_actor_list_release; *out and error outputs are unchanged on
 * failure.
 *
 * @param package Non-NULL package handle.
 * @param level_export_index Zero-based export index expected to be a Level.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL destination receiving the decoded handle; unchanged on error.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_level_reflected_actors_with_context(
    const uasset_package* package, uint32_t level_export_index,
    uasset_external_schema_context* context, uasset_level_actor_list** out, uasset_error* error);

/** Provenance of ULevel reflected actors membership evidence. */
typedef enum uasset_level_actor_provenance {
    /** No membership evidence was recorded. */
    UASSET_LEVEL_ACTOR_PROVENANCE_NONE = 0,
    /** Stored reflected Actors array evidence. */
    UASSET_LEVEL_ACTOR_PROVENANCE_REFLECTED = 1
} uasset_level_actor_provenance;

/** Availability of native ULevel actors membership evidence at package level. */
typedef enum uasset_level_actor_native_state {
    /** Native Actors byte ranges are not decoded without verified offsets. */
    UASSET_LEVEL_ACTOR_NATIVE_STATE_UNAVAILABLE = 0
} uasset_level_actor_native_state;

/** Structured blocker explaining unavailable native ULevel actors evidence. */
typedef enum uasset_level_actor_native_blocker {
    /** No native blocker was recorded; not produced by current queries. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_NONE = 0,
    /** Native byte ranges require verified package-specific offsets. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_VERIFIED_BYTE_RANGE_REQUIRED = 1,
    /** Stock legacy TTransArray form remains unsupported. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_LEGACY_TRANS_ARRAY_UNSUPPORTED = 2,
    /** FReleaseObjectVersion gate is absent, so package age is unproven. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_ABSENT = 3,
    /** FReleaseObjectVersion gate appears more than once and contradicts itself. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_CONFLICT = 4,
    /** FReleaseObjectVersion gate value is malformed or negative. */
    UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_INVALID = 5
} uasset_level_actor_native_blocker;

/**
 * Fixed ULevel actor membership summary with independent evidence channels.
 *
 * Reflected and native membership are reported separately and never merged
 * into a precedence or authority verdict. Reflected evidence preserves stored
 * array order, multiplicity, null, import and unresolved references from the
 * strict reflected decoder. Native actors evidence is always unavailable at
 * package level: no native actor count is fabricated and refs zero; the native
 * blocker identifies whether verified byte ranges, legacy TTransArray support,
 * or a missing, conflicting or malformed FReleaseObjectVersion gate prevents
 * native decoding. Non-authoritative local-export discovery is intentionally
 * excluded from membership because exports within a Level are not membership.
 * Callers may pass struct_size zero or a size of at least
 * sizeof(uasset_level_actor_membership_info); a nonzero smaller size is
 * rejected with UASSET_ERROR_INVALID_ARGUMENT and all outputs remain unchanged.
 * On success the library sets struct_size to sizeof(uasset_level_actor_membership_info).
 */
typedef struct uasset_level_actor_membership_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** Reflected availability state (uasset_level_actor_list_state). */
    uint32_t reflected_state;
    /** Number of stored reflected actor package indices. */
    uint32_t reflected_count;
    /** Reflected provenance (uasset_level_actor_provenance). */
    uint32_t reflected_provenance;
    /** Native availability state (uasset_level_actor_native_state). */
    uint32_t native_state;
    /** Native blocker (uasset_level_actor_native_blocker). */
    uint32_t native_blocker;
    /** Native actor count; always zero, no count is fabricated. */
    uint32_t native_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
} uasset_level_actor_membership_info;

/**
 * Queries reflected and native ULevel actor membership evidence.
 *
 * Reflected availability is obtained through the strict reflected Actors
 * decoder after proving the Level class ancestry with the optional context.
 * The reflected state reports STORED, ABSENT or SKIPPED with its count and
 * REFLECTED provenance. Native availability is always UNAVAILABLE and the
 * native count is zero; the blocker distinguishes FReleaseObjectVersion gate
 * absence, conflict, invalidity, legacy TTransArray unsupported (< 3), or
 * verified byte range required (>= 3). The two channels are independent and
 * no merged authority or precedence field is reported. The context is borrowed
 * for the duration of the call, is never retained or released by the library,
 * and its registered packages must remain alive and immutable; NULL is
 * local-only. Callers may pass struct_size zero or a size of at least
 * sizeof(uasset_level_actor_membership_info); a nonzero smaller size is
 * rejected with UASSET_ERROR_INVALID_ARGUMENT. On any failure *out is
 * unchanged.
 *
 * @param package Non-NULL package handle.
 * @param level_export_index Zero-based export index expected to be a Level.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL destination; unchanged on error.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_query_level_actor_membership(
    const uasset_package* package, uint32_t level_export_index,
    uasset_external_schema_context* context, uasset_level_actor_membership_info* out,
    uasset_error* error);

/**
 * Copies the fixed summary of a decoded reflected ULevel Actors list.
 *
 * @param list Decoded level actor list handle.
 * @param out Destination summary; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_level_actor_list_get_info(const uasset_level_actor_list* list,
                                                          uasset_level_actor_list_info* out,
                                                          uasset_error* error);

/**
 * Copies one stored actor package index in array order.
 *
 * @param list Decoded level actor list handle.
 * @param index Zero-based actor element index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_level_actor_list_get_actor_ref(const uasset_level_actor_list* list,
                                                               uint32_t index, int32_t* out_ref,
                                                               uasset_error* error);

/**
 * Releases a decoded level actor list handle. NULL is accepted.
 *
 * @param list Handle to release, or NULL.
 */
UASSET_API void uasset_level_actor_list_release(uasset_level_actor_list* list);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_LEVELS_H */
