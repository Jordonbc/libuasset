// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_CONTAINER_SEMANTICS_H
#define LIBUASSET_ADVANCED_PROPERTY_CONTAINER_SEMANTICS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/container_write.h>
#include <libuasset/advanced/property/value_convert.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode one tagged Array, Set, Map or Optional property value using a
 * caller-supplied stored type schema.
 *
 * The stored legacy tag for a container carries only shallow inner type names.
 * This entry point resolves those placeholders from stored_schema, including
 * ByteProperty plain-byte versus enum-backed FName encoding, nested container
 * inner types and other legacy type-tree details that cannot be recovered from
 * the tag alone. stored_schema is a normal resolved type descriptor using
 * uasset_value_type_desc: its root name must match the stored container type and
 * container child counts/names must match the stored legacy structure at each
 * resolved placeholder. A descriptor without a ByteProperty child describes a
 * plain byte; a ByteProperty with an enum-path child describes an 8-byte FName
 * enum value.
 *
 * Modern complete type trees are already self-describing; for them the schema
 * must still match the root/container names and arity but cannot override the
 * stored type. No value conversion, package mutation or writer behavior is
 * performed. The snapshot preserves exact original wire bytes. Unsupported
 * schema mismatch or unresolved legacy structure returns SCHEMA_UNRESOLVED or
 * the documented decode error without changing out_value. Release success with
 * uasset_property_value_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_container_value_with_schema(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_value_type_desc* stored_schema,
    uasset_property_value** out_value, uasset_error* error);

/**
 * Extended bare container value node kinds. Values 1..9 match the existing
 * container write/string schema kinds; new leaves are appended. Schema steps
 * use the same kind numbers.
 */
typedef enum uasset_typed_container_node_kind {
    UASSET_TYPED_CONTAINER_NUMERIC = UASSET_FIXED_CONTAINER_NUMERIC,
    UASSET_TYPED_CONTAINER_ARRAY = UASSET_FIXED_CONTAINER_ARRAY,
    UASSET_TYPED_CONTAINER_SET = UASSET_FIXED_CONTAINER_SET,
    UASSET_TYPED_CONTAINER_MAP = UASSET_FIXED_CONTAINER_MAP,
    UASSET_TYPED_CONTAINER_OPTIONAL = UASSET_FIXED_CONTAINER_OPTIONAL,
    UASSET_TYPED_CONTAINER_MAP_PAIR = UASSET_FIXED_CONTAINER_MAP_PAIR,
    UASSET_TYPED_CONTAINER_BOOL = UASSET_FIXED_CONTAINER_BOOL,
    UASSET_TYPED_CONTAINER_NAME = UASSET_FIXED_CONTAINER_NAME,
    UASSET_TYPED_CONTAINER_FSTRING = UASSET_STRING_CONTAINER_FSTRING,
    UASSET_TYPED_CONTAINER_BYTE = 10,
    UASSET_TYPED_CONTAINER_ENUM = 11,
    UASSET_TYPED_CONTAINER_OBJECT = 12,
    UASSET_TYPED_CONTAINER_SOFT_PATH = 13,
    UASSET_TYPED_CONTAINER_STRUCT = 14
} uasset_typed_container_node_kind;

/** Node flags describe stored record membership and replacement forms. */
typedef enum uasset_typed_container_node_flag {
    /** Direct Set child belongs to the removals list instead of elements. */
    UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL = 1U,
    /** Direct Map child is a removal key instead of an entry pair. */
    UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL = 2U,
    /** Map root uses the int32 -1 replacement sentinel with no removal keys. */
    UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL = 4U,
    /** Override-mode Array/Map root emits Replaced=-1 and delta sections. */
    UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA = 8U,
    /** Override-mode child belongs to the Removed section. */
    UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED = 16U,
    /** Override-mode child belongs to the Modified section. */
    UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED = 32U,
    /** Override-mode child belongs to the Shadowed section. */
    UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED = 64U,
    /** Override-mode child belongs to the Added section. */
    UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED = 128U
} uasset_typed_container_node_flag;

