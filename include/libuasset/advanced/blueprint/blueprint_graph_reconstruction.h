// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_RECONSTRUCTION_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_RECONSTRUCTION_H

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Blueprint graph role arrays resolved by identity from reflected tags. */
typedef enum uasset_blueprint_graph_role {
    /** UbergraphPages graph array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES = 0,
    /** FunctionGraphs graph array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS = 1,
    /** EventGraphs graph array (transient/editor; absent in ordinary saves). */
    UASSET_BLUEPRINT_GRAPH_ROLE_EVENT_GRAPHS = 2,
    /** DelegateSignatureGraphs graph array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS = 3,
    /** MacroGraphs graph array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_MACRO_GRAPHS = 4,
    /** Number of graph roles. */
    UASSET_BLUEPRINT_GRAPH_ROLE_COUNT = 5
} uasset_blueprint_graph_role;

/** Overall classification of one Blueprint graph role array. */
typedef enum uasset_blueprint_graph_role_state {
    /** Reflected role tag was absent. */
    UASSET_BLUEPRINT_GRAPH_ROLE_ABSENT = 0,
    /** Reflected role tag decoded to a valid empty reference array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_EMPTY = 1,
    /** Every reference resolved to a local proven/documented graph family export. */
    UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED = 2,
    /** At least one reference was unresolved, non-graph, or malformed. */
    UASSET_BLUEPRINT_GRAPH_ROLE_MIXED = 3,
    /** Role tag value was not a decodable ArrayProperty(ObjectProperty) array. */
    UASSET_BLUEPRINT_GRAPH_ROLE_UNSUPPORTED = 4
} uasset_blueprint_graph_role_state;

/** Classification of one role array reference entry. */
typedef enum uasset_blueprint_graph_ref_state {
    /** Local export classified as the proven/documented graph family. */
    UASSET_BLUEPRINT_GRAPH_REF_LOCAL_GRAPH = 0,
    /** Local export referenced but not in the graph family. */
    UASSET_BLUEPRINT_GRAPH_REF_LOCAL_NON_GRAPH = 1,
    /** Import, null, or out-of-range reference. */
    UASSET_BLUEPRINT_GRAPH_REF_UNRESOLVED = 2,
    /** Array element was not an object reference or the graph failed to decode. */
    UASSET_BLUEPRINT_GRAPH_REF_MALFORMED = 3
} uasset_blueprint_graph_ref_state;

/** Opaque Blueprint graph reconstruction snapshot. */
typedef struct uasset_blueprint_graph_reconstruction uasset_blueprint_graph_reconstruction;

/** Summary of a decoded Blueprint graph reconstruction snapshot. */
typedef struct uasset_blueprint_graph_reconstruction_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Blueprint export table index. */
    uint32_t blueprint_export_index;
    /** uasset_blueprint_object_kind of the root export. */
    uint32_t blueprint_kind;
    /** Number of role slots; always UASSET_BLUEPRINT_GRAPH_ROLE_COUNT. */
    uint32_t role_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Owned resolved root class path; release with uasset_string_release. */
    uasset_string class_path;
} uasset_blueprint_graph_reconstruction_info;

/** Summary of one Blueprint graph role array. */
typedef struct uasset_blueprint_graph_role_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_role. */
    uint32_t role;
    /** uasset_blueprint_graph_role_state. */
    uint32_t state;
    /** Total reference entries in wire order. */
    uint32_t ref_count;
    /** Entries resolved to local graph family exports. */
    uint32_t resolved_graph_count;
    /** Entries resolved to local non-graph exports. */
    uint32_t non_graph_count;
    /** Entries that were import/null/out-of-range references. */
    uint32_t unresolved_count;
    /** Entries with a malformed element or graph decode failure. */
    uint32_t malformed_count;
    /** Nonzero when the role tag was present in the reflected stream. */
    uint8_t has_property;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_blueprint_graph_role_info;

/** One resolved graph role reference entry. */
typedef struct uasset_blueprint_graph_ref_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_role. */
    uint32_t role;
    /** Zero-based entry index within the role array. */
    uint32_t entry_index;
    /** uasset_blueprint_graph_ref_state. */
    uint32_t state;
    /** Stored raw package reference; zero for malformed elements. */
    int32_t raw_ref;
    /** Local export index, or UINT32_MAX when not a local export. */
    uint32_t export_index;
    /** uasset_blueprint_graph_node_family classification for local exports. */
    uint32_t family;
    /** uasset_blueprint_node_payload_kind classification for local graphs. */
    uint32_t payload_kind;
    /** Nonzero for the exact native class. */
    uint8_t exact;
    /** Nonzero for a proven derived class. */
    uint8_t derived;
    /** Nonzero for a documented native class. */
    uint8_t documented_native;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Owned class path for local exports; empty string otherwise. */
    uasset_string class_path;
} uasset_blueprint_graph_ref_info;

