#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A caller-identified tagged stream in one export. The library never scans
 * native/opaque data for potential tags. Offset is relative to the export
 * payload; length includes exactly the tagged stream and its None terminator.
 * Set class_stream to 1 only for a root class stream, otherwise 0. Use the
 * export's script serialization offsets when they bound the tagged stream. */
typedef struct uasset_tagged_stream_range {
    uint64_t offset;
    uint64_t length;
    uint32_t export_index;
    uint8_t class_stream;
} uasset_tagged_stream_range;

/** Immutable snapshot of top-level tag metadata, not property values. */
typedef struct uasset_tagged_property_list uasset_tagged_property_list;

/** Snapshot for one top-level tag. All offsets are relative to the export
 * payload, not the package or the start of the tagged stream. The name and
 * root type refer to the source package's name table. Match both components
 * of name, and distinguish array elements using array_index. Duplicate tags
 * are retained as separate ordinals; there is no implicit first-match rule. */
typedef struct uasset_tagged_property_info {
    uint32_t struct_size;
    uasset_name_ref name;
    /** Root type name: modern type-tree root or legacy flat Type name. */
    uasset_name_ref root_type;
    uint64_t tag_offset;
    uint64_t tag_size;
    /** When has_value_bytes is zero, both value_offset and value_size are zero. */
    uint64_t value_offset;
    uint64_t value_size;
    /** Size field as stored in the tag, even when serialization was skipped. */
    int32_t declared_size;
    /** Index is zero when has_array_index is zero. */
    int32_t array_index;
    uint8_t has_array_index;
    uint8_t has_value_bytes;
    uint8_t modern;
    /** Uninterpreted modern tag flags byte; zero for legacy tags. */
    uint8_t flags;
    uint8_t skipped_serialize;
    uint8_t binary_or_native_serialize;
    uint8_t has_unknown_flags;
    /** True flag/inline byte. Does not indicate a BoolProperty on its own. */
    uint8_t bool_true;
    /** Nonzero when the tag carried a PropertyGuid. */
    uint8_t has_property_guid;
    /** PropertyGuid bytes in native A, B, C, D word order when present. */
    uint8_t property_guid[16];
    /** Nonzero when the tag carried a PropertyExtensions block. */
    uint8_t has_tag_extensions;
    /** Stored extension mask when has_tag_extensions is nonzero. */
    uint8_t extension_mask;
    /** Nonzero when OverridableInformation was present. */
    uint8_t has_overridable_information;
    /** Stored OverriddenPropertyOperation when present. */
    uint8_t overridden_property_operation;
    /** Nonzero when ExperimentalOverridableLogic was enabled. */
    uint8_t experimental_overridable_logic;
    /** Nonzero when HasExternalsObjects was present. */
    uint8_t has_external_objects;
    /** Nonzero when ExperimentalExternalObjects was enabled. */
    uint8_t experimental_external_objects;
    /** Export-payload offset of the extension block mask byte when present. */
    uint64_t extension_offset;
    /** Complete extension block byte size including the mask byte when present. */
    uint64_t extension_size;
    /** Export-payload offset immediately after the extension mask byte when present. */
    uint64_t extension_payload_offset;
    /** Extension payload byte size excluding the mask byte when present. */
    uint64_t extension_payload_size;
    /** Nonzero when the legacy tag carried an InnerType name extra. */
    uint8_t has_legacy_inner_type;
    /** Nonzero when the legacy MapProperty tag carried a ValueType name extra. */
    uint8_t has_legacy_value_type;
    /** Nonzero when the legacy StructProperty tag carried a StructName extra. */
    uint8_t has_legacy_struct_name;
    /** Nonzero when the legacy StructProperty tag carried a StructGuid extra. */
    uint8_t has_legacy_struct_guid;
    /** Nonzero when the legacy ByteProperty/EnumProperty tag carried an EnumName extra. */
    uint8_t has_legacy_enum_name;
    /** Nonzero when the legacy BoolProperty tag carried an inline BoolVal byte. */
    uint8_t has_legacy_bool_value;
    /** Legacy BoolProperty inline BoolVal when has_legacy_bool_value is nonzero. */
    uint8_t legacy_bool_value;
    /** Reserved padding; zero. */
    uint8_t reserved_legacy;
    /** Legacy Array/Set/Optional/Map inner/key type name when has_legacy_inner_type. */
    uasset_name_ref legacy_inner_type;
    /** Legacy Map value type name when has_legacy_value_type. */
    uasset_name_ref legacy_value_type;
    /** Legacy StructProperty struct type name when has_legacy_struct_name. */
    uasset_name_ref legacy_struct_name;
    /** Legacy EnumName when has_legacy_enum_name. */
    uasset_name_ref legacy_enum_name;
    /** Legacy StructGuid bytes in native A, B, C, D word order when present. */
    uint8_t legacy_struct_guid[16];
} uasset_tagged_property_info;

/** Parse the entire caller-supplied stream and enumerate non-terminating tags
 * in wire order. Known-framed unsupported types are listed as metadata, not
 * decoded. Invalid ranges, truncated tags, and layouts with indeterminate
 * framing fail without returning a partial list. On error, out_list is
 * unchanged. On success, release the returned list with
 * uasset_tagged_property_list_release. The list owns its metadata and can outlive
 * the package, but its name references require the original name table.
 * Rediscover after changing the export layout before using saved ordinals or
 * offsets. error may be NULL. */
