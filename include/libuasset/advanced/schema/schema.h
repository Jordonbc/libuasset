#ifndef LIBUASSET_ADVANCED_SCHEMA_SCHEMA_H
#define LIBUASSET_ADVANCED_SCHEMA_SCHEMA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned immutable snapshot of a serialized UStruct/UClass schema property list.
 */
typedef struct lu_schema_list lu_schema_list;

/**
 * Index sentinel for an absent parent, first child or next sibling.
 */
#define LU_SCHEMA_NO_INDEX UINT32_MAX

/**
 * Kind of a schema tree node.
 */
typedef enum lu_schema_node_kind {
    /** Synthetic root representing the whole property list. */
    LU_SCHEMA_ROOT = 0,
    /** Concrete or nested field descriptor. */
    LU_SCHEMA_FIELD = 1,
    /** One FName/FString metadata map pair. */
    LU_SCHEMA_METADATA = 2
} lu_schema_node_kind;

/**
 * Role of a schema tree node within its parent.
 *
 * The unprefixed names match the interface description and are retained as
 * aliases of the library-prefixed spellings.
 */
typedef enum lu_schema_node_role {
    /** Synthetic root node. */
    ROOT = 0,
    /** Top-level schema property entry. */
    PROPERTY = 1,
    /** Metadata pair belonging to a field. */
    METADATA = 2,
    /** Nested Array/Set/Optional/VerseString Inner field. */
    INNER = 3,
    /** Nested Map KeyProp field. */
    KEY = 4,
    /** Nested Map ValueProp field. */
    VALUE = 5,
    /** Nested EnumProperty UnderlyingProp field. */
    UNDERLYING = 6,
    /** Prefixed aliases for the role values. */
    LU_SCHEMA_ROLE_ROOT = 0,
    LU_SCHEMA_ROLE_PROPERTY = 1,
    LU_SCHEMA_ROLE_METADATA = 2,
    LU_SCHEMA_ROLE_INNER = 3,
    LU_SCHEMA_ROLE_KEY = 4,
    LU_SCHEMA_ROLE_VALUE = 5,
    LU_SCHEMA_ROLE_UNDERLYING = 6
} lu_schema_node_role;

/**
 * Concrete reflected property type decoded from the field type FName.
 */
typedef enum lu_schema_property_kind {
    /** Unknown, absent or null nested field type. */
    LU_SCHEMA_PROPERTY_UNKNOWN = 0,
    /** Int8Property. */
    LU_SCHEMA_PROPERTY_INT8 = 1,
    /** Int16Property. */
    LU_SCHEMA_PROPERTY_INT16 = 2,
    /** Int32Property. */
    LU_SCHEMA_PROPERTY_INT32 = 3,
    /** Int64Property. */
    LU_SCHEMA_PROPERTY_INT64 = 4,
    /** UInt16Property. */
    LU_SCHEMA_PROPERTY_UINT16 = 5,
    /** UInt32Property. */
    LU_SCHEMA_PROPERTY_UINT32 = 6,
    /** UInt64Property. */
    LU_SCHEMA_PROPERTY_UINT64 = 7,
    /** FloatProperty. */
    LU_SCHEMA_PROPERTY_FLOAT = 8,
    /** DoubleProperty. */
    LU_SCHEMA_PROPERTY_DOUBLE = 9,
    /** BoolProperty. */
    LU_SCHEMA_PROPERTY_BOOL = 10,
    /** ByteProperty. */
    LU_SCHEMA_PROPERTY_BYTE = 11,
    /** EnumProperty. */
    LU_SCHEMA_PROPERTY_ENUM = 12,
    /** NameProperty. */
    LU_SCHEMA_PROPERTY_NAME = 13,
    /** StrProperty. */
    LU_SCHEMA_PROPERTY_STR = 14,
    /** Utf8StrProperty. */
    LU_SCHEMA_PROPERTY_UTF8STR = 15,
    /** AnsiStrProperty. */
    LU_SCHEMA_PROPERTY_ANSISTR = 16,
    /** TextProperty. */
    LU_SCHEMA_PROPERTY_TEXT = 17,
    /** ObjectProperty. */
    LU_SCHEMA_PROPERTY_OBJECT = 18,
    /** WeakObjectProperty. */
    LU_SCHEMA_PROPERTY_WEAK_OBJECT = 19,
    /** LazyObjectProperty. */
    LU_SCHEMA_PROPERTY_LAZY_OBJECT = 20,
    /** InterfaceProperty. */
    LU_SCHEMA_PROPERTY_INTERFACE = 21,
    /** ClassProperty. */
    LU_SCHEMA_PROPERTY_CLASS = 22,
    /** SoftObjectProperty. */
    LU_SCHEMA_PROPERTY_SOFT_OBJECT = 23,
    /** SoftClassProperty. */
    LU_SCHEMA_PROPERTY_SOFT_CLASS = 24,
    /** StructProperty. */
    LU_SCHEMA_PROPERTY_STRUCT = 25,
    /** ArrayProperty. */
    LU_SCHEMA_PROPERTY_ARRAY = 26,
    /** SetProperty. */
    LU_SCHEMA_PROPERTY_SET = 27,
    /** OptionalProperty. */
    LU_SCHEMA_PROPERTY_OPTIONAL = 28,
    /** MapProperty. */
    LU_SCHEMA_PROPERTY_MAP = 29,
    /** DelegateProperty. */
    LU_SCHEMA_PROPERTY_DELEGATE = 30,
    /** MulticastInlineDelegateProperty. */
    LU_SCHEMA_PROPERTY_MULTICAST_INLINE_DELEGATE = 31,
    /** MulticastSparseDelegateProperty. */
    LU_SCHEMA_PROPERTY_MULTICAST_SPARSE_DELEGATE = 32,
    /** FieldPathProperty. */
    LU_SCHEMA_PROPERTY_FIELDPATH = 33,
    /** VerseClassProperty. */
    LU_SCHEMA_PROPERTY_VERSE_CLASS = 34,
    /** VerseStringProperty. */
    LU_SCHEMA_PROPERTY_VERSE_STRING = 35,
    /** VerseDynamicProperty. */
    LU_SCHEMA_PROPERTY_VERSE_DYNAMIC = 36,
    /** VCellProperty. */
    LU_SCHEMA_PROPERTY_VERSE_CELL = 37,
    /** VValueProperty. */
    LU_SCHEMA_PROPERTY_VERSE_VALUE = 38,
    /** VRestValueProperty. */
    LU_SCHEMA_PROPERTY_VERSE_REST_VALUE = 39
} lu_schema_property_kind;