/** Resolved graph export metadata, reflected fields and semantic network counts. */
typedef struct uasset_blueprint_graph_reconstruction_graph_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_blueprint_graph_role of the containing role. */
    uint32_t role;
    /** Entry index within the containing role array. */
    uint32_t entry_index;
    /** Local graph export table index. */
    uint32_t export_index;
    /** uasset_blueprint_graph_node_family (graph family). */
    uint32_t graph_family;
    /** uasset_blueprint_node_payload_kind. */
    uint32_t graph_payload_kind;
    /** Stored Schema object reference. */
    int32_t schema_ref;
    /** Number of raw Nodes array references. */
    uint32_t node_ref_count;
    /** Number of raw SubGraphs array references. */
    uint32_t subgraph_ref_count;
    /** uasset_blueprint_graph_semantic_state of the decoded network. */
    uint32_t semantic_state;
    /** Network node entry count. */
    uint32_t node_count;
    /** Network decoded node count. */
    uint32_t decoded_node_count;
    /** Network nodes with unavailable native pins. */
    uint32_t pins_unavailable_node_count;
    /** Network nodes with unsupported class. */
    uint32_t unsupported_node_count;
    /** Network malformed node count. */
    uint32_t malformed_node_count;
    /** Network total decoded pins. */
    uint32_t pin_count;
    /** Network unresolved non-null link endpoints. */
    uint32_t unresolved_link_count;
    /** Nonzero for the exact native graph class. */
    uint8_t exact;
    /** Nonzero for a proven derived graph class. */
    uint8_t derived;
    /** Nonzero for a documented native graph class. */
    uint8_t documented_native;
    /** Nonzero when a decoded Schema reference was present. */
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
    /** Nonzero when a decoded SubGraphs reference array was present. */
    uint8_t has_subgraphs_property;
    /** Nonzero when a decoded Nodes reference array was present. */
    uint8_t has_nodes_property;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** Stored GraphGuid bytes when has_graph_guid is nonzero. */
    uint8_t graph_guid[16];
    /** Stored InterfaceGuid bytes when has_interface_guid is nonzero. */
    uint8_t interface_guid[16];
    /** Owned graph export class path; release with uasset_string_release. */
    uasset_string class_path;
} uasset_blueprint_graph_reconstruction_graph_info;

/**
 * Resolves a Blueprint-family export's graph role arrays by reflected identity.
 *
 * The root export must be a proven UBlueprint/UAnimBlueprint/UWidgetBlueprint
 * class. Each role array (UbergraphPages, FunctionGraphs, EventGraphs,
 * DelegateSignatureGraphs, MacroGraphs) is matched by property name, type tree
 * and PropertyGuid redirect; malformed/unsupported tag shapes become role
 * states. Local graph-family exports decode a semantic network; non-graph,
 * import/null and malformed references become explicit entry states. The
 * format is resolved like uasset_blueprint_decode_graph_network when
 * format_or_null is NULL. On failure *out is unchanged. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Blueprint-family export table index.
 * @param format_or_null Optional explicit Blueprint format.
 * @param out Non-NULL destination handle; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or a decode/argument/format error.
 */
UASSET_API uasset_status uasset_blueprint_decode_graph_reconstruction(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_graph_reconstruction** out, uasset_error* error);

/**
 * Copies the reconstruction summary including the owned root class path.
 *
 * @param reconstruction Non-NULL reconstruction handle.
 * @param out Non-NULL destination overwritten on success; release with
 *        uasset_blueprint_graph_reconstruction_info_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status uasset_blueprint_graph_reconstruction_get_info(
    const uasset_blueprint_graph_reconstruction* reconstruction,
    uasset_blueprint_graph_reconstruction_info* out, uasset_error* error);

/**
 * Copies one role summary by uasset_blueprint_graph_role ordinal.
 *
 * @param reconstruction Non-NULL reconstruction handle.
 * @param role uasset_blueprint_graph_role value.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_reconstruction_get_role(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uasset_blueprint_graph_role_info* out, uasset_error* error);

/**
 * Copies one role reference entry including its owned resolved class path.
 *
 * @param reconstruction Non-NULL reconstruction handle.
 * @param role uasset_blueprint_graph_role value.
 * @param entry_index Zero-based entry index within the role.
 * @param out Non-NULL destination overwritten on success; release with
 *        uasset_blueprint_graph_ref_info_release.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null/out-of-range input.
 */
UASSET_API uasset_status uasset_blueprint_graph_reconstruction_get_ref(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uint32_t entry_index, uasset_blueprint_graph_ref_info* out, uasset_error* error);

/**
 * Copies resolved metadata, reflected fields and semantic counts for one local
 * graph entry. Non-local entries return UASSET_ERROR_UNSUPPORTED_OPERATION.
 *
 * @param reconstruction Non-NULL reconstruction handle.
 * @param role uasset_blueprint_graph_role value.
 * @param entry_index Zero-based entry index within the role.
 * @param out Non-NULL destination overwritten on success; release with
 *        uasset_blueprint_graph_reconstruction_graph_info_release.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT or
 *         UASSET_ERROR_UNSUPPORTED_OPERATION.
 */
