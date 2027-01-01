// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_SEMANTIC_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_SEMANTIC_H

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Per-node decode state in a semantic graph network snapshot. */
typedef enum uasset_blueprint_node_state {
    /** Exact UEdGraphNode export resolved and decoded with pins. */
    UASSET_BLUEPRINT_NODE_DECODED = 0,
    /** Exact UEdGraphNode export whose native Pins were unavailable (CDO or gate). */
    UASSET_BLUEPRINT_NODE_PINS_UNAVAILABLE = 1,
    /** Node export class is not an exact UEdGraphNode. */
    UASSET_BLUEPRINT_NODE_UNSUPPORTED_CLASS = 2,
    /** Node export failed to decode (malformed payload, frame or owner identity). */
    UASSET_BLUEPRINT_NODE_MALFORMED = 3
} uasset_blueprint_node_state;

/** Overall graph node-reference classification. */
typedef enum uasset_blueprint_graph_semantic_state {
    /** Graph decoded with at least one decodable object reference entry. */
    UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES = 0,
    /** Graph decoded; Nodes tag absent or a valid zero-length reference array. */
    UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY = 1
} uasset_blueprint_graph_semantic_state;

/** Opaque semantic graph network snapshot. */
typedef struct uasset_blueprint_graph_network uasset_blueprint_graph_network;

/** Summary of a decoded semantic graph network snapshot. */
typedef struct uasset_blueprint_graph_network_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_semantic_state. */
    uint32_t state;
    /** Graph export table index. */
    uint32_t graph_export_index;
    /** Total node references from the graph Nodes array. */
    uint32_t node_count;
    /** Nodes resolved and decoded with pins. */
    uint32_t decoded_node_count;
    /** Nodes with unavailable native Pins (CDO, pre-optimized gate). */
    uint32_t pins_unavailable_node_count;
    /** Node references whose export class is unsupported. */
    uint32_t unsupported_node_count;
    /** Node references that failed to decode or resolve. */
    uint32_t malformed_node_count;
    /** Total decoded pins across all nodes. */
    uint32_t pin_count;
    /**
     * Non-null LinkedTo, SubPins, ParentPin and
     * ReferencePassThroughConnection endpoints that did not resolve unambiguously
     * (unresolved or ambiguous duplicate identity).
     */
    uint32_t unresolved_link_count;
    /** Nonzero when the graph carried a decoded Nodes tag. */
    uint8_t has_nodes_property;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_blueprint_graph_network_info;

/** Reflected UEdGraph fields exposed alongside a semantic graph network. */
typedef struct uasset_blueprint_graph_reflected_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored Schema package reference when has_schema is nonzero. */
    int32_t schema_ref;
    /** Number of raw Nodes array references (matches node_count entries). */
    uint32_t node_ref_count;
    /** Number of raw SubGraphs array references. */
    uint32_t subgraph_ref_count;
    /** Nonzero when a decoded Schema object reference was present. */
    uint8_t has_schema;
    /** Nonzero when a decoded bEditable bool was present. */
    uint8_t has_editable;
    /** Stored bEditable value. */
    uint8_t editable;
    /** Nonzero when a decoded bAllowDeletion bool was present. */
    uint8_t has_allow_deletion;
    /** Stored bAllowDeletion value. */
    uint8_t allow_deletion;
    /** Nonzero when a decoded bAllowRenaming bool was present. */
    uint8_t has_allow_renaming;
    /** Stored bAllowRenaming value. */
    uint8_t allow_renaming;
    /** Nonzero when a decoded GraphGuid struct was present. */
    uint8_t has_graph_guid;
    /** Nonzero when a decoded InterfaceGuid struct was present. */
    uint8_t has_interface_guid;
    /** Nonzero when a decoded SubGraphs ObjectProperty reference array was present. */
    uint8_t has_subgraphs_property;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Stored GraphGuid bytes when has_graph_guid is nonzero. */
    uint8_t graph_guid[16];
    /** Stored InterfaceGuid bytes when has_interface_guid is nonzero. */
    uint8_t interface_guid[16];
} uasset_blueprint_graph_reflected_info;

/** One node entry in a semantic graph network. */
typedef struct uasset_blueprint_graph_node_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_node_state. */
    uint32_t state;
    /** Node export table index when the reference resolved to a local export; else zero. */
    uint32_t export_index;
    /** Number of decoded pins on this node. */
    uint32_t pin_count;
    /** Stored NodeGuid bytes when has_node_guid is nonzero. */
    uint8_t node_guid[16];
    /** Nonzero when the node carried a decoded NodeGuid. */
    uint8_t has_node_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_blueprint_graph_node_info;

/**
 * Lean projection of one decoded pin entry in a semantic graph network.
 *
 * This is a separate snapshot structure owned by the caller: its string fields
 * are freshly allocated copies released with uasset_blueprint_graph_pin_info_release,
 * independent of the network lifetime. It projects the fields needed by the
 * semantic network API rather than exposing the full uasset_blueprint_pin.
 */