UASSET_API uasset_status uasset_package_read_tagged_properties(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uasset_tagged_property_list** out_list,
                                                   uasset_error* error);

/** Number of recorded tags, excluding None. Returns zero for NULL. */
UASSET_API uint32_t uasset_tagged_property_list_count(const uasset_tagged_property_list* list);

/** Fetch metadata by zero-based ordinal; the ordinal is also accepted by
 * numeric property access on the original stream. Out remains unchanged on
 * error. error may be NULL. To resolve names use uasset_package_resolve_name;
 * payload slices are available via uasset_package_get_export_payload. */
UASSET_API uasset_status uasset_tagged_property_list_get(const uasset_tagged_property_list* list, uint32_t ordinal,
                                             uasset_tagged_property_info* out, uasset_error* error);

/** Decoded root class-control metadata for one tagged property stream. */
typedef struct uasset_tagged_root_control_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the stream began with a root class-control byte. */
    uint8_t has_root_class_control;
    /** Stored root class-control mask byte when present. */
    uint8_t control_mask;
    /** Nonzero when OverriddenPropertyOperation followed the mask. */
    uint8_t has_overridden_operation;
    /** Stored root OverriddenPropertyOperation when present. */
    uint8_t overridden_property_operation;
    /** Export-payload offset of the root class-control byte when present. */
    uint64_t offset;
    /** Byte length of the root class-control prefix (1 or 2), or zero when absent. */
    uint64_t size;
} uasset_tagged_root_control_info;

/**
 * Copies root class-control metadata for a decoded tagged property list.
 *
 * A stream without the root class-control byte reports
 * has_root_class_control == 0 and offset/size zero; a present zero mask reports
 * has_root_class_control == 1 with size 1. Offset is relative to the export
 * payload, matching tag and value offsets in uasset_tagged_property_info. Outputs
 * are unchanged on error. error may be NULL.
 */
UASSET_API uasset_status uasset_tagged_property_list_get_root_control(const uasset_tagged_property_list* list,
                                                          uasset_tagged_root_control_info* out,
                                                          uasset_error* error);

/** Index sentinel for an absent parent, first child or next sibling type node. */
#define UASSET_TAGGED_TYPE_NO_INDEX UINT32_MAX

/** One preorder node of a decoded complete modern type-name tree. */
typedef struct uasset_tagged_type_node_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Type-name or path FName reference in the source package name table. */
    uasset_name_ref name;
    /** Stored InnerCount (number of immediate child nodes). */
    int32_t inner_count;
    /** Parent node index, or UASSET_TAGGED_TYPE_NO_INDEX for the root. */
    uint32_t parent_index;
    /** First child node index in preorder, or UASSET_TAGGED_TYPE_NO_INDEX. */
    uint32_t first_child;
    /** Next sibling node index in preorder, or UASSET_TAGGED_TYPE_NO_INDEX. */
    uint32_t next_sibling;
    /** Zero-based nesting depth within this tag's type-name tree. */
    uint32_t depth;
} uasset_tagged_type_node_info;

/**
 * Returns the number of preorder nodes in one tag's decoded complete type-name
 * tree. Legacy tags and invalid/NULL list or ordinal inputs return zero.
 */
UASSET_API uint32_t uasset_tagged_property_list_type_node_count(const uasset_tagged_property_list* list,
                                                        uint32_t ordinal);

/**
 * Copies one preorder type-name node for a decoded modern tag.
 *
 * node_index is zero-based preorder index; the root is index 0. Nodes expose
 * the serialized Name reference and InnerCount plus parent/first-child/next-
 * sibling indices and nesting depth. Legacy tags carry no complete type-name
 * tree and have zero nodes. Invalid arguments or indices leave out unchanged
 * and return UASSET_ERROR_INVALID_ARGUMENT; error may be NULL.
 */
UASSET_API uasset_status uasset_tagged_property_list_get_type_node(const uasset_tagged_property_list* list,
                                                       uint32_t ordinal, uint32_t node_index,
                                                       uasset_tagged_type_node_info* out,
                                                       uasset_error* error);

/** Release a list created by the library. NULL is accepted. */
UASSET_API void uasset_tagged_property_list_release(uasset_tagged_property_list* list);

/**
 * Number of non-fatal semantic diagnostics recorded for a property list, such
 * as duplicate property identities (same Name FName and effective ArrayIndex),
 * duplicate stored PropertyGuid values, unknown tag flag bits or negative
 * ArrayIndex validation errors. Zero for NULL.
 */
UASSET_API uint32_t uasset_tagged_property_list_diagnostic_count(const uasset_tagged_property_list* list);

/**
 * Copy one property-list diagnostic, mirroring the package diagnostic
 * accessor. The output message is released with uasset_string_release on success.
 * out_severity and out_message are required; severity can be warning or error
 * (for example negative ArrayIndex); out is unchanged on error. error may be
 * NULL.
 */
UASSET_API uasset_status uasset_tagged_property_list_get_diagnostic(const uasset_tagged_property_list* list,
                                                        uint32_t index, uasset_severity* out_severity,
                                                        uasset_string* out_message, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