/**
 * Metadata and field descriptor of one schema tree node.
 *
 * For field nodes, byte_offset/byte_size cover the complete serialized entry
 * from its type FName through the end of its body, extras and nested fields.
 * For metadata nodes they cover the key FName and encoded FString value pair.
 * Root byte_offset is zero and byte_size is the number of bytes consumed.
 * Object-family and class/struct/function extras expose their primary package
 * index in object_ref and any secondary reference (for example MetaClass on
 * ClassProperty/SoftClassProperty/VerseClassProperty) in secondary_object_ref.
 * Field nodes also expose the FField dummy-flags word and the metadata-presence
 * boolean, distinguishing a present empty metadata map from an absent map.
 * Name refs refer to the source package name table.
 */
typedef struct lu_schema_node_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Node kind (lu_schema_node_kind). */
    uint32_t kind;
    /** Node role (lu_schema_node_role). */
    uint32_t role;
    /** Decoded property kind (lu_schema_property_kind). */
    uint32_t property_kind;
    /** Parent node index or LU_SCHEMA_NO_INDEX for the root. */
    uint32_t parent_index;
    /** First child node index or LU_SCHEMA_NO_INDEX. */
    uint32_t first_child;
    /** Next sibling node index or LU_SCHEMA_NO_INDEX. */
    uint32_t next_sibling;
    /** Number of direct children. */
    uint32_t child_count;
    /** Number of top-level properties; meaningful for the root node. */
    uint32_t property_count;
    /** Node byte offset relative to the start of the decoded input. */
    uint64_t byte_offset;
    /** Node byte size relative to the start of the decoded input. */
    uint64_t byte_size;
    /** Field type FName for field nodes; zero otherwise. */
    lu_name_ref type_name;
    /** Field NamePrivate FName or metadata key FName. */
    lu_name_ref name;
    /** RepNotifyFunc FName for field nodes; zero otherwise. */
    lu_name_ref rep_notify_func;
    /** FieldPathProperty PropertyClass FName when present. */
    lu_name_ref field_path_property_class;
    /** Static array dimension count; zero for non-field nodes. */
    int32_t array_dim;
    /** Serialized element size; zero for non-field nodes. */
    int32_t element_size;
    /** PropertyFlags bitmask. */
    uint64_t property_flags;
    /** FField FlagsPrivateDummy serialized value (zero in unfiltered editor packages). */
    uint32_t field_flags_dummy;
    /** DefaultRepIndex compatibility field. */
    uint16_t default_rep_index;
    /** BlueprintReplicationCondition byte. */
    uint8_t blueprint_replication_condition;
    /** Nonzero when the FField metadata presence flag was set (even for an empty map). */
    uint8_t has_metadata;
    /** Nonzero when field_path_property_class is populated. */
    uint8_t has_field_path_property_class;
    /** Primary raw package index carried by the field. */
    int32_t object_ref;
    /** Nonzero when object_ref is populated (including explicit null zero). */
    uint8_t has_object_ref;
    /** BoolProperty FieldSize byte when has_bool_layout is set. */
    uint8_t bool_field_size;
    /** BoolProperty ByteOffset byte. */
    uint8_t bool_byte_offset;
    /** BoolProperty ByteMask byte. */
    uint8_t bool_byte_mask;
    /** BoolProperty FieldMask byte. */
    uint8_t bool_field_mask;
    /** BoolProperty BoolSize byte. */
    uint8_t bool_bool_size;
    /** BoolProperty NativeBool byte. */
    uint8_t bool_native_bool;
    /** Nonzero when the six BoolProperty layout bytes are populated. */
    uint8_t has_bool_layout;
    /** VerseClassProperty bRequiresConcrete flag. */
    uint8_t verse_requires_concrete;
    /** VerseClassProperty bRequiresCastable flag. */
    uint8_t verse_requires_castable;
    /** Nonzero when the VerseClassProperty flags are populated. */
    uint8_t has_verse_flags;
    /** Secondary raw package index (for example MetaClass). */
    int32_t secondary_object_ref;
    /** Nonzero when secondary_object_ref is populated (including null zero). */
    uint8_t has_secondary_object_ref;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_schema_node_info;

