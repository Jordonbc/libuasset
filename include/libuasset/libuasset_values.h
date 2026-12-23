#ifndef LIBUASSET_LIBUASSET_VALUES_H
#define LIBUASSET_LIBUASSET_VALUES_H

#include "libuasset_enum_property.h"
#include "libuasset_fstring.h"
#include "libuasset_numeric.h"
#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned, immutable snapshot of one decoded tagged property value.
 *
 * The snapshot is a depth-first tree of value nodes. It owns every decoded
 * string, reference path and exact wire byte range, so it can outlive the
 * source package. FName references in node metadata keep their stored name
 * table index and suffix; the resolved text is also captured when available.
 * Release the snapshot with lu_property_value_release.
 */
typedef struct lu_property_value lu_property_value;

/** Sentinel for a node with no parent, child or sibling. */
#define LU_VALUE_NO_INDEX UINT32_MAX

/** Maximum nesting depth of decoded value nodes. */
#define LU_VALUE_MAX_DEPTH 64U

/** Maximum number of nodes materialized for one property value. */
#define LU_VALUE_MAX_NODES 65536U

/** Kinds of decoded property value nodes. */
typedef enum lu_value_kind {
    LU_VALUE_NONE = 0,
    LU_VALUE_BOOL = 1,
    LU_VALUE_INT8 = 2,
    LU_VALUE_INT16 = 3,
    LU_VALUE_INT32 = 4,
    LU_VALUE_INT64 = 5,
    LU_VALUE_UINT8 = 6,
    LU_VALUE_UINT16 = 7,
    LU_VALUE_UINT32 = 8,
    LU_VALUE_UINT64 = 9,
    LU_VALUE_FLOAT = 10,
    LU_VALUE_DOUBLE = 11,
    LU_VALUE_FSTRING = 12,
    LU_VALUE_UTF8_STRING = 13,
    LU_VALUE_ANSI_STRING = 14,
    LU_VALUE_NAME = 15,
    LU_VALUE_ENUM = 16,
    LU_VALUE_TEXT = 17,
    LU_VALUE_OBJECT_REF = 18,
    LU_VALUE_CLASS_REF = 19,
    LU_VALUE_INTERFACE_REF = 20,
    LU_VALUE_WEAK_OBJECT_REF = 21,
    LU_VALUE_LAZY_OBJECT_REF = 22,
    LU_VALUE_SOFT_OBJECT_REF = 23,
    LU_VALUE_SOFT_CLASS_REF = 24,
    LU_VALUE_DELEGATE = 25,
    LU_VALUE_MULTICAST_INLINE_DELEGATE = 26,
    LU_VALUE_MULTICAST_SPARSE_DELEGATE = 27,
    LU_VALUE_FIELD_PATH = 28,
    LU_VALUE_STRUCT = 29,
    LU_VALUE_ARRAY = 30,
    LU_VALUE_SET = 31,
    LU_VALUE_MAP = 32,
    LU_VALUE_MAP_PAIR = 33,
    LU_VALUE_OPTIONAL = 34,
    LU_VALUE_BYTE_ARRAY = 35,
    LU_VALUE_UNKNOWN = 36
} lu_value_kind;

/** Serialized role of a node in its parent. */
typedef enum lu_value_role {
    LU_VALUE_ROLE_ROOT = 0,
    LU_VALUE_ROLE_ELEMENT = 1,
    LU_VALUE_ROLE_SET_REMOVAL = 2,
    LU_VALUE_ROLE_SET_ELEMENT = 3,
    LU_VALUE_ROLE_MAP_REMOVAL = 4,
    LU_VALUE_ROLE_MAP_ENTRY = 5,
    LU_VALUE_ROLE_MAP_KEY = 6,
    LU_VALUE_ROLE_MAP_VALUE = 7,
    LU_VALUE_ROLE_OPTIONAL_VALUE = 8,
    LU_VALUE_ROLE_FIELD = 9,
    LU_VALUE_ROLE_TEXT_FIELD = 10,
    LU_VALUE_ROLE_DELEGATE_FIELD = 11,
    LU_VALUE_ROLE_OVERRIDE_REPLACED = 12,
    LU_VALUE_ROLE_OVERRIDE_REMOVED = 13,
    LU_VALUE_ROLE_OVERRIDE_MODIFIED = 14,
    LU_VALUE_ROLE_OVERRIDE_SHADOWED = 15,
    LU_VALUE_ROLE_OVERRIDE_ADDED = 16,
    LU_VALUE_ROLE_PATH_SEGMENT = 17
} lu_value_role;