typedef struct uasset_blueprint_graph_pin_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the PinName was stored as FName. */
    uint8_t pin_name_is_fname;
    /** Nonzero when editor-only PinFriendlyName was present. */
    uint8_t has_friendly_name;
    /** Nonzero when SourceIndex was present. */
    uint8_t has_source_index;
    /** Nonzero when DefaultObject was a nonzero package index. */
    uint8_t has_default_object;
    /** Nonzero when editor-only PersistentGuid was present. */
    uint8_t has_persistent_guid;
    /** Nonzero when editor-only Flags was present. */
    uint8_t has_flags;
    /** Stored EDirection value. */
    uint8_t direction;
    /** Raw OwningNode package index (0 is null). */
    int32_t owning_node;
    /** Stored PinId FGuid bytes. */
    uint8_t pin_id[16];
    /** Owned resolved PinName text. */
    uasset_string pin_name;
    /** Owned PinToolTip text. */
    uasset_string pin_tool_tip;
    /** Owned PinCategory text. */
    uasset_string pin_category;
    /** Owned normalized PinCategory text. */
    uasset_string pin_category_normalized;
    /** Owned PinSubCategory text. */
    uasset_string pin_sub_category;
    /** Container kind: 0=None, 1=Array, 2=Set, 3=Map. */
    uint8_t container_type;
    /** Nonzero when bIsReference was set. */
    uint8_t pin_is_reference;
    /** Nonzero when the wire entry was a null pin pointer; other fields are zero. */
    uint8_t is_null;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Stored SourceIndex when has_source_index is nonzero. */
    int32_t source_index;
    /** Raw PinSubCategoryObject package index. */
    int32_t pin_sub_category_object;
    /** Raw DefaultObject package index. */
    int32_t default_object;
    /** Owned DefaultValue text. */
    uasset_string default_value;
    /** Owned AutogeneratedDefaultValue text. */
    uasset_string autogenerated_default_value;
    /** Number of LinkedTo pin reference entries. */
    uint32_t linked_to_count;
    /** Editor-only PersistentGuid bytes when has_persistent_guid is nonzero. */
    uint8_t persistent_guid[16];
    /** Editor-only Flags bitfield when has_flags is nonzero. */
    uint32_t flags;
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
} uasset_blueprint_graph_pin_info;

/**
 * One pin endpoint (LinkedTo/SubPins/ParentPin/ReferencePassThroughConnection)
 * resolved against the graph network.
 */
typedef struct uasset_blueprint_graph_link_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the wire reference was null; identity fields stay zero. */
    uint8_t is_null;
    /** Nonzero when the target resolved to a decoded (node_index, pin_index). */
    uint8_t resolved;
    /** Nonzero when the identity matched several duplicate pins (ambiguous). */
    uint8_t ambiguous;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Stored OwningNode package index; zero when is_null is nonzero. */
    int32_t owning_node;
    /** Stored PinGuid bytes; zero when is_null is nonzero. */
    uint8_t pin_id[16];
    /** Resolved target graph node index, or UINT32_MAX when unresolved or null. */
    uint32_t node_index;
    /** Resolved target pin index, or UINT32_MAX when unresolved or null. */
    uint32_t pin_index;
} uasset_blueprint_graph_link_info;

/**
 * Decodes a UEdGraph export into a semantic node/pin/link network snapshot.
 *
 * The root export must classify as the proven/documented UEdGraph family
 * (exact UEdGraph or a proven/documented derived graph class); node-shaped or
 * unrelated roots return UASSET_ERROR_UNSUPPORTED_OPERATION. Each Nodes
 * reference must resolve to a local export classified as the proven/documented
 * UEdGraphNode family (exact or derived) and is decoded with node-native Pins
 * discovery (including documented derived class payloads; unresolved/malformed
 * element kinds, non-local references, unsupported classes, CDO bodies and
 * pre-EdGraphPinOptimized gates become explicit per-node states). The Nodes tag
 * must be a decoded ObjectProperty reference array; other shapes return
 * UASSET_ERROR_UNSUPPORTED_OPERATION. Reflected graph fields (Schema,
 * GraphGuid, InterfaceGuid, SubGraphs, bEditable/bAllowDeletion/bAllowRenaming)
 * are exposed through uasset_blueprint_graph_network_get_reflected_info.
 * Each pin's LinkedTo, SubPins, ParentPin and ReferencePassThroughConnection
 * references are resolved to (node_index, pin_index) when the owning node is
 * one of the graph's decoded nodes and the (export-derived owner, pin GUID)
 * identity is unique; ambiguous duplicate or unresolved references count
 * toward unresolved_link_count.
 *
 * format_or_null behaves like the explicit format when non-NULL; when NULL the
 * format is derived from the package through uasset_package_blueprint_format
 * and unresolved required streams return UASSET_ERROR_SCHEMA_UNRESOLVED. An
 * empty Nodes array (or absent Nodes tag) yields state EMPTY; an unsupported
 * root returns an error. On failure *out is unchanged. Release with
 * uasset_blueprint_graph_network_release. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Graph export table index.
 * @param format_or_null Optional explicit Blueprint format.
 * @param out Non-NULL destination handle; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument/format error.
 */