UASSET_API uasset_status uasset_blueprint_graph_reconstruction_get_graph(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uint32_t entry_index, uasset_blueprint_graph_reconstruction_graph_info* out,
    uasset_error* error);

/**
 * Releases owned strings in a reconstruction info structure and zeroes it.
 *
 * @param value Structure to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_graph_reconstruction_info_release(
    uasset_blueprint_graph_reconstruction_info* value);

/**
 * Releases owned strings in a ref info structure and zeroes it.
 *
 * @param value Structure to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_graph_ref_info_release(uasset_blueprint_graph_ref_info* value);

/**
 * Releases owned strings in a graph info structure and zeroes it.
 *
 * @param value Structure to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_graph_reconstruction_graph_info_release(
    uasset_blueprint_graph_reconstruction_graph_info* value);

/**
 * Structured reflected graph/Blueprint field descriptor for payload encoding.
 *
 * Role arrays and graph fields are emitted in a fixed order through the
 * canonical property stream writer and uasset_blueprint_encode_graph_payload.
 * All property name/type names must already exist in the package name table
 * (add them via uasset_package_add_name first); missing names fail with
 * schema/unresolved errors. This encoder covers current UE 5.9 reflected
 * fields only: Blueprint native fields, sparse class data and unknown tags are
 * outside this boundary and must be assembled with
 * uasset_blueprint_encode_native_object_payload or caller-supplied tag
 * descriptors. Outputs remain unchanged on failure. error may be NULL.
 */
typedef struct uasset_blueprint_graph_reflected_desc {
    /** Size of this structure in bytes; 0 or at least sizeof(this). */
    uint32_t struct_size;
    /** Stored Schema package reference when has_schema is nonzero. */
    int32_t schema_ref;
    /** Number of raw Nodes package references in node_refs. */
    uint32_t node_ref_count;
    /** Number of raw SubGraphs package references in subgraph_refs. */
    uint32_t subgraph_ref_count;
    /** Role arrays (package references) in wire order. */
    const int32_t* ubergraph_pages;
    uint32_t ubergraph_pages_count;
    const int32_t* function_graphs;
    uint32_t function_graphs_count;
    const int32_t* event_graphs;
    uint32_t event_graphs_count;
    const int32_t* delegate_signature_graphs;
    uint32_t delegate_signature_graphs_count;
    const int32_t* macro_graphs;
    uint32_t macro_graphs_count;
    /** Raw Nodes package references. */
    const int32_t* node_refs;
    /** Raw SubGraphs package references. */
    const int32_t* subgraph_refs;
    /** Nonzero to emit a nonzero array even when the count is zero (empty array). */
    uint8_t has_nodes;
    uint8_t has_subgraphs;
    uint8_t has_schema;
    uint8_t has_editable;
    uint8_t editable;
    uint8_t has_allow_deletion;
    uint8_t allow_deletion;
    uint8_t has_allow_renaming;
    uint8_t allow_renaming;
    uint8_t has_graph_guid;
    uint8_t has_interface_guid;
    uint8_t include_marker;
    /** Reserved padding; must be zero. */
    uint8_t reserved[4];
    /** Stored GraphGuid bytes (four little-endian uint32 words). */
    uint8_t graph_guid[16];
    /** Stored InterfaceGuid bytes (four little-endian uint32 words). */
    uint8_t interface_guid[16];
    /** Pointer to four nonzero lazy-marker GUID words when include_marker is 1. */
    const uint32_t* marker_guid_words;
} uasset_blueprint_graph_reflected_desc;

/**
 * Encodes a Blueprint/graph export payload from structured role references and
 * reflected graph fields.
 *
 * Reuses uasset_blueprint_encode_graph_payload (canonical property stream
 * writer + object payload composer) and does not duplicate property stream
 * encoding. graph_guid/interface_guid bytes are native FGuid words and are
 * emitted in the package byte order. On failure outputs remain unchanged.
 * error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param format Non-NULL Blueprint format/gates matching the package byte order.
 * @param desc Non-NULL structured field descriptor.
 * @param out_data Non-NULL output receiving malloc-owned bytes; release with
 *        uasset_buffer_release.
 * @param out_size Non-NULL output receiving byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured validation/encode error.
 */
UASSET_API uasset_status uasset_blueprint_encode_graph_reflected_payload(
    uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_graph_reflected_desc* desc, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Releases a reconstruction snapshot.
 *
 * @param reconstruction Snapshot to release; NULL is accepted.
 */
UASSET_API void uasset_blueprint_graph_reconstruction_release(
    uasset_blueprint_graph_reconstruction* reconstruction);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_RECONSTRUCTION_H */
