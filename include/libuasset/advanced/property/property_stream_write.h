#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_STREAM_WRITE_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_STREAM_WRITE_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One complete type-name tree node in preorder wire order. inner_count is the
 * number of immediate child nodes that follow in the same array. */
typedef struct uasset_property_type_node {
    /** Type-name or path FName reference in the target package name table. */
    uasset_name_ref name;
    /** Number of immediate child nodes; must be nonnegative and match the
     * supplied preorder node array. */
    int32_t inner_count;
} uasset_property_type_node;

/** Explicit description of one non-terminator property tag. Tags are emitted
 * using the target package's stored versions: modern complete-type-name tags
 * for UE5 >= 1012 and legacy flat tags for older stored versions. Both
 * representations may be supplied; only the generation selected by the stored
 * versions is emitted. Version-specific fields that cannot be represented by
 * the selected generation are refused. */
typedef struct uasset_property_tag_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_property_tag_desc). */
    uint32_t struct_size;
    /** Property name FName; must resolve in the target package name table. */
    uasset_name_ref name;

    /** Modern complete type-name tree in preorder wire order. Required when
     * the target package uses modern tags (UE5 >= 1012). */
    const uasset_property_type_node* type_nodes;
    /** Number of preorder nodes in type_nodes; zero for legacy-only input. */
    size_t type_node_count;

    /** Legacy flat Type FName; required when the target package uses legacy
     * tags (UE5 < 1012). */
    uasset_name_ref legacy_type;
    /** Legacy InnerType FName (Array/Set/Optional/Map) when has_legacy_inner_type. */
    uasset_name_ref legacy_inner_type;
    /** Legacy Map ValueType FName when has_legacy_value_type. */
    uasset_name_ref legacy_value_type;
    /** Legacy StructProperty StructName when has_legacy_struct_name. */
    uasset_name_ref legacy_struct_name;
    /** Legacy ByteProperty/EnumProperty EnumName when has_legacy_enum_name. */
    uasset_name_ref legacy_enum_name;
    /** Nonzero when legacy_struct_guid supplies the StructGuid. */
    uint8_t has_legacy_struct_guid;
    /** Legacy StructGuid bytes in native A, B, C, D uint32 word order. */
    uint8_t legacy_struct_guid[16];
    /** Nonzero when legacy_inner_type is supplied. */
    uint8_t has_legacy_inner_type;
    /** Nonzero when legacy_value_type is supplied. */
    uint8_t has_legacy_value_type;
    /** Nonzero when legacy_struct_name is supplied. */
    uint8_t has_legacy_struct_name;
    /** Nonzero when legacy_enum_name is supplied (None is allowed for
     * ByteProperty without an enum). */
    uint8_t has_legacy_enum_name;

    /** Modern tag flag byte. Zero derives the bits from the presence fields;
     * nonzero must exactly match them. Unknown bits 0x40..0xC0 are refused. */
    uint8_t flags;
    /** Nonzero when array_index is present (legacy always stores the field). */
    uint8_t has_array_index;
    /** Static array element index; must be nonnegative and zero when
     * has_array_index is zero. */
    int32_t array_index;
    /** Nonzero when property_guid is present. */
    uint8_t has_property_guid;
    /** Property GUID bytes in native A, B, C, D uint32 word order. */
    uint8_t property_guid[16];
    /** Nonzero when an extension block is emitted. */
    uint8_t has_extensions;
    /** Extension mask byte; bit 0 and unknown bits are refused. */
    uint8_t extension_mask;
    /** OverriddenPropertyOperation 0..6 when extension mask bit 0x02 is set. */
    uint8_t overridden_property_operation;
    /** Generic bool32 ExperimentalOverridableLogic (mask bit 0x02). */
    uint8_t experimental_overridable_logic;
    /** Generic bool32 ExperimentalExternalObjects (mask bit 0x04). */
    uint8_t experimental_external_objects;
    /** Nonzero for modern HasBinaryOrNativeSerialize; refused for legacy tags,
     * BoolProperty and SkippedSerialize tags. */
    uint8_t binary_or_native_serialize;
    /** Modern BoolTrue flag or legacy inline BoolProperty BoolVal. */
    uint8_t bool_true;
    /** Nonzero for modern SkippedSerialize; refused for legacy tags and
     * conflicts with bool/native flags. */
    uint8_t skipped_serialize;
} uasset_property_tag_desc;

/** One entry in a complete standalone tagged stream encoding. */
typedef struct uasset_property_stream_entry {
    /** Tag descriptor borrowed for the encode call only. */
    const uasset_property_tag_desc* tag;
    /** Bare value bytes borrowed for the encode call only. */
    const uint8_t* value;
    /** Byte length of value. */
    size_t value_size;
} uasset_property_stream_entry;