/** Node flags. */
typedef enum lu_value_node_flag {
    /** An optional value has its serialized present marker. */
    LU_VALUE_FLAG_OPTIONAL_PRESENT = 1U << 0,
    /** A map value uses the -1 replace-defaults sentinel. */
    LU_VALUE_FLAG_MAP_REPLACES_DEFAULTS = 1U << 1,
    /** The tag records a skipped serialization with no value bytes. */
    LU_VALUE_FLAG_SKIPPED = 1U << 2,
    /** The struct value uses binary/native serialization bytes. */
    LU_VALUE_FLAG_BINARY_OR_NATIVE = 1U << 3,
    /** The container uses experimental override record framing. */
    LU_VALUE_FLAG_OVERRIDE_RECORD = 1U << 4,
    /** The source tag carried unknown flag bits. */
    LU_VALUE_FLAG_UNKNOWN_FLAGS = 1U << 5,
    /** The property tag uses the legacy layout. */
    LU_VALUE_FLAG_LEGACY_TAG = 1U << 6,
    /** A field path serialized its owner package index. */
    LU_VALUE_FLAG_OWNER_SERIALIZED = 1U << 7,
    /** A null/None value was normalized to empty as specified. */
    LU_VALUE_FLAG_NORMALIZED_EMPTY = 1U << 8,
    /** The node was produced by an explicit load-time type conversion. */
    LU_VALUE_FLAG_CONVERTED = 1U << 9,
    /**
     * An enum node carries a resolved numeric value in numeric (kind
     * LU_NUMERIC_INT64) supplied by the caller enum schema resolver. Decoded
     * values retain name_ref/name_text; numeric-to-enum conversion sets this
     * flag but leaves name_ref/name_text empty because no stored FName exists.
     */
    LU_VALUE_FLAG_ENUM_RESOLVED = 1U << 10
} lu_value_node_flag;

/** String wire-form identifiers stored in lu_value_node_info.string_form. */
typedef enum lu_value_string_form {
    LU_VALUE_STRING_FORM_EMPTY = 0,
    LU_VALUE_STRING_FORM_ANSI = 1,
    LU_VALUE_STRING_FORM_UTF16 = 2,
    LU_VALUE_STRING_FORM_UTF8 = 3,
    LU_VALUE_STRING_FORM_ANSI_COMPACT = 4
} lu_value_string_form;

/**
 * One node of a decoded property value tree, in depth-first wire order.
 *
 * value_offset and value_size are relative to the selected property's complete
 * value region. A tagged BoolProperty has no value bytes, so its range is
 * empty and its value is in the boolean field. For container nodes the range
 * covers the complete serialized record. Child values never overlap their
 * parent's tag bytes.
 *
 * fixnum/byte values use numeric or byte_value. text_fields are meaningful
 * only for LU_VALUE_TEXT nodes. For Name/Enum nodes name_ref is the stored
 * FName and name_text (via lu_property_value_get_name_text) is its resolved
 * spelling. An Enum node with LU_VALUE_FLAG_ENUM_RESOLVED also carries the
 * resolved signed numeric value in numeric.value.i64 (kind LU_NUMERIC_INT64).
 * For Object-family nodes package_index is the stored package index;
 * lu_property_value_get_reference_path returns the resolved object path when
 * the index was valid at decode time. For Delegate nodes package_index is the
 * bound object and name_ref is the function FName. For FieldPath nodes
 * package_index is the owner when has_package_index is nonzero and path
 * segments are child nodes with role LU_VALUE_ROLE_PATH_SEGMENT.
 */
