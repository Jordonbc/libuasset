#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_WRITE_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_GRAPH_WRITE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_write.h>
#include <libuasset/advanced/objects/object_payload_write.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One reflected graph/node field assignment. */
typedef struct lu_blueprint_field_value {
    /** lu_blueprint_field_id of the target reflected field. */
    uint32_t field_id;
    /** Complete property tag descriptor for this field. */
    const lu_property_tag_desc* tag;
    /** Bare value bytes; may be NULL only when value_size is zero. */
    const uint8_t* value;
    /** Byte length of value. */
    size_t value_size;
} lu_blueprint_field_value;

/**
 * Composes a reflected UEdGraph/UEdGraphNode export payload from ordered
 * reflected fields.
 *
 * fields are encoded in caller-supplied order through the property stream
 * writer, preserving unknown/unrelated tags (field_id
 * LU_BLUEPRINT_FIELD_UNKNOWN) and their PropertyGuid/ArrayIndex. Duplicate
 * known field ids and missing tags are rejected. Prefix/tail native bytes are
 * preserved verbatim. marker_guid_words may be NULL for a marker without GUID;
 * when non-NULL it must be nonzero. include_marker must be 0 or 1. The graph
 * and node current 5.9 reflected layouts have no mandatory native fields;
 * callers supply Pins/unknown native blocks through tail. Outputs remain
 * unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_blueprint_encode_graph_payload(
    const lu_package* package, const lu_blueprint_format* format,
    const lu_blueprint_field_value* fields, size_t field_count, const uint8_t* prefix,
    size_t prefix_size, const uint8_t* tail, size_t tail_size, uint8_t include_marker,
    const uint32_t* marker_guid_words, uint8_t** out_data, size_t* out_size, lu_error* error);

/**
 * Rebuilds one graph/node export payload from prefix, preencoded script,
 * optional native Pins block and tail bytes. All byte regions are preserved
 * verbatim; marker follows package byte order. Outputs remain unchanged on
 * failure. error may be NULL.
 */
LU_API lu_status lu_blueprint_rebuild_graph_payload(
    const lu_package* package, uint8_t include_marker, const uint32_t* marker_guid_words,
    const uint8_t* prefix, size_t prefix_size, const uint8_t* script, size_t script_size,
    const uint8_t* pins_codec, size_t pins_size, const uint8_t* tail, size_t tail_size,
    uint8_t** out_data, size_t* out_size, lu_error* error);

/** One pin identity (owning node package index and pin GUID). */
typedef struct lu_blueprint_pin_identity {
    /** Pin GUID in little-endian bytes per word. */
    uint8_t pin_id[16];
    /** Owning-node package index. */
    int32_t owning_node;
} lu_blueprint_pin_identity;

/** One caller-supplied pin identity remap entry. */
typedef struct lu_blueprint_link_identity {
    /** Existing pin GUID in little-endian bytes per word. */
    uint8_t old_pin_id[16];
    /** Existing owning-node package index. */
    int32_t old_owning_node;
    /** Replacement pin GUID; must be nonzero. */
    uint8_t new_pin_id[16];
    /** Replacement owning-node package index. */
    int32_t new_owning_node;
} lu_blueprint_link_identity;

/** One caller-supplied pin link addition. */
typedef struct lu_blueprint_link_update {
    /** Source pin GUID (post-remap identity). */
    uint8_t from_pin_id[16];
    /** Source owning-node package index (post-remap). */
    int32_t from_owning_node;
    /** Target pin GUID (post-remap identity). */
    uint8_t to_pin_id[16];
    /** Target owning-node package index (post-remap). */
    int32_t to_owning_node;
} lu_blueprint_link_update;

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
LU_API lu_status lu_blueprint_pin_array_edit_links(
    const lu_package* package, const lu_blueprint_format* format, const uint8_t* pins_bytes,
    size_t pins_size, const lu_blueprint_pin_identity* graph_pins, size_t graph_pin_count,
    const lu_blueprint_link_update* updates, size_t update_count,
    const lu_blueprint_link_identity* identity_map, size_t identity_count, uint8_t** out_data,
    size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