/** Complete tagged stream encoding request. */
typedef struct uasset_property_stream_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_property_stream_desc). */
    uint32_t struct_size;
    /** Nonzero for a UClass root stream; root class-control is emitted only for
     * class streams at stored UE5 >= 1011. Nested struct streams use zero. */
    uint8_t class_stream;
    /** Root class-control extension mask; only 0x00 or 0x02 are allowed. */
    uint8_t root_control_mask;
    /** Root OverriddenPropertyOperation 0..6 when the mask is 0x02. */
    uint8_t overridden_property_operation;
    /** Nonzero when the root operation byte is present (mask 0x02). */
    uint8_t has_overridden_operation;
    /** Ordered property entries; the None terminator is appended explicitly. */
    const uasset_property_stream_entry* entries;
    /** Number of entries in entries. */
    size_t entry_count;
} uasset_property_stream_desc;

/**
 * Encodes a complete modern or legacy property type-name tree.
 *
 * nodes is a preorder array of uasset_property_type_node; each node's inner_count
 * must equal the number of immediate children that follow, and all names must
 * resolve in package's name table. Output uses the package byte order and is
 * an independent buffer released with uasset_buffer_release. On failure both
 * outputs are untouched. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_property_type_tree(const uasset_package* package,
                                                      const uasset_property_type_node* nodes,
                                                      size_t node_count, uint8_t** out_data,
                                                      size_t* out_size, uasset_error* error);

/**
 * Encodes one property tag header (without value bytes).
 *
 * value_size is written into the Size field and must fit a signed 32-bit
 * integer; BoolProperty and SkippedSerialize tags require zero. The tag uses
 * the stored package version generation and byte order. Output is an
 * independent buffer released with uasset_buffer_release. On failure both outputs
 * are untouched. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_property_tag(const uasset_package* package,
                                                const uasset_property_tag_desc* descriptor,
                                                size_t value_size, uint8_t** out_data,
                                                size_t* out_size, uasset_error* error);

/**
 * Encodes a complete tagged property stream including root class-control when
 * applicable and the exact None terminator.
 *
 * Each entry's bare value is validated against its descriptor before emission.
 * The same validated-value contract as stream editing applies: built-in
 * scalar, FString, FName, tagged bool/skipped and authenticated container
 * leaves are accepted; extension codecs add their version-selected bare value
 * validation without changing tag framing. Output is an independent buffer
 * released with uasset_buffer_release. On failure both outputs are untouched.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_property_stream(const uasset_package* package,
                                                   const uasset_property_stream_desc* descriptor,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error);

/**
 * Replaces one whole top-level property tag and value in an export.
 *
 * Only an ordinary non-CDO exact native CoreUObject.Object export with
 * authoritative script offsets at byte zero and a lazy GUID marker directly
 * after the script consuming the payload is supported. Existing untouched
 * tags and payload bytes are preserved exactly. The supplied descriptor/value
 * follows the validated-value contract of uasset_package_encode_property_stream.
 * The package is mutated only if the existing writer preflight succeeds; on
 * failure the package is unchanged, no file is written, and existing outputs
 * are untouched. Rediscover ordinals after success. error may be NULL.
 */
UASSET_API uasset_status uasset_package_replace_tagged_property(uasset_package* package, uint32_t export_index,
                                                    uint32_t ordinal,
                                                    const uasset_property_tag_desc* descriptor,
                                                    const uint8_t* value, size_t value_size,
                                                    uasset_error* error);

/**
 * Inserts one top-level property tag and value at ordinal (0..entry_count).
 *
 * ordinal equal to the current non-terminator entry count inserts immediately
 * before None. Other frame, validation, transactional and ownership rules are
 * identical to uasset_package_replace_tagged_property. error may be NULL.
 */
UASSET_API uasset_status uasset_package_insert_tagged_property(uasset_package* package, uint32_t export_index,
                                                   uint32_t ordinal,
                                                   const uasset_property_tag_desc* descriptor,
                                                   const uint8_t* value, size_t value_size,
                                                   uasset_error* error);

/**
 * Removes one top-level property entry from an export.
 *
 * Other entries, root control, terminator, lazy GUID marker and all bytes
 * outside the export are preserved verbatim. Same frame and transactional
 * rules as uasset_package_replace_tagged_property apply. error may be NULL.
 */
UASSET_API uasset_status uasset_package_remove_tagged_property(uasset_package* package, uint32_t export_index,
                                                   uint32_t ordinal, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