UASSET_API uasset_status uasset_blueprint_decode_graph_network(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_graph_network** out, uasset_error* error);

/** Copies the semantic network summary. */
UASSET_API uasset_status uasset_blueprint_graph_network_get_info(
    const uasset_blueprint_graph_network* network, uasset_blueprint_graph_network_info* out,
    uasset_error* error);

/** Copies one node entry by zero-based graph node index. */
UASSET_API uasset_status uasset_blueprint_graph_network_get_node(
    const uasset_blueprint_graph_network* network, uint32_t node_index,
    uasset_blueprint_graph_node_info* out, uasset_error* error);

/**
 * Copies one pin entry by graph node index and pin index. Owned strings in out
 * must be released with uasset_blueprint_graph_pin_info_release.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_graph_pin_info* out, uasset_error* error);

/** Releases owned strings in a pin info structure and zeroes it. */
UASSET_API void uasset_blueprint_graph_pin_info_release(uasset_blueprint_graph_pin_info* value);

/**
 * Copies one LinkedTo link entry by graph node index, pin index and link index.
 * resolved is 1 and node_index/pin_index name the target when the referenced
 * pin exists uniquely in the network; otherwise resolved is 0 and both indices
 * are UINT32_MAX. Null references set is_null=1 with zero identity fields.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uint32_t link_index, uasset_blueprint_graph_link_info* out, uasset_error* error);

/**
 * Copies complete decoded pin detail for one node pin, including all fields of
 * the decoded pin model (friendly/default FText spans, terminal/member
 * references, SubPins/ParentPin/ReferencePassThroughConnection and editor flag
 * meanings). Owned outputs are released with uasset_blueprint_pin_release.
 * On failure *out is unchanged.
 *
 * @param network Non-NULL semantic network handle.
 * @param node_index Zero-based graph node index.
 * @param pin_index Zero-based pin index within the node.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin_detail(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_pin* out, uasset_error* error);

/**
 * Copies one resolved SubPins endpoint by link index. Resolution follows the
 * same unique (owner, pin GUID) identity rules as LinkedTo links; ambiguous or
 * unresolved references report resolved=0 with sentinel indices.
 *
 * @param network Non-NULL semantic network handle.
 * @param node_index Zero-based graph node index.
 * @param pin_index Zero-based pin index within the node.
 * @param link_index Zero-based SubPins index.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin_sub_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uint32_t link_index, uasset_blueprint_graph_link_info* out, uasset_error* error);

/**
 * Copies the resolved ParentPin endpoint (single reference, null-aware).
 *
 * @param network Non-NULL semantic network handle.
 * @param node_index Zero-based graph node index.
 * @param pin_index Zero-based pin index within the node.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin_parent_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_graph_link_info* out, uasset_error* error);

/**
 * Copies the resolved ReferencePassThroughConnection endpoint (single reference,
 * null-aware).
 *
 * @param network Non-NULL semantic network handle.
 * @param node_index Zero-based graph node index.
 * @param pin_index Zero-based pin index within the node.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_pin_reference_pass_through_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_graph_link_info* out, uasset_error* error);

/**
 * Copies resolved graph/node family and payload classification for one node.
 * On failure *out is unchanged.
 *
 * @param network Non-NULL semantic network handle.
 * @param node_index Zero-based graph node index.
 * @param out Non-NULL destination overwritten on success; takes ownership of
 *        the returned class_path and must release it with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 * @note class_path is owned by the caller and is not released with the network.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_node_class(
    const uasset_blueprint_graph_network* network, uint32_t node_index,
    uasset_blueprint_graph_node_class_info* out, uasset_error* error);

/**
 * Copies reflected UEdGraph fields exposed for the graph network.
 *
 * Covers Schema, GraphGuid, InterfaceGuid, SubGraphs count and
 * bEditable/bAllowDeletion/bAllowRenaming flags.
 *
 * @param network Non-NULL semantic network handle.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_reflected_info(
    const uasset_blueprint_graph_network* network, uasset_blueprint_graph_reflected_info* out,
    uasset_error* error);

/**
 * Copies one raw SubGraphs package reference by zero-based index.
 *
 * @param network Non-NULL semantic network handle.
 * @param index Zero-based SubGraphs reference index.
 * @param out_ref Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_network_get_subgraph_ref(
    const uasset_blueprint_graph_network* network, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/**
 * Copies one raw Nodes package reference by zero-based index.
 *
 * Entries with a malformed element kind report 0 and correspond to a malformed
 * node state.
 *
 * @param network Non-NULL semantic network handle.
 * @param index Zero-based Nodes reference index.
 * @param out_ref Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status
uasset_blueprint_graph_network_get_node_ref(const uasset_blueprint_graph_network* network,
                                            uint32_t index, int32_t* out_ref, uasset_error* error);

/** Releases a semantic graph network snapshot. NULL is accepted. */
UASSET_API void uasset_blueprint_graph_network_release(uasset_blueprint_graph_network* network);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_SEMANTIC_H */