/** Schema step flags select version-gated encodings and enum-backed bytes. */
typedef enum uasset_typed_container_step_flag {
    /** ByteProperty has an enum child and stores an eight-byte FName. */
    UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM = 1U,
    /** Array/Map uses the experimental override-mode record. */
    UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD = 2U,
    /** Override record omits the UE5 >= 1017 Shadowed section. */
    UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED = 4U,
    /** Legacy Array-of-Struct or Optional embeds an inner property tag. */
    UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG = 8U,
    /** Read-only legacy OptionProperty conversion using FLegacyFOptionPropertyCustomVersion. */
    UASSET_TYPED_CONTAINER_STEP_LEGACY_OPTION_PROPERTY = 16U
} uasset_typed_container_step_flag;

/** Edit operation selected for one decoded container value. */
typedef enum uasset_typed_container_edit_operation {
    /** Replace the entire root value from new_nodes. */
    UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT = 1,
    /** Insert one element (or one Map pair) at position in the selected list. */
    UASSET_TYPED_CONTAINER_EDIT_INSERT = 2,
    /** Remove the element at position in the selected list. */
    UASSET_TYPED_CONTAINER_EDIT_REMOVE = 3,
    /** Replace the element at position with one new element or Map pair. */
    UASSET_TYPED_CONTAINER_EDIT_REPLACE = 4,
    /** Resize the selected list to position entries, using new_nodes as fill. */
    UASSET_TYPED_CONTAINER_EDIT_RESIZE = 5,
    /** Clear the container to its empty standard representation. */
    UASSET_TYPED_CONTAINER_EDIT_CLEAR = 6,
    /** Set an optional present with one new inner value. */
    UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET = 7,
    /** Set an optional absent. */
    UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET = 8
} uasset_typed_container_edit_operation;

/** Edit flags select the removal/delta list where applicable. */
typedef enum uasset_typed_container_edit_flag {
    /** Address the Set/Map removals list instead of elements/entries. */
    UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST = 1U
} uasset_typed_container_edit_flag;

/** Borrowed encoded struct element bytes or the context passed to a hook. */
typedef struct uasset_typed_container_struct_value {
    const uint8_t* data;
    size_t size;
    const void* context;
} uasset_typed_container_struct_value;

/** Borrowed soft object path value; table_index is -1 for inline storage. */
typedef struct uasset_typed_container_soft_path_value {
    int32_t table_index;
    uasset_name_ref package_name;
    uasset_name_ref asset_name;
    const uint8_t* sub_path;
    size_t sub_path_length;
} uasset_typed_container_soft_path_value;

/** One depth-first pre-order value node matching a schema step. For containers
 * child_count is the number of direct children. MapPair has exactly two
 * children (key then value). flags carries the container's own record flags
 * (Map replacement sentinel or override delta root); member_flags carries the
 * parent list membership (Set/Map removal or override section). */
typedef struct uasset_typed_container_node {
    uint32_t kind;
    uint32_t flags;
    uint32_t member_flags;
    uint32_t child_count;
    union {
        uasset_numeric_value numeric;
        uint8_t boolean;
        uint8_t byte;
        uasset_name_ref name;
        const uasset_fstring_value* fstring;
        int32_t package_index;
        uasset_typed_container_struct_value structure;
        uasset_typed_container_soft_path_value soft_path;
    } value;
} uasset_typed_container_node;

/**
 * Hook used to decode and encode StructProperty container elements without
 * embedding a struct schema engine in the container codec. decode receives
 * the remaining element bytes and returns the exact consumed byte count;
 * encode returns a borrowed complete element encoding (or the caller supplies
 * pre-encoded bytes in the value node). schema is caller-owned opaque data
 * passed through unchanged.
 */