/**
 * Decodes a serialized UStruct/UClass schema property list.
 *
 * Reads a signed int32 PropertyCount followed by that many entries of an
 * FName field type and a complete FField/FProperty descriptor body with
 * type-specific extras and recursive SerializeSingleField values, using the
 * package byte order and name/import/export tables. Trailing input bytes after
 * the decoded list are permitted and out_consumed reports the exact consumed
 * byte count.
 *
 * The package must be an unfiltered editor package with metadata compiled in;
 * editor_metadata must be 1 (0 returns LU_ERROR_UNSUPPORTED_OPERATION). Counts
 * and reads are bounded by the input size, a 65536 node/field budget and 64
 * nesting levels. Unknown field type names, a null nested field type below a
 * top-level entry, malformed booleans, out-of-range name or package indices,
 * and truncated input fail without a partial list. On failure out_list and
 * out_consumed are unchanged. Release success with lu_schema_list_release.
 * The snapshot owns node metadata and metadata strings and may outlive the
 * package, but its name references require the original name table.
 *
 * @param package Package supplying byte order, names and table sizes.
 * @param data Serialized schema list bytes.
 * @param size Byte length of data.
 * @param editor_metadata Must be 1 to decode the editor metadata block.
 * @param out_list Receives the new list on success; unchanged on failure.
 * @param out_consumed Receives consumed bytes on success; unchanged on failure.
 * @param error Optional error output.
 * @return LU_OK or a public status code.
 */
LU_API lu_status lu_package_decode_schema_list(const lu_package* package, const uint8_t* data,
                                               size_t size, uint8_t editor_metadata,
                                               lu_schema_list** out_list, size_t* out_consumed,
                                               lu_error* error);

/**
 * Encodes a decoded schema property list back to the package wire format.
 *
 * Emits the same signed int32 PropertyCount, field type FNames, FField base,
 * metadata maps, FProperty base and per-type/nested extras that
 * lu_package_decode_schema_list consumes. The snapshot may include registered
 * external field extras; they are re-encoded from the decoded extra records.
 * Metadata FStrings retain their decoded ANSI or UTF-16 encoding. Byte order
 * follows the package. Unknown property kinds, invalid node links, cycles,
 * out-of-range name/package references, malformed booleans and entries
 * exceeding the same limits as decoding fail without producing output.
 *
 * @param package Package supplying byte order, names and table bounds.
 * @param list Schema list produced by decoding or schema resolution.
 * @param editor_metadata Must be 1 to emit the editor metadata block.
 * @param out_data Receives an allocated byte buffer on success; release with
 *        lu_buffer_release. Unchanged on failure.
 * @param out_size Receives the encoded byte length on success; unchanged on
 *        failure.
 * @param error Optional error output.
 * @return LU_OK or a public status code.
 */
LU_API lu_status lu_package_encode_schema_list(const lu_package* package,
                                               const lu_schema_list* list, uint8_t editor_metadata,
                                               uint8_t** out_data, size_t* out_size,
                                               lu_error* error);

/**
 * Returns the total number of schema nodes including the root, or zero for NULL.
 */
LU_API uint32_t lu_schema_list_node_count(const lu_schema_list* list);

/**
 * Copies one node descriptor by index. Output is unchanged on error.
 */
LU_API lu_status lu_schema_list_get_node(const lu_schema_list* list, uint32_t index,
                                         lu_schema_node_info* out, lu_error* error);

/**
 * Returns an owned string copy of a metadata node's FString value.
 *
 * The returned bytes are FString::to_utf8(): ANSI payload bytes are preserved
 * verbatim (including non-UTF-8 single-byte values), while UTF-16 payloads are
 * converted to UTF-8. The output is unchanged on error; release success with
 * lu_string_release.
 */
LU_API lu_status lu_schema_list_get_metadata_value(const lu_schema_list* list, uint32_t index,
                                                   lu_string* out, lu_error* error);

/**
 * Releases a schema list. NULL is accepted.
 */
LU_API void lu_schema_list_release(lu_schema_list* list);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_SCHEMA_SCHEMA_H */