typedef struct lu_value_node_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_value_kind. */
    uint32_t kind;
    /** lu_value_role. */
    uint32_t role;
    /** lu_value_node_flag bit mask. */
    uint32_t flags;
    /** Parent node index or LU_VALUE_NO_INDEX. */
    uint32_t parent_index;
    /** First child index or LU_VALUE_NO_INDEX. */
    uint32_t first_child;
    /** Next sibling index or LU_VALUE_NO_INDEX. */
    uint32_t next_sibling;
    /** Number of direct children. */
    uint32_t child_count;
    /** Start of this node's serialized value relative to the property value. */
    uint64_t value_offset;
    /** Serialized value length in bytes. */
    uint64_t value_size;
    /** Start of decoded string/byte-array payload relative to the value. */
    uint64_t payload_offset;
    /** Serialized payload byte count (may include FString terminator). */
    uint64_t payload_size;
    /** Declared element count for arrays, sets, maps and byte arrays. */
    uint64_t element_count;
    /** Root/nested tagged property name reference; valid when has_property_name. */
    lu_name_ref property_name;
    /** Stored FName value for Name/Enum/Delegate function nodes. */
    lu_name_ref name_ref;
    /** Static array index when has_array_index is nonzero. */
    int32_t array_index;
    /** Property GUID bytes in native A, B, C, D word order. */
    uint8_t property_guid[16];
    /** Stored soft path index, or -1 for inline storage. */
    int32_t table_index;
    /** Stored object/package index for reference-bearing nodes. */
    int32_t package_index;
    /** Raw numeric payload for integer/floating node kinds. */
    lu_numeric_value numeric;
    /** Raw byte payload for LU_VALUE_UINT8. */
    uint8_t byte_value;
    /** Boolean payload for LU_VALUE_BOOL. */
    uint8_t boolean;
    /** ETextFlag bits for LU_VALUE_TEXT nodes. */
    uint32_t text_flags;
    /** ETextHistoryType value for LU_VALUE_TEXT nodes. */
    int8_t text_history;
    /** lu_value_string_form for string nodes; zero otherwise. */
    uint32_t string_form;
    /** Nonzero when string payload words/units are byte-swapped. */
    uint32_t string_swapped;
    /** Decoded character/byte count excluding a trailing FString terminator. */
    uint64_t string_units;
    /** Nonzero when property_name holds a raw FName reference. */
    uint8_t has_property_name;
    /** Nonzero when name_ref holds a raw FName reference. */
    uint8_t has_name_ref;
    /** Nonzero when array_index is meaningful. */
    uint8_t has_array_index;
    /** Nonzero when property_guid is meaningful. */
    uint8_t has_property_guid;
    /** Nonzero when package_index is meaningful. */
    uint8_t has_package_index;
    /** Nonzero when text_history is meaningful. */
    uint8_t has_text_history;
    /** Nonzero when a soft path carries package/asset name references. */
    uint8_t has_soft_path_names;
    /** Nonzero when the node came from a modern complete-type tag. */
    uint8_t modern_tag;
    /** Uninterpreted stored tag flags byte (zero for untagged/native fields). */
    uint8_t raw_tag_flags;
    /** Nonzero when the source tag carried an extension block. */
    uint8_t has_tag_extensions;
    /** Stored extension mask when has_tag_extensions is nonzero. */
    uint8_t extension_mask;
    /** Nonzero when OverridableInformation was present. */
    uint8_t has_overridable_information;
    /** Stored OverriddenPropertyOperation when present. */
    uint8_t overridden_property_operation;
    /** Nonzero when experimental override logic was enabled. */
    uint8_t experimental_overridable_logic;
    /** Nonzero when HasExternalsObjects was present. */
    uint8_t has_external_objects;
    /** Nonzero when experimental external-object logic was enabled. */
    uint8_t experimental_external_objects;
    /** Package name reference for a soft path node. */
    lu_name_ref soft_package_name;
    /** Asset name reference for a soft path node. */
    lu_name_ref soft_asset_name;
    /** Reserved padding. */
    uint8_t reserved[2];
} lu_value_node_info;

/** Struct tag identity metadata captured during decoding. */
typedef struct lu_value_struct_identity {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when legacy_struct_guid holds a legacy tag StructGuid. */
    uint32_t has_legacy_struct_guid;
    /** Legacy StructGuid bytes in native A, B, C, D word order. */
    uint8_t legacy_struct_guid[16];
    /** Nonzero when the modern struct type tree carried a GUID child. */
    uint32_t has_type_tree_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} lu_value_struct_identity;

/** Borrowed view of exact serialized value bytes inside a decoded snapshot. */
typedef struct lu_value_wire_view {
    /** Wire bytes; valid until the snapshot is released. */
    const uint8_t* data;
    /** Number of wire bytes. */
    size_t size;
    /** Nonzero when multi-byte scalar words are byte-swapped. */
    uint8_t swapped;
    /** Reserved padding. */
    uint8_t reserved[3];
} lu_value_wire_view;

