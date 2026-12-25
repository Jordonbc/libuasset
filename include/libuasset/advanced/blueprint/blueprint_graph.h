#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Graph object kind decoded by lu_blueprint_decode_graph. */
typedef enum lu_blueprint_graph_kind {
    /** Unsupported class path. */
    LU_BLUEPRINT_GRAPH_UNKNOWN = 0,
    /** UEdGraph export with reflected graph fields. */
    LU_BLUEPRINT_GRAPH_ED_GRAPH = 1,
    /** UEdGraphNode export with reflected node fields. */
    LU_BLUEPRINT_GRAPH_ED_GRAPH_NODE = 2
} lu_blueprint_graph_kind;

/** Opaque decoded UEdGraph/UEdGraphNode reflected snapshot. */
typedef struct lu_blueprint_graph lu_blueprint_graph;

/** Summary of a decoded UEdGraph or UEdGraphNode export. */
typedef struct lu_blueprint_graph_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_blueprint_graph_kind. */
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
} lu_blueprint_graph_info;

/**
 * Decodes one UEdGraph or UEdGraphNode reflected payload.
 *
 * Uses the same authoritative object frame discovery as Blueprint exports and
 * matches reflected tags by name/PropertyGuid/type tree/ArrayIndex. Native
 * Pins are not searched heuristically here; use the explicit/auto pin decoder
 * APIs. On failure *out is unchanged.
 */
LU_API lu_status lu_blueprint_decode_graph(lu_package* package, uint32_t export_index,
                                           const lu_blueprint_format* format,
                                           lu_blueprint_graph** out, lu_error* error);

/** Copies graph summary fields. */
LU_API lu_status lu_blueprint_graph_get_info(const lu_blueprint_graph* graph,
                                             lu_blueprint_graph_info* out, lu_error* error);

/** Copies the resolved export class path. */
LU_API lu_status lu_blueprint_graph_get_class_path(const lu_blueprint_graph* graph, lu_string* out,
                                                   lu_error* error);

/** Returns the number of reflected tags. */
LU_API uint32_t lu_blueprint_graph_tag_count(const lu_blueprint_graph* graph);

/** Copies metadata for one tag. Release with lu_blueprint_tag_info_release. */
LU_API lu_status lu_blueprint_graph_get_tag(const lu_blueprint_graph* graph, uint32_t index,
                                            lu_blueprint_tag_info* out, lu_error* error);

/** Borrows exact raw tag bytes. */
LU_API lu_status lu_blueprint_graph_get_tag_raw(const lu_blueprint_graph* graph, uint32_t index,
                                                const uint8_t** out_data, size_t* out_size,
                                                lu_error* error);

/** Borrows trailing native bytes after the decoded frame. */
LU_API lu_status lu_blueprint_graph_get_trailing_bytes(const lu_blueprint_graph* graph,
                                                       const uint8_t** out_data, size_t* out_size,
                                                       lu_error* error);

/** Number of entries in a reflected reference array (Nodes/SubGraphs/...). */
LU_API lu_status lu_blueprint_graph_ref_array_count(const lu_blueprint_graph* graph,
                                                    uint32_t field_id, uint32_t* out_count,
                                                    lu_error* error);

/** Copies one reference array entry. */
LU_API lu_status lu_blueprint_graph_ref_array_get(const lu_blueprint_graph* graph,
                                                  uint32_t field_id, uint32_t index,
                                                  int32_t* out_ref, lu_error* error);

/** Copies one scalar string field (NodeComment/ErrorMsg). */
LU_API lu_status lu_blueprint_graph_get_string(const lu_blueprint_graph* graph, uint32_t field_id,
                                               lu_string* out, lu_error* error);

/** Borrows exact raw stream bytes of the export frame. */
LU_API lu_status lu_blueprint_graph_get_raw_stream(const lu_blueprint_graph* graph,
                                                   const uint8_t** out_data, size_t* out_size,
                                                   lu_error* error);

/** Releases a graph snapshot. NULL is accepted. */
LU_API void lu_blueprint_graph_release(lu_blueprint_graph* graph);

/**
 * Discovers and decodes the native owning-node Pins array automatically.
 *
 * Automatic discovery is only attempted when the export class path is exactly
 * UEdGraphNode, the package has authoritative UE5 script offsets, the export
 * is not a CDO, the EdGraphPinOptimized gate is satisfied, the object frame
 * and lazy GUID marker are valid, and the remaining payload bytes decode as
 * exactly one complete owning-node Pins array ending at the export boundary.
 * No offset scan or heuristic retry is performed. out_pins_offset receives the
 * export-payload-relative pins start. Old pre-optimized layouts return
 * LU_ERROR_UNSUPPORTED_OPERATION; unprovable trailing bytes fail as malformed.
 */
LU_API lu_status lu_blueprint_decode_node_pins_auto(lu_package* package, uint32_t export_index,
                                                    const lu_blueprint_format* format,
                                                    lu_blueprint_pin_list** out,
                                                    uint64_t* out_pins_offset, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_H */
