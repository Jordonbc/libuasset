#ifndef LIBUASSET_ADVANCED_PACKAGE_TOP_LEVEL_PATH_H
#define LIBUASSET_ADVANCED_PACKAGE_TOP_LEVEL_PATH_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum uasset_top_level_path_member {
    UASSET_TOP_LEVEL_PATH_PACKAGE_NAME = 1,
    UASSET_TOP_LEVEL_PATH_ASSET_NAME = 2
} uasset_top_level_path_member;

/** Stored tagged FTopLevelAssetPath members, not a synthesized display path.
 * Check the presence bits before using a member. An omitted or skipped
 * member is absent, which is distinct from a present FName of None. */
typedef struct uasset_top_level_path_value {
    uint32_t present; /**< Bitwise union of uasset_top_level_path_member values. */
    uasset_name_ref package_name;
    uasset_name_ref asset_name;
} uasset_top_level_path_value;

/** Read one stock CoreUObject TopLevelAssetPath property by ordinal in an
 * exactly bounded modern stream (UE5 >= 1012). Matches named PackageName
 * and AssetName children regardless of order. Both must be plain NameProperty
 * tags when present; duplicate, malformed or unsupported tag semantics are
 * rejected. Unknown well-framed children are not interpreted.
 *
 * No guessed defaults, legacy/native flattened encoding, or dependencies
 * are applied. The package and its payload are unchanged. On failure out
 * is untouched. error may be NULL. */
UASSET_API uasset_status uasset_package_get_top_level_asset_path_property(uasset_package* package,
                                                              const uasset_tagged_stream_range* outer,
                                                              uint32_t ordinal,
                                                              uasset_top_level_path_value* out,
                                                              uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
