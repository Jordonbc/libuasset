// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded native prefix of a UWorld export in the supported loading/saving
 * package archive form.
 *
 * UWorld writes PersistentLevel before UObject::Serialize and therefore before
 * its tagged property stream. This decoder accepts only the loading/saving
 * archive prefix (exactly one four-byte package index), not legacy EditorViews
 * or non-loading Levels/CurrentLevel/URL prefix fields.
 */
typedef struct uasset_world_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** PersistentLevel raw package index. */
    int32_t persistent_level;
    /** Nonzero when the script stream starts immediately after PersistentLevel. */
    uint8_t has_persistent_level;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Export payload offset of the tagged property stream start. */
    uint64_t script_start_offset;
    /** Export payload offset of the tagged property stream end. */
    uint64_t script_end_offset;
} uasset_world_prefix_info;

/**
 * Decodes the UWorld native prefix and returns the script bounds.
 *
 * Requires an export whose class path is /Script/Engine.World in a supported
 * UE5 package with authoritative script offsets and a four-byte loading/saving
 * archive prefix. PersistentLevel index is validated against the package
 * tables (0 is null). On failure out is unchanged; unknown prefix layouts
 * (legacy/non-loading archives) return UASSET_ERROR_UNSUPPORTED_OPERATION. Use the
 * normal tagged property APIs with the returned bounds or
 * uasset_package_read_export_properties for reflected properties. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_world_prefix(uasset_package* package,
                                                            uint32_t export_index,
                                                            uasset_world_prefix_info* out_info,
                                                            uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_H */