typedef struct uasset_typed_container_struct_codec {
    void* user;
    const void* schema;
    uasset_status (*decode)(void* user, const uasset_package* package, uint8_t swapped,
                            const void* schema, const uint8_t* data, size_t size,
                            size_t* out_consumed, uasset_error* error);
    uasset_status (*encode)(void* user, const uasset_package* package, uint8_t swapped,
                            const void* schema, const void* context, const uint8_t** out_data,
                            size_t* out_size, uasset_error* error);
} uasset_typed_container_struct_codec;

/** Metadata for a legacy inner property tag used by legacy array/optional. */
typedef struct uasset_typed_container_legacy_tag {
    uasset_name_ref property_name;
    uasset_name_ref type_name;
    uasset_name_ref inner_type_name;
    uasset_name_ref value_type_name;
    uasset_name_ref struct_name;
    uasset_name_ref enum_name;
    uint32_t has_property_guid;
    uint32_t property_guid_words[4];
    uint32_t has_struct_guid;
    uint32_t struct_guid_words[4];
} uasset_typed_container_legacy_tag;

/** One schema step in flat pre-order; type_name, when non-NULL, selects and
 * validates the exact property type name (kind may be zero to derive it).
 * Must terminate in a leaf. Map has two children, Array/Set/Optional one. */
typedef struct uasset_typed_container_schema_step {
    uint32_t kind;
    uint32_t numeric_kind;
    uint32_t flags;
    const char* type_name;
    const uasset_typed_container_struct_codec* struct_codec;
    const uasset_typed_container_legacy_tag* legacy_tag;
} uasset_typed_container_schema_step;

/**
 * Encodes one complete bare container value (Array, Set, Map, Optional) with
 * recursive containers and the supported direct leaves. Modern standard,
 * override-mode Array/Map, and legacy Array-of-Struct/Optional forms follow
 * the explicit schema flags and package version gates. Legacy OptionProperty
 * is a read-only conversion boundary: it can be decoded when the version and
 * schema supply the branch, but encoding and mutation always fail closed.
 * context_package supplies name validation, byte order, version gates and
 * soft path storage selection; NULL is allowed only for schemas that need no
 * package. Limits match uasset_encode_container_value plus per-element counts.
 * On failure out_data/out_size are unchanged; error may be NULL.
 */
UASSET_API uasset_status uasset_encode_typed_container_value(
    const uasset_package* context_package, const uasset_typed_container_schema_step* schema,
    size_t schema_count, const uasset_typed_container_node* nodes, size_t node_count,
    uint8_t swapped, uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Decodes one complete bare container value with the same schema, applies one
 * transactional mutation, and returns the complete re-encoded value. Unchanged
 * leaves preserve their exact original wire bytes, including opaque struct
 * payloads; container counts and nested sizes are reconstructed. Override
 * record containers are decoded and re-encoded but refuse structural edits.
 * On failure out_data/out_size are unchanged and no partial bytes are returned.
 */
UASSET_API uasset_status uasset_transform_typed_container_value(
    const uasset_package* context_package, const uasset_typed_container_schema_step* schema,
    size_t schema_count, const uint8_t* original, size_t original_size, uint8_t swapped,
    uint32_t operation, uint32_t target_node_index, uint32_t position, uint32_t edit_flags,
    const uasset_typed_container_node* new_nodes, size_t new_node_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Decodes the selected tagged container property using its stored complete
 * type tree, applies one mutation, re-encodes the complete bare value, and
 * commits it through the proved tagged-value edit seam. struct_codec handles
 * StructProperty elements (optional unless the stored tree contains structs).
 * Every failure leaves the package unchanged; the ordinary writer preflights
 * the result. Only types accepted by the current tagged-value proof commit;
 * other supported container types return the proof status without mutation.
 */
UASSET_API uasset_status uasset_package_edit_container_value(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    const uasset_typed_container_struct_codec* struct_codec, uint32_t operation,
    uint32_t target_node_index, uint32_t position, uint32_t edit_flags,
    const uasset_typed_container_node* new_nodes, size_t new_node_count, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
