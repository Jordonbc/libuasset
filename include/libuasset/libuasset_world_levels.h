#ifndef LIBUASSET_LIBUASSET_WORLD_LEVELS_H
#define LIBUASSET_LIBUASSET_WORLD_LEVELS_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Explicit archive mode used to decode UWorld native/legacy fields. */
typedef enum lu_world_archive_mode {
    /** Loading/saving archive: only PersistentLevel precedes the script stream. */
    LU_WORLD_ARCHIVE_LOADING_SAVING = 0,
    /** Non-loading archive: PersistentLevel, Levels array, CurrentLevel, URL. */
    LU_WORLD_ARCHIVE_NON_LOADING = 1,
    /** Very old legacy EditorViews prefix; layout not documented, rejected. */
    LU_WORLD_ARCHIVE_LEGACY_EDITOR_VIEWS = 2
} lu_world_archive_mode;

/** Opaque decoded UWorld native/legacy prefix fields. */
typedef struct lu_world_native lu_world_native;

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
 * package tables. Release success with lu_world_native_release.
 */
LU_API lu_status lu_package_decode_world_native(const lu_package* package,
                                                uint32_t export_index, uint32_t archive_mode,
                                                lu_world_native** out, lu_error* error);

/** Returns the PersistentLevel package index or 0 for NULL. */
LU_API int32_t lu_world_native_persistent_level(const lu_world_native* native);

/** Returns the level reference count (0 for loading mode), or 0 for NULL. */
LU_API uint32_t lu_world_native_level_count(const lu_world_native* native);

/** Copies one Levels array package index. Out unchanged on error. */
LU_API lu_status lu_world_native_get_level_ref(const lu_world_native* native, uint32_t index,
                                               int32_t* out_ref, lu_error* error);

/** Returns the CurrentLevel package index (non-loading mode), or 0. */
LU_API int32_t lu_world_native_current_level(const lu_world_native* native);

/** Copies the decoded URL string as UTF-8 (empty for loading mode). */
LU_API lu_status lu_world_native_get_url(const lu_world_native* native, lu_string* out_url,
                                         lu_error* error);

/** Returns the payload-relative byte offset after the native prefix. */
LU_API uint64_t lu_world_native_native_end_offset(const lu_world_native* native);

/** Releases a world native handle. NULL is accepted. */
LU_API void lu_world_native_release(lu_world_native* native);

/** Decoded ULevel Actors TArray prefix metadata. */
typedef struct lu_level_actors_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of actor package indices. */
    uint32_t actor_count;
    /** Payload-relative offset of the first actor package index (4). */
    uint32_t actors_offset;
    /** Reserved padding; zero. */
    uint32_t reserved;
} lu_level_actors_info;

/**
 * Decodes the ULevel Actors TArray package-index array from a verified range.
 *
 * Accepts the TArray form (int32 count >= 0 followed by count int32 package
 * indices). The legacy TTransArray form is rejected as unsupported because its
 * on-disk layout differs and is not fully specified. The entire array must fit
 * within the supplied bytes; out_consumed reports exact bytes consumed.
 */
LU_API lu_status lu_level_native_actors_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint8_t legacy_trans_array,
                                               lu_level_actors_info* out, size_t* out_consumed,
                                               lu_error* error);

/**
 * Reads one actor package index from decoded ULevel Actors bytes.
 */
LU_API lu_status lu_level_native_actor_ref(const uint8_t* data, size_t size, uint8_t swapped,
                                          uint32_t index, int32_t* out_ref, lu_error* error);

/**
 * Decodes FActorInstanceGuid: two consecutive 16-byte FGuid values.
 *
 * Output words 0..3 are ActorGuid A..D and words 4..7 are ActorInstanceGuid
 * A..D. Consumes exactly 32 bytes.
 */
LU_API lu_status lu_actor_instance_guid_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint32_t* out_guid_words, size_t* out_consumed,
                                               lu_error* error);

/**
 * Decodes ALevelInstance::LevelInstanceActorGuid (one FGuid) from a verified
 * byte range. Consumes exactly 16 bytes.
 */
LU_API lu_status lu_level_instance_actor_guid_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size, uint32_t* out_guid_words,
                                                     size_t* out_consumed, lu_error* error);

/**
 * Computes FLevelInstanceID::Hash from container and actor-name hash inputs.
 *
 * Computes seed = CityHash64(actor_fname_bytes), then
 * hash = CityHash64WithSeed(container_id[16], seed). The caller supplies the
 * serialized actor FName bytes; when the world is a game world the documented
 * formula includes the short package name bytes in that input. Container ID
 * bytes are the 16-byte FActorContainerID FGuid serialization.
 */
LU_API lu_status lu_level_instance_id_hash(const uint8_t* container_id, size_t container_size,
                                           const uint8_t* actor_fname_bytes,
                                           size_t actor_fname_size, uint64_t* out_hash,
                                           lu_error* error);

/**
 * Looks up the WorldSettingVer custom version in a package.
 *
 * Key words are 0x1ED048F4, 0x2F2E4C68, 0x89D053A4, 0xF18F102D. Outputs are
 * unchanged when the package is NULL.
 */
LU_API lu_status lu_package_get_world_setting_custom_version(const lu_package* package,
                                                             uint8_t* out_found,
                                                             int32_t* out_version,
                                                             lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_WORLD_LEVELS_H */
