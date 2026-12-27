// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_DECODE_CONTEXT_H
#define LIBUASSET_ADVANCED_PACKAGE_DECODE_CONTEXT_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Package-derived version snapshot for wire decoding.
 *
 * Fields are filled from the package summary file versions, byte order,
 * package flags and authoritative custom-version GUID keys. Each custom
 * version stream carries a has_* presence flag: an absent stream leaves its
 * value at zero and its has_* flag at zero. All has_* flags are booleans (0 or
 * 1) and are validated as such by consumers.
 *
 * has_file_version_ue4 and has_file_version_ue5 mirror serialized presence in
 * the package summary: UE4 FileVersion is always serialized for supported
 * summaries, UE5 is serialized only when the summary records the UE5 field
 * (ue5_field_present).
 *
 * Only custom-version GUID keys whose words are enumerated by the
 * clean-room specifications are resolved from a package:
 * FBlueprintsObjectVersion, FReleaseObjectVersion, FEditorObjectVersion,
 * FCoreObjectVersion, FFortniteMainBranchObjectVersion,
 * FFortniteReleaseBranchCustomObjectVersion and WorldSettingVer.
 * The FFrameworkObjectVersion, FUE5MainStreamObjectVersion,
 * FUE5ReleaseStreamObjectVersion, FFortniteSeasonBranchObjectVersion and
 * FUE5SpecialProjectStreamObjectVersion GUID keys are not enumerated by the
 * specifications, so this resolver never guesses them: those streams stay
 * absent (has_* == 0) and uasset_decode_context_find_missing reports them
 * missing. Callers that need Blueprint wire decoding must supply those
 * streams explicitly through uasset_blueprint_format or explicit-format
 * decoder entry points.
 *
 * has_editor_only_data is derived from the package flags: 1 when the package
 * is not marked PKG_FilterEditorOnly, 0 when it is. Loaded packages reject the
 * filtered flag, so it is 1 for every supported loaded package and 0 only for
 * a programmatic package whose summary carries the filtered flag.
 */
typedef struct uasset_decode_context {
    /** Size of this structure in bytes, set by the resolver. */
    uint32_t struct_size;
    /** Byte-swapped (big-endian) flag; 0 or 1. */
    uint8_t swapped;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** UE4 object version (FileVersionUE4). */
    int32_t file_version_ue4;
    /** UE5 object version (FileVersionUE5). */
    int32_t file_version_ue5;
    /** FBlueprintsObjectVersion value (authoritative GUID key). */
    int32_t blueprints_object_version;
    /** FFrameworkObjectVersion value (GUID not enumerated; never resolved). */
    int32_t framework_object_version;
    /** FReleaseObjectVersion value (authoritative GUID key). */
    int32_t release_object_version;
    /** FUE5MainStreamObjectVersion value (GUID not enumerated; never resolved). */
    int32_t ue5_main_stream_version;
    /** FUE5ReleaseStreamObjectVersion value (GUID not enumerated; never resolved). */
    int32_t ue5_release_stream_version;
    /** FFortniteMainBranchObjectVersion value (authoritative GUID key). */
    int32_t fortnite_main_branch_version;
    /** FFortniteReleaseBranchCustomObjectVersion value (authoritative GUID key). */
    int32_t fortnite_release_branch_version;
    /** FFortniteSeasonBranchObjectVersion value (GUID not enumerated; never resolved). */
    int32_t fortnite_season_branch_version;
    /** FUE5SpecialProjectStreamObjectVersion value (GUID not enumerated; never resolved). */
    int32_t ue5_special_project_version;
    /** FCoreObjectVersion value (authoritative GUID key). */
    int32_t core_object_version;
    /** FEditorObjectVersion value (authoritative GUID key). */
    int32_t editor_object_version;
    /** WorldSettingVer value (authoritative GUID key). */
    int32_t world_setting_version;
    /** Presence flag (0 or 1); 1 when file_version_ue4 is serialized in the summary. */
    uint8_t has_file_version_ue4;
    /** Presence flag (0 or 1); 1 when the summary serialized FileVersionUE5. */
    uint8_t has_file_version_ue5;
    /** Presence flag (0 or 1); nonzero when blueprints_object_version is populated. */
    uint8_t has_blueprints_object_version;
    /** Presence flag (0 or 1); nonzero when framework_object_version is populated. */
    uint8_t has_framework_object_version;
    /** Presence flag (0 or 1); nonzero when release_object_version is populated. */
    uint8_t has_release_object_version;
    /** Presence flag (0 or 1); nonzero when ue5_main_stream_version is populated. */
    uint8_t has_ue5_main_stream_version;
    /** Presence flag (0 or 1); nonzero when ue5_release_stream_version is populated. */
    uint8_t has_ue5_release_stream_version;
    /** Presence flag (0 or 1); nonzero when fortnite_main_branch_version is populated. */
    uint8_t has_fortnite_main_branch_version;
    /** Presence flag (0 or 1); nonzero when fortnite_release_branch_version is populated. */
    uint8_t has_fortnite_release_branch_version;
    /** Presence flag (0 or 1); nonzero when fortnite_season_branch_version is populated. */
    uint8_t has_fortnite_season_branch_version;
    /** Presence flag (0 or 1); nonzero when ue5_special_project_version is populated. */
    uint8_t has_ue5_special_project_version;
    /** Presence flag (0 or 1); nonzero when core_object_version is populated. */
    uint8_t has_core_object_version;
    /** Presence flag (0 or 1); nonzero when editor_object_version is populated. */
    uint8_t has_editor_object_version;
    /** Presence flag (0 or 1); nonzero when world_setting_version is populated. */
    uint8_t has_world_setting_version;
    /** Presence flag (0 or 1); 1 when editor-only data is present (derived from package flags). */
    uint8_t has_editor_only_data;
    /** Reserved padding; zero. */
    uint8_t reserved2[3];
} uasset_decode_context;

