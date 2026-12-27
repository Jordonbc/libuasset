// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_UMG_H
#define LIBUASSET_ADVANCED_ASSETS_UMG_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Supported UMG export classes that may carry a tagged WidgetTree reference. */
typedef enum uasset_umg_widget_holder_kind {
    UASSET_UMG_WIDGET_HOLDER_UNKNOWN = 0,
    /** /Script/UMG.WidgetBlueprint */
    UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT = 1,
    /** /Script/UMG.WidgetBlueprintGeneratedClass */
    UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT_GENERATED_CLASS = 2,
    /** /Script/UMG.UserWidget */
    UASSET_UMG_WIDGET_HOLDER_USER_WIDGET = 3
} uasset_umg_widget_holder_kind;

/**
 * Decoded WidgetTree object reference from a supported UMG widget holder.
 *
 * WidgetTree is a tagged ObjectProperty reference/subobject; no default or
 * class-template resolution is inferred. The raw package index is validated
 * against the package tables and returned unchanged. For UUserWidget the
 * runtime WidgetTree may be transient or duplicated from the class template;
 * this reader reports only the stored property if present.
 */
typedef struct uasset_umg_widget_tree_ref_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_umg_widget_holder_kind value for the inspected export. */
    uint32_t holder_kind;
    /** Stored WidgetTree package index when has_widget_tree is nonzero. */
    int32_t widget_tree_ref;
    /** Nonzero when WidgetTree was present and decoded. */
    uint8_t has_widget_tree;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_umg_widget_tree_ref_info;

/**
 * Reads the tagged WidgetTree object reference from one UMG holder export.
 *
 * Accepts WidgetBlueprint, WidgetBlueprintGeneratedClass and UserWidget
 * exports. A missing or skipped WidgetTree succeeds with has_widget_tree zero.
 * Present ObjectProperty values must be ordinary hard object references with
 * a valid package-table index. Other property types, duplicate/array-indexed
 * fields and malformed values fail. Outputs are unchanged on failure; error
 * may be NULL. No legacy post-load fixup or animation duplication state is
 * applied.
 */
UASSET_API uasset_status uasset_package_decode_umg_widget_tree_ref(
    const uasset_package* package, uint32_t export_index, uasset_umg_widget_tree_ref_info* out,
    uasset_error* error);

/** Fixed decoded metadata for a UWidgetTree export. */
typedef struct uasset_umg_widget_tree_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded AllWidgets object references. */
    uint32_t all_widgets_count;
    /** Stored RootWidget package index when has_root_widget is nonzero. */
    int32_t root_widget_ref;
    /** Nonzero when RootWidget was present and decoded. */
    uint8_t has_root_widget;
    /** Nonzero when AllWidgets was present and decoded (even when empty). */
    uint8_t has_all_widgets;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_umg_widget_tree_info;

/** Opaque decoded UWidgetTree RootWidget/AllWidgets references. */
typedef struct uasset_umg_widget_tree uasset_umg_widget_tree;

/**
 * Decodes tagged RootWidget and AllWidgets references from a UWidgetTree export.
 *
 * RootWidget is read only as an ordinary hard ObjectProperty reference;
 * AllWidgets is read only as an ArrayProperty of ordinary hard object
 * references in stored order. Missing or skipped fields succeed with the
 * corresponding presence bit zero. Duplicate/array-indexed field names,
 * mismatched property kinds, invalid package-table indices and malformed
 * values fail. Outputs are unchanged on failure; release success with
 * uasset_umg_widget_tree_release. No instanced widget graph traversal, slot
 * layout, class-template duplication or legacy fixup is inferred.
 */
UASSET_API uasset_status uasset_package_decode_umg_widget_tree(const uasset_package* package,
                                                               uint32_t export_index,
                                                               uasset_umg_widget_tree** out,
                                                               uasset_error* error);

/** Copies fixed widget-tree metadata and counts. */
UASSET_API uasset_status uasset_umg_widget_tree_get_info(const uasset_umg_widget_tree* tree,
                                                         uasset_umg_widget_tree_info* out,
                                                         uasset_error* error);

/** Copies one AllWidgets package index. Out unchanged on error. */
UASSET_API uasset_status uasset_umg_widget_tree_get_all_widget(const uasset_umg_widget_tree* tree,
                                                               uint32_t index, int32_t* out_ref,
                                                               uasset_error* error);

/** Releases a decoded widget-tree handle. NULL is accepted. */
UASSET_API void uasset_umg_widget_tree_release(uasset_umg_widget_tree* tree);

#ifdef __cplusplus
}
#endif
#endif
