// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_SEMANTICS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_SEMANTICS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read-only World Partition discovery result for one ULevel export.
 *
 * has_world_partition_property reports the stored AWorldSettings property
 * presence regardless of nullness. is_partitioned follows the specification's
 * object-presence rule and is nonzero only when the property holds a valid
 * non-null object reference (local export or import). Reference kinds use
 * uasset_reference_kind; local target export indices are zero when not local.
 * Class paths of the ULevel and any local WorldSettings target are validated.
 */
typedef struct uasset_world_partition_status {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Local WorldSettings export index when world_settings_is_local. */
    uint32_t world_settings_export_index;
    /** Local WorldPartition target export index when world_partition_is_local. */
    uint32_t world_partition_export_index;
    /** uasset_reference_kind of WorldPartition when has_world_partition_property. */
    uint32_t world_partition_reference_kind;
    /** Stored ULevel::WorldSettings package index when has_world_settings. */
    int32_t world_settings_ref;
    /** Stored AWorldSettings::WorldPartition package index when present. */
    int32_t world_partition_ref;
    /** Nonzero when ULevel::WorldSettings was present. */
    uint8_t has_world_settings;
    /** Nonzero when WorldSettings resolves to a local WorldSettings export. */
    uint8_t world_settings_is_local;
    /** Nonzero when AWorldSettings::WorldPartition was present. */
    uint8_t has_world_partition_property;
    /** Nonzero when WorldPartition resolves to a local export. */
    uint8_t world_partition_is_local;
    /** Nonzero when a non-null WorldPartition object reference is present. */
    uint8_t is_partitioned;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_world_partition_status;

/**
 * Discovers and validates World Partition presence for a ULevel export.
 *
 * The level export must resolve to /Script/Engine.Level. A local WorldSettings
 * reference must resolve to /Script/Engine.WorldSettings; imported
 * WorldSettings references remain non-local without guessed class validation.
 * A present WorldPartition property is classified against package tables and
 * a valid non-null reference marks the world as partitioned; an explicit null
 * property is reported as present-but-not-partitioned. Outputs are unchanged
 * on failure; error may be NULL. No object-graph traversal or unknown field
 * decoding is performed.
 */
UASSET_API uasset_status uasset_package_classify_world_partition(const uasset_package* package,
                                                                 uint32_t level_export_index,
                                                                 uasset_world_partition_status* out,
                                                                 uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