/**
 * Callback resolving a caller enum schema for one stored enum path.
 *
 * The callback receives the complete rendered UTF-8 enum type path. A modern
 * path preserves its outer parameters in serialized type-tree form, for
 * example "EState" or "EMyEnum(MyGame)"; a legacy tag passes only its stored
 * EnumName leaf. On success it must set out_schema to the matching
 * caller-owned schema, or to NULL when no schema matches the path. The
 * returned schema and its member array must remain valid until the decode or
 * conversion call returns. The callback must not throw. On failure it returns
 * a non-LU_OK status and may fill error; error may be NULL.
 */
typedef lu_status (*lu_value_enum_schema_resolver)(
    void* user_data, const char* enum_path, const lu_enum_schema** out_schema,
    lu_error* error);

/**
 * Options controlling tagged property value decoding and conversion.
 *
 * Initialize with zeroes; struct_size may be 0 or at least
 * sizeof(lu_value_decode_options). reserved must be zero. A NULL or NULL
 * enum_resolver callback leaves enum and enum-backed byte values as
 * unresolved names with diagnostics and rejects enum-dependent conversions.
 */
typedef struct lu_value_decode_options {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Reserved field; must be zero. */
    uint32_t reserved;
    /** Opaque caller pointer passed unchanged to enum_resolver. */
    void* user_data;
    /** Optional enum schema resolver callback. */
    lu_value_enum_schema_resolver enum_resolver;
} lu_value_decode_options;

/**
 * Decode one tagged property by zero-based ordinal from a caller-framed
 * stream. The range returned by lu_package_read_export_properties or a
 * caller-provided stream range are both accepted. The complete stored type
 * tree is used for automatic dispatch; no schema is guessed.
 *
 * On success the returned snapshot owns all decoded values and exact wire
 * bytes, and must be released with lu_property_value_release. On failure the
 * output pointer is unchanged and no partial snapshot is returned. Malformed
 * known values yield MALFORMED_PROPERTY; a value whose schema cannot be
 * resolved without guessing yields SCHEMA_UNRESOLVED or UNSUPPORTED_OPERATION;
 * unsupported but structurally bounded values are represented as
 * LU_VALUE_UNKNOWN with exact wire bytes preserved. error may be NULL.
 */
LU_API lu_status lu_package_decode_property_value(const lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   uint32_t property_ordinal,
                                                   lu_property_value** out_value,
                                                   lu_error* error);

/**
 * Decode one tagged property with optional caller-supplied enum schemas.
 *
 * Behaves like lu_package_decode_property_value. When options supplies an
 * enum_resolver, matching enum and enum-backed ByteProperty names resolve to
 * numeric values stored in numeric.value.i64 with LU_VALUE_FLAG_ENUM_RESOLVED;
 * raw FName references, resolved name text and exact wire bytes are preserved.
 * Unknown names and None follow the enum fallback policy with diagnostics, and
 * malformed schemas or schema/property width/type mismatches fail closed.
 * Without a matching schema the node remains name-only with a diagnostic.
 * options may be NULL. error may be NULL.
 */
LU_API lu_status lu_package_decode_property_value_with_options(
    const lu_package* package, const lu_tagged_stream_range* range, uint32_t property_ordinal,
    const lu_value_decode_options* options, lu_property_value** out_value, lu_error* error);

/**
 * Decodes one top-level exported property value after automatic frame discovery.
 *
 * This convenience entry point discovers the supported UObject script range
 * and property list using lu_package_read_export_properties, then decodes the
 * selected ordinal into an owned snapshot. It applies the same frame and value
 * limits, error invariants and output ownership as the two explicit calls.
 */
LU_API lu_status lu_package_decode_export_property_value(lu_package* package,
                                                         uint32_t export_index,
                                                         uint32_t property_ordinal,
                                                         lu_property_value** out_value,
                                                         lu_error* error);

/**
 * Decode one top-level exported property value with optional enum schemas.
 *
 * Discovers the export script range like lu_package_decode_export_property_value
 * and forwards the same options, limits and error invariants. options may be
 * NULL. error may be NULL.
 */
LU_API lu_status lu_package_decode_export_property_value_with_options(
    lu_package* package, uint32_t export_index, uint32_t property_ordinal,
    const lu_value_decode_options* options, lu_property_value** out_value, lu_error* error);

/** Number of nodes in the decoded tree, including the root. NULL returns 0. */
LU_API uint32_t lu_property_value_node_count(const lu_property_value* value);

/** Copy one node record. out is unchanged on error. error may be NULL. */
LU_API lu_status lu_property_value_get_node(const lu_property_value* value, uint32_t node_index,
                                             lu_value_node_info* out, lu_error* error);

