// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/property/property_stream_write.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Graph object kind decoded by uasset_blueprint_decode_graph. */
typedef enum uasset_blueprint_graph_kind {
    /** Unsupported class path. */
    UASSET_BLUEPRINT_GRAPH_UNKNOWN = 0,
    /** UEdGraph export with reflected graph fields. */
    UASSET_BLUEPRINT_GRAPH_ED_GRAPH = 1,
    /** UEdGraphNode export with reflected node fields. */
    UASSET_BLUEPRINT_GRAPH_ED_GRAPH_NODE = 2
} uasset_blueprint_graph_kind;

/** Opaque decoded UEdGraph/UEdGraphNode reflected snapshot. */
typedef struct uasset_blueprint_graph uasset_blueprint_graph;

/** Summary of a decoded UEdGraph or UEdGraphNode export. */
typedef struct uasset_blueprint_graph_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_kind. */
    uint32_t kind;
    /** Export table index. */
    uint32_t export_index;
    /** Number of non-terminating reflected tags. */
    uint32_t tag_count;
    /** Number of tags with no matched graph/node field identity. */
    uint32_t unknown_field_count;
    /** Number of tags with opaque unsupported generic values. */
    uint32_t opaque_value_count;
    /** Number of decoded UEdGraph Nodes array reference entries. */
    uint32_t node_ref_count;
    /** Number of decoded UEdGraph SubGraphs reference entries. */
    uint32_t subgraph_ref_count;
    /** Tagged stream offset relative to the export payload. */
    uint64_t stream_offset;
    /** Tagged stream length including the None terminator. */
    uint64_t stream_length;
    /** Offset after the lazy GUID marker (or CDO tagged stream). */
    uint64_t native_tail_offset;
    /** Export payload offset after the decoded frame. */
    uint64_t trailing_offset;
    /** Number of trailing native bytes after the decoded frame. */
    uint64_t trailing_size;
    /** Lazy-object GUID words in native word order. */
    uint32_t lazy_guid_words[4];
    /** Stored Schema object reference. */
    int32_t schema_ref;
    /** Stored NodePosX value. */
    int32_t node_pos_x;
    /** Stored NodePosY value. */
    int32_t node_pos_y;
    /** Stored NodeWidth value. */
    int32_t node_width;
    /** Stored NodeHeight value. */
    int32_t node_height;
    /** Stored ErrorType value. */
    int32_t error_type;
    /** Stored GraphGuid bytes. */
    uint8_t graph_guid[16];
    /** Stored InterfaceGuid bytes. */
    uint8_t interface_guid[16];
    /** Stored NodeGuid bytes. */
    uint8_t node_guid[16];
    /** Stored AdvancedPinDisplay byte. */
    uint8_t advanced_pin_display;
    /** Stored EnabledState byte. */
    uint8_t enabled_state;
    /** Nonzero when Schema was present. */
    uint8_t has_schema;
    /** Nonzero when bEditable was present. */
    uint8_t has_editable;
    /** Stored bEditable value. */
    uint8_t editable;
    /** Nonzero when bAllowDeletion was present. */
    uint8_t has_allow_deletion;
    /** Stored bAllowDeletion value. */
    uint8_t allow_deletion;
    /** Nonzero when bAllowRenaming was present. */
    uint8_t has_allow_renaming;
    /** Stored bAllowRenaming value. */
    uint8_t allow_renaming;
    /** Nonzero when GraphGuid was present. */
    uint8_t has_graph_guid;
    /** Nonzero when InterfaceGuid was present. */
    uint8_t has_interface_guid;
    /** Nonzero when NodePosX was present. */
    uint8_t has_node_pos_x;
    /** Nonzero when NodePosY was present. */
    uint8_t has_node_pos_y;
    /** Nonzero when NodeWidth was present. */
    uint8_t has_node_width;
    /** Nonzero when NodeHeight was present. */
    uint8_t has_node_height;
    /** Nonzero when AdvancedPinDisplay was present. */
    uint8_t has_advanced_pin_display;
    /** Nonzero when EnabledState was present. */
    uint8_t has_enabled_state;
    /** Nonzero when ErrorType was present. */
    uint8_t has_error_type;
    /** Nonzero when NodeGuid was present. */
    uint8_t has_node_guid;
    /** Nonzero when the lazy GUID marker was present (non-CDO). */
    uint8_t has_lazy_guid_marker;
    /** Nonzero when the lazy GUID annotation carried a GUID. */
    uint8_t has_lazy_guid;
    /** Nonzero when this export is a class default object body. */
    uint8_t is_class_default_object;
    /** Nonzero when trailing native bytes exist after the decoded frame. */
    uint8_t has_trailing_bytes;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_blueprint_graph_info;

/**
 * Decodes one UEdGraph or UEdGraphNode reflected payload.
 *
 * Uses the same authoritative object frame discovery as Blueprint exports and
 * matches reflected tags by name/PropertyGuid/type tree/ArrayIndex. Native
 * Pins are not searched heuristically here; use the explicit/auto pin decoder
 * APIs. On failure *out is unchanged.
 */