/**
 * First missing stream in a uasset_decode_context.
 *
 * Enumeration order is the fixed missing-detection order:
 * FILE_VERSION_UE4, BLUEPRINTS_OBJECT_VERSION, FRAMEWORK_OBJECT_VERSION,
 * RELEASE_OBJECT_VERSION, UE5_MAIN_STREAM_VERSION, UE5_RELEASE_STREAM_VERSION,
 * FORTNITE_MAIN_BRANCH_VERSION, FORTNITE_RELEASE_BRANCH_VERSION,
 * FORTNITE_SEASON_BRANCH_VERSION, UE5_SPECIAL_PROJECT_VERSION,
 * CORE_OBJECT_VERSION, EDITOR_OBJECT_VERSION, WORLD_SETTING_VERSION.
 */
typedef enum uasset_decode_context_missing {
    /** No stream in the checked order is missing. */
    UASSET_DECODE_CONTEXT_MISSING_NONE = 0,
    /** file_version_ue4 is absent. */
    UASSET_DECODE_CONTEXT_MISSING_FILE_VERSION_UE4,
    /** blueprints_object_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_BLUEPRINTS_OBJECT_VERSION,
    /** framework_object_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_FRAMEWORK_OBJECT_VERSION,
    /** release_object_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_RELEASE_OBJECT_VERSION,
    /** ue5_main_stream_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_UE5_MAIN_STREAM_VERSION,
    /** ue5_release_stream_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_UE5_RELEASE_STREAM_VERSION,
    /** fortnite_main_branch_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_FORTNITE_MAIN_BRANCH_VERSION,
    /** fortnite_release_branch_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_FORTNITE_RELEASE_BRANCH_VERSION,
    /** fortnite_season_branch_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_FORTNITE_SEASON_BRANCH_VERSION,
    /** ue5_special_project_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_UE5_SPECIAL_PROJECT_VERSION,
    /** core_object_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_CORE_OBJECT_VERSION,
    /** editor_object_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_EDITOR_OBJECT_VERSION,
    /** world_setting_version is absent. */
    UASSET_DECODE_CONTEXT_MISSING_WORLD_SETTING_VERSION
} uasset_decode_context_missing;

/**
 * Resolves a decode context from a package.
 *
 * Fills every resolvable field of out from the package summary and sets
 * struct_size. out_complete receives 1 only when every stream in the missing
 * enumeration order is present; because the FFrameworkObjectVersion,
 * FUE5MainStreamObjectVersion and FUE5ReleaseStreamObjectVersion GUID keys are
 * not enumerated by the specifications, a package-resolved context is
 * incomplete for Blueprint wire decoding and out_complete is 0 unless the
 * caller subsequently supplies those streams. Outputs remain unchanged on
 * failure; error may be NULL. This function does not allocate.
 *
 * @param package Non-NULL package handle.
 * @param out Non-NULL destination context.
 * @param out_complete Non-NULL completeness flag output.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for NULL arguments.
 */
UASSET_API uasset_status uasset_package_resolve_decode_context(const uasset_package* package,
                                                               uasset_decode_context* out,
                                                               uint8_t* out_complete,
                                                               uasset_error* error);

/**
 * Reports the first missing stream in a decode context.
 *
 * Validates context->struct_size (0 is accepted and treated as the current
 * layout; a nonzero size smaller than sizeof(uasset_decode_context) is
 * rejected) and requires every has_* flag to be 0 or 1. Streams are checked in
 * uasset_decode_context_missing enumeration order; out_first_missing receives
 * UASSET_DECODE_CONTEXT_MISSING_NONE when every stream is present. Outputs
 * remain unchanged on failure; error may be NULL. This function does not
 * allocate.
 *
 * @param context Non-NULL decode context.
 * @param out_first_missing Non-NULL missing-stream output.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments, an
 * undersized struct_size or a non-boolean has_* flag.
 */
UASSET_API uasset_status uasset_decode_context_find_missing(const uasset_decode_context* context,
                                                            uint32_t* out_first_missing,
                                                            uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_DECODE_CONTEXT_H */
