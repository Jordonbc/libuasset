// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_ANIMATION_BLUEPRINT_H
#define LIBUASSET_ADVANCED_BLUEPRINT_ANIMATION_BLUEPRINT_H

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_variants.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Animation Blueprint variant classified from the export class path. */
typedef enum uasset_animation_blueprint_variant {
    /** Export is not an animation Blueprint-family object. */
    UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE = 0,
    /** UAnimBlueprint export. */
    UASSET_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT = 1,
    /** UAnimBlueprintGeneratedClass export. */
    UASSET_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS = 2
} uasset_animation_blueprint_variant;

/**
 * Typed read-only summary of reflected animation Blueprint fields.
 *
 * Flag fields preserve both presence and decoded value. Groups are exposed by
 * the existing uasset_blueprint_object_anim_group_count/get accessors; this summary
 * reports the count without copying entries. Unknown/unsupported reflected tags
 * remain in the underlying uasset_blueprint_object snapshot, and the tag counters
 * report how many were encountered. Fields are populated only for animation
 * Blueprint and animation generated-class variants; other objects return
 * variant NONE with absent fields.
 */
typedef struct uasset_animation_blueprint_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One of uasset_animation_blueprint_variant. */
    uint32_t variant;
    /** Underlying uasset_blueprint_object_kind value. */
    uint32_t object_kind;
    /** Export table index. */
    uint32_t export_index;
    /** Number of non-terminating reflected tags in wire order. */
    uint32_t tag_count;
    /** Number of reflected tags not matched to a documented Blueprint field. */
    uint32_t unknown_field_count;
    /** Number of reflected tag values retained opaque as unsupported. */
    uint32_t opaque_value_count;
    /** Number of decoded Groups entries exposed by the variant group accessors. */
    uint32_t group_count;
    /** Stored TargetSkeleton package index when has_target_skeleton is nonzero. */
    int32_t target_skeleton_ref;
    /** Nonzero when TargetSkeleton was present and decoded. */
    uint8_t has_target_skeleton;
    /** Nonzero when bIsTemplate was present. */
    uint8_t has_is_template;
    /** Decoded bIsTemplate boolean when present. */
    uint8_t is_template;
    /** Nonzero when bUseMultiThreadedAnimationUpdate was present. */
    uint8_t has_multithreaded_update;
    /** Decoded bUseMultiThreadedAnimationUpdate boolean when present. */
    uint8_t multithreaded_update;
    /** Nonzero when bWarnAboutBlueprintUsage was present. */
    uint8_t has_warn_about_usage;
    /** Decoded bWarnAboutBlueprintUsage boolean when present. */
    uint8_t warn_about_usage;
    /** Nonzero when bEnableLinkedAnimLayerInstanceSharing was present. */
    uint8_t has_linked_anim_layer_instance_sharing;
    /** Decoded bEnableLinkedAnimLayerInstanceSharing boolean when present. */
    uint8_t linked_anim_layer_instance_sharing;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_animation_blueprint_info;

/**
 * Reads typed animation Blueprint fields from an already decoded object.
 *
 * TargetSkeleton, Groups count, and the documented animation Boolean flags are
 * extracted from animation Blueprint and animation generated-class snapshots.
 * Other Blueprint-family objects succeed with variant NONE and absent fields.
 * Outputs remain unchanged on failure; error may be NULL.
 *
 * @param object Decoded Blueprint-family object.
 * @param out_info Non-NULL destination summary.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/internal error.
 */
UASSET_API uasset_status
uasset_animation_blueprint_get_info(const uasset_blueprint_object* object,
                                    uasset_animation_blueprint_info* out_info, uasset_error* error);

/**
 * Decodes one export and returns its typed animation Blueprint summary.
 *
 * Equivalent to uasset_blueprint_decode_object followed by
 * uasset_animation_blueprint_get_info for the decoded snapshot. Unspecified tags
 * remain opaque inside the decode operation and are not dropped; callers that
 * need raw tags can use uasset_blueprint_decode_object directly.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param format Blueprint format snapshot passed to the decoder.
 * @param context Optional caller-supplied native-tail gate context.
 * @param out_info Non-NULL destination summary; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument error.
 */
UASSET_API uasset_status uasset_animation_blueprint_read(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format,
    const uasset_blueprint_object_context* context, uasset_animation_blueprint_info* out_info,
    uasset_error* error);

/**
 * Package-aware variant of uasset_animation_blueprint_read.
 *
 * format_or_null behaves like the explicit format when non-NULL. When NULL the
 * format is derived from the package through uasset_package_blueprint_format;
 * unresolved required streams return UASSET_ERROR_SCHEMA_UNRESOLVED naming the
 * missing stream rather than a guessed value. On failure *out_info is
 * unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_animation_blueprint_read_auto(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    const uasset_blueprint_object_context* context, uasset_animation_blueprint_info* out_info,
    uasset_error* error);

/**
 * Resolves the TargetSkeleton reference for an animation Blueprint object.
 *
 * For animation variants, returns the stored package index and resolves it to
 * its canonical path through the package reference resolver. Absent fields or
 * null references return present=0/1, ref=0, and an empty path as appropriate.
 * Non-animation objects return present=0. Outputs remain unchanged on failure.
 *
 * @param package Package supplying the reference resolver.
 * @param object Decoded Blueprint-family object.
 * @param out_present Receives 1 when TargetSkeleton was present.
 * @param out_ref Receives the stored package index (0 when absent/null).
 * @param out_path Receives an owned canonical path; release with
 *        uasset_string_release. Empty fields leave data NULL and length 0.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/reference-resolution error.
 */
UASSET_API uasset_status uasset_animation_blueprint_get_target_skeleton(
    const uasset_package* package, const uasset_blueprint_object* object, uint8_t* out_present,
    int32_t* out_ref, uasset_string* out_path, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_ANIMATION_BLUEPRINT_H */