UASSET_API uasset_status uasset_blueprint_decode_graph(uasset_package* package,
                                                       uint32_t export_index,
                                                       const uasset_blueprint_format* format,
                                                       uasset_blueprint_graph** out,
                                                       uasset_error* error);

/**
 * Package-aware variant of uasset_blueprint_decode_graph.
 *
 * format_or_null behaves like the explicit format when non-NULL. When NULL the
 * format is derived from the package through uasset_package_blueprint_format;
 * unresolved required streams (for example FFrameworkObjectVersion) return
 * UASSET_ERROR_SCHEMA_UNRESOLVED naming the missing stream rather than a
 * guessed value. On failure *out is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_decode_graph_auto(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_graph** out, uasset_error* error);

/** Copies graph summary fields. */
UASSET_API uasset_status uasset_blueprint_graph_get_info(const uasset_blueprint_graph* graph,
                                                         uasset_blueprint_graph_info* out,
                                                         uasset_error* error);

/** Copies the resolved export class path. */
UASSET_API uasset_status uasset_blueprint_graph_get_class_path(const uasset_blueprint_graph* graph,
                                                               uasset_string* out,
                                                               uasset_error* error);

/** Returns the number of reflected tags. */
UASSET_API uint32_t uasset_blueprint_graph_tag_count(const uasset_blueprint_graph* graph);

/** Copies metadata for one tag. Release with uasset_blueprint_tag_info_release. */
UASSET_API uasset_status uasset_blueprint_graph_get_tag(const uasset_blueprint_graph* graph,
                                                        uint32_t index,
                                                        uasset_blueprint_tag_info* out,
                                                        uasset_error* error);

/** Borrows exact raw tag bytes. */
UASSET_API uasset_status uasset_blueprint_graph_get_tag_raw(const uasset_blueprint_graph* graph,
                                                            uint32_t index,
                                                            const uint8_t** out_data,
                                                            size_t* out_size, uasset_error* error);