/**
 * Borrow the exact serialized value bytes of one node. The view is valid until
 * the snapshot is released. Nodes with no value bytes return a zero-length
 * view (data may be NULL). out is unchanged on error. error may be NULL.
 */
LU_API lu_status lu_property_value_get_wire(const lu_property_value* value, uint32_t node_index,
                                             lu_value_wire_view* out, lu_error* error);

/** Copy the resolved property/field name text of a node. */
LU_API lu_status lu_property_value_get_property_name(const lu_property_value* value,
                                                      uint32_t node_index, lu_string* out,
                                                      lu_error* error);

/** Copy the stored type descriptor text of a node (for example StructProperty or Vector). */
LU_API lu_status lu_property_value_get_type_name(const lu_property_value* value,
                                                  uint32_t node_index, lu_string* out,
                                                  lu_error* error);

/** Copy the resolved FName/enum value text of a node. */
LU_API lu_status lu_property_value_get_name_text(const lu_property_value* value,
                                                  uint32_t node_index, lu_string* out,
                                                  lu_error* error);

/** Copy the resolved object path for a reference-bearing node. */
LU_API lu_status lu_property_value_get_reference_path(const lu_property_value* value,
                                                       uint32_t node_index, lu_string* out,
                                                       lu_error* error);

/** Copy the decoded UTF-8 sub-path of a soft path node. */
LU_API lu_status lu_property_value_get_sub_path(const lu_property_value* value,
                                                 uint32_t node_index, lu_string* out,
                                                 lu_error* error);

/**
 * Copy the decoded string bytes of a string node as a NUL-terminated buffer.
 *
 * Supported kinds are LU_VALUE_FSTRING (UTF-8 converted from UTF-16 or raw ANSI
 * bytes as stored), LU_VALUE_UTF8_STRING (raw UTF-8 bytes) and
 * LU_VALUE_ANSI_STRING (raw ANSI bytes, not guaranteed to be UTF-8). The
 * returned length excludes the added NUL. Other kinds return
 * UNSUPPORTED_OPERATION. The output is unchanged on error; release success
 * with lu_string_release.
 */
LU_API lu_status lu_property_value_get_string(const lu_property_value* value,
                                               uint32_t node_index, lu_string* out,
                                               lu_error* error);

/**
 * Copy struct tag identity metadata (legacy StructGuid and modern GUID-child
 * presence) for a decoded struct or native FText node. Nodes decoded from a
 * modern struct type tree without a GUID child still return LU_OK with zero
 * flags; non-struct/Text nodes return UNSUPPORTED_OPERATION. Output is
 * unchanged on error. error may be NULL.
 */
LU_API lu_status lu_property_value_get_struct_identity(const lu_property_value* value,
                                                        uint32_t node_index,
                                                        lu_value_struct_identity* out,
                                                        lu_error* error);

/**
 * Copy the modern StructProperty type-tree GUID child FName text.
 *
 * Resolved text of the optional second StructProperty type-tree child is
 * returned as a NUL-terminated UTF-8 string. Returns UNSUPPORTED_OPERATION
 * when the node is not a decoded struct/Text node or its modern type tree has
 * no GUID child; INVALID_ARGUMENT for an invalid node or output. Output is
 * unchanged on error; release success with lu_string_release.
 */
LU_API lu_status lu_property_value_get_struct_type_guid_name(const lu_property_value* value,
                                                              uint32_t node_index,
                                                              lu_string* out,
                                                              lu_error* error);

/** Number of non-fatal diagnostics recorded while decoding this value. */
LU_API uint32_t lu_property_value_diagnostic_count(const lu_property_value* value);

/**
 * Copy one non-fatal decoding/conversion diagnostic, mirroring the package
 * diagnostic accessor. out_severity and out_message are required; release
 * out_message with lu_string_release on success. error may be NULL.
 */
LU_API lu_status lu_property_value_get_diagnostic(const lu_property_value* value,
                                                   uint32_t index, lu_severity* out_severity,
                                                   lu_string* out_message, lu_error* error);

/**
 * Decode an FString node into the existing lossless FString ABI. Use
 * lu_fstring_release on success. Other kinds return UNSUPPORTED_OPERATION.
 */
LU_API lu_status lu_property_value_get_fstring(const lu_property_value* value,
                                                uint32_t node_index, lu_fstring_value** out,
                                                lu_error* error);

/** Release a decoded property value snapshot. NULL is accepted. */
LU_API void lu_property_value_release(lu_property_value* value);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_VALUES_H */