/** Borrows trailing native bytes after the decoded frame. */
UASSET_API uasset_status uasset_blueprint_graph_get_trailing_bytes(
    const uasset_blueprint_graph* graph, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Number of entries in a reflected reference array (Nodes/SubGraphs/...). */
UASSET_API uasset_status uasset_blueprint_graph_ref_array_count(const uasset_blueprint_graph* graph,
                                                                uint32_t field_id,
                                                                uint32_t* out_count,
                                                                uasset_error* error);

/** Copies one reference array entry. */
UASSET_API uasset_status uasset_blueprint_graph_ref_array_get(const uasset_blueprint_graph* graph,
                                                              uint32_t field_id, uint32_t index,
                                                              int32_t* out_ref,
                                                              uasset_error* error);

/** Copies one scalar string field (NodeComment/ErrorMsg). */
UASSET_API uasset_status uasset_blueprint_graph_get_string(const uasset_blueprint_graph* graph,
                                                           uint32_t field_id, uasset_string* out,
                                                           uasset_error* error);

/** Borrows exact raw stream bytes of the export frame. */
UASSET_API uasset_status uasset_blueprint_graph_get_raw_stream(const uasset_blueprint_graph* graph,
                                                               const uint8_t** out_data,
                                                               size_t* out_size,
                                                               uasset_error* error);

/** Releases a graph snapshot. NULL is accepted. */
UASSET_API void uasset_blueprint_graph_release(uasset_blueprint_graph* graph);

/**
 * Discovers and decodes the native owning-node Pins array automatically.
 *
 * Automatic discovery requires a proven UEdGraphNode-family export class
 * (exact UEdGraphNode, local ancestry-resolved derived node classes, or
 * documented native K2Node_/EdGraphNode_ subclasses), authoritative UE5
 * script offsets, a non-CDO body, a satisfied EdGraphPinOptimized gate, a valid
 * object frame and lazy GUID marker, and native bytes beginning with the
 * owning-node Pins array. The same rules as uasset_blueprint_decode_node_native
 * apply: exact UEdGraphNode and documented native payload classes require full
 * payload consumption with no trailing bytes; undocumented derived classes
 * preserve unknown trailing bytes as an opaque class tail; documented
 * class-specific payloads (EditablePinBase/CastPatchToType FUserPinInfo arrays,
 * DynamicCast current enum-byte PureState) are parsed and validated through the
 * same class-payload rules. Unrelated classes and proven-incompatible derived
 * classes return UASSET_ERROR_UNSUPPORTED_OPERATION; old pre-optimized layouts
 * return UASSET_ERROR_UNSUPPORTED_OPERATION; malformed payload, gate, CDO and
 * trailing checks fail as malformed. No offset scan or heuristic retry is
 * performed. out_pins_offset receives the export-payload-relative pins start,
 * and on failure outputs remain unchanged.
 */
UASSET_API uasset_status uasset_blueprint_decode_node_pins_auto(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format,
    uasset_blueprint_pin_list** out, uint64_t* out_pins_offset, uasset_error* error);

/**
 * Package-aware variant of uasset_blueprint_decode_node_pins_auto.
 *
 * Kept with the existing _auto_package name to avoid ambiguity with the
 * explicit-format discovery API whose name already ends in _auto.
 * format_or_null behaves like the explicit format when non-NULL. When NULL the
 * format is derived from the package through uasset_package_blueprint_format;
 * unresolved required streams return UASSET_ERROR_SCHEMA_UNRESOLVED naming the
 * missing stream rather than a guessed value. Class family, payload,
 * CDO/gate/unrelated-class and trailing rules match
 * uasset_blueprint_decode_node_pins_auto. On failure *out and out_pins_offset
 * are unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_decode_node_pins_auto_package(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_pin_list** out, uint64_t* out_pins_offset, uasset_error* error);

/** One reflected graph/node field assignment. */
typedef struct uasset_blueprint_field_value {
    /** uasset_blueprint_field_id of the target reflected field. */
    uint32_t field_id;
    /** Complete property tag descriptor for this field. */
    const uasset_property_tag_desc* tag;
    /** Bare value bytes; may be NULL only when value_size is zero. */
    const uint8_t* value;
    /** Byte length of value. */
    size_t value_size;
} uasset_blueprint_field_value;

/**
 * Composes a reflected UEdGraph/UEdGraphNode export payload from ordered
 * reflected fields.
 *
 * fields are encoded in caller-supplied order through the property stream
 * writer, preserving unknown/unrelated tags (field_id
 * UASSET_BLUEPRINT_FIELD_UNKNOWN) and their PropertyGuid/ArrayIndex. Duplicate
 * known field ids and missing tags are rejected. Prefix/tail native bytes are
 * preserved verbatim. marker_guid_words may be NULL for a marker without GUID;
 * when non-NULL it must be nonzero. include_marker must be 0 or 1. The graph
 * and node current 5.9 reflected layouts have no mandatory native fields;
 * callers supply Pins/unknown native blocks through tail. Outputs remain
 * unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_encode_graph_payload(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_field_value* fields, size_t field_count, const uint8_t* prefix,
    size_t prefix_size, const uint8_t* tail, size_t tail_size, uint8_t include_marker,
    const uint32_t* marker_guid_words, uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Rebuilds one graph/node export payload from prefix, preencoded script,
 * optional native Pins block and tail bytes. All byte regions are preserved
 * verbatim; marker follows package byte order. Outputs remain unchanged on
 * failure. error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_rebuild_graph_payload(
    const uasset_package* package, uint8_t include_marker, const uint32_t* marker_guid_words,
    const uint8_t* prefix, size_t prefix_size, const uint8_t* script, size_t script_size,
    const uint8_t* pins_codec, size_t pins_size, const uint8_t* tail, size_t tail_size,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** One pin identity (owning node package index and pin GUID). */
typedef struct uasset_blueprint_pin_identity {
    /** Pin GUID in little-endian bytes per word. */
    uint8_t pin_id[16];
    /** Owning-node package index. */
    int32_t owning_node;
} uasset_blueprint_pin_identity;

/** One caller-supplied pin identity remap entry. */
typedef struct uasset_blueprint_link_identity {
    /** Existing pin GUID in little-endian bytes per word. */
    uint8_t old_pin_id[16];
    /** Existing owning-node package index. */
    int32_t old_owning_node;
    /** Replacement pin GUID; must be nonzero. */
    uint8_t new_pin_id[16];
    /** Replacement owning-node package index. */
    int32_t new_owning_node;
} uasset_blueprint_link_identity;

/** One caller-supplied pin link addition. */
typedef struct uasset_blueprint_link_update {
    /** Source pin GUID (post-remap identity). */
    uint8_t from_pin_id[16];
    /** Source owning-node package index (post-remap). */
    int32_t from_owning_node;
    /** Target pin GUID (post-remap identity). */
    uint8_t to_pin_id[16];
    /** Target owning-node package index (post-remap). */
    int32_t to_owning_node;
} uasset_blueprint_link_update;

/**
 * Applies pin link additions and GUID/owner remapping to an owning-node Pins
 * array.
 *
 * graph_pins optionally supplies the complete pre-remap graph pin identity
 * set; when NULL/zero the pins in pins_bytes are the universe. identity_map
 * entries pair one stored graph pin identity with a nonzero replacement;
 * header, body and stored references are remapped. updates append a target
 * reference to the source pin's LinkedTo array; source must be a pin in
 * pins_bytes and target must exist in the post-remap graph pin set. When the
 * target pin is also in pins_bytes, its mirrored LinkedTo reference is added
 * automatically.
 * Duplicate remap sources/targets, zero GUIDs, dangling endpoints, duplicate
 * links and invalid header/body identity pairs are rejected atomically.
 * Untouched pins and fields are re-encoded from decoded values using the
 * format gates; no GUIDs are generated. Outputs remain unchanged on failure.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_blueprint_pin_array_edit_links(
    const uasset_package* package, const uasset_blueprint_format* format, const uint8_t* pins_bytes,
    size_t pins_size, const uasset_blueprint_pin_identity* graph_pins, size_t graph_pin_count,
    const uasset_blueprint_link_update* updates, size_t update_count,
    const uasset_blueprint_link_identity* identity_map, size_t identity_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H */
