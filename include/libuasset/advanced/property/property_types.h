// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_TYPES_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_TYPES_H

#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Canonical value encoding family for a documented property type. */
typedef enum uasset_property_type_encoding {
    /** Unknown name or schema-only descriptor without a documented value encoding. */
    UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN = 0,
    /** Int8Property. */
    UASSET_PROPERTY_TYPE_ENCODING_INT8 = 1,
    /** Int16Property. */
    UASSET_PROPERTY_TYPE_ENCODING_INT16 = 2,
    /** IntProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_INT32 = 3,
    /** Int64Property. */
    UASSET_PROPERTY_TYPE_ENCODING_INT64 = 4,
    /** UInt16Property. */
    UASSET_PROPERTY_TYPE_ENCODING_UINT16 = 5,
    /** UInt32Property. */
    UASSET_PROPERTY_TYPE_ENCODING_UINT32 = 6,
    /** UInt64Property. */
    UASSET_PROPERTY_TYPE_ENCODING_UINT64 = 7,
    /** FloatProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_FLOAT = 8,
    /** DoubleProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_DOUBLE = 9,
    /** BoolProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_BOOL = 10,
    /** Plain ByteProperty without an enum child. */
    UASSET_PROPERTY_TYPE_ENCODING_BYTE = 11,
    /** ByteProperty with an enum type-tree child (8-byte FName value). */
    UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM = 12,
    /** EnumProperty (8-byte FName value). */
    UASSET_PROPERTY_TYPE_ENCODING_ENUM = 13,
    /** NameProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_NAME = 14,
    /** StrProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_STRING = 15,
    /** Utf8StrProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_UTF8_STRING = 16,
    /** AnsiStrProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_ANSI_STRING = 17,
    /** TextProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_TEXT = 18,
    /** ObjectProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_OBJECT_REFERENCE = 19,
    /** ClassProperty descriptor/alias for a strong class reference. */
    UASSET_PROPERTY_TYPE_ENCODING_CLASS_REFERENCE = 20,
    /** InterfaceProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_INTERFACE_REFERENCE = 21,
    /** WeakObjectProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_WEAK_OBJECT_REFERENCE = 22,
    /** LazyObjectProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_LAZY_OBJECT_REFERENCE = 23,
    /** SoftObjectProperty or its historical alias. */
    UASSET_PROPERTY_TYPE_ENCODING_SOFT_OBJECT_REFERENCE = 24,
    /** SoftClassProperty descriptor/alias for a soft class reference. */
    UASSET_PROPERTY_TYPE_ENCODING_SOFT_CLASS_REFERENCE = 25,
    /** StructProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_STRUCT = 26,
    /** ArrayProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_ARRAY = 27,
    /** SetProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_SET = 28,
    /** MapProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_MAP = 29,
    /** OptionalProperty or its legacy OptionProperty alias. */
    UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL = 30,
    /** DelegateProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_DELEGATE = 31,
    /** MulticastInlineDelegateProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_INLINE_DELEGATE = 32,
    /** MulticastSparseDelegateProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_SPARSE_DELEGATE = 33,
    /** FieldPathProperty. */
    UASSET_PROPERTY_TYPE_ENCODING_FIELD_PATH = 34
} uasset_property_type_encoding;

/** Classification of one stored property type name or descriptor class name. */
typedef struct uasset_property_type_name_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_property_type_encoding for the stored name. */
    uint32_t encoding;
    /** Static canonical tag type name, or NULL when unknown/schema-only. */
    const char* canonical_tag_name;
    /** Nonzero when the input is a documented canonical tag type name. */
    uint8_t is_tag_type_name;
    /** Nonzero when the input is a documented property descriptor class name. */
    uint8_t is_descriptor_name;
    /** Nonzero when the input is a documented historical alias. */
    uint8_t is_legacy_alias;
    /** Nonzero when a tagged value encoding is documented and usable. */
    uint8_t has_documented_value_encoding;
    /** Nonzero when the name is schema-only with no documented tagged value codec. */
    uint8_t is_schema_only;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_property_type_name_info;

/** Result of recursively validating one caller-supplied type descriptor tree. */
typedef struct uasset_property_type_descriptor_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Root uasset_property_type_encoding (BYTE_ENUM when root Byte has an enum child). */
    uint32_t encoding;
    /** Total descriptor nodes including the root. */
    uint32_t node_count;
    /** Maximum child depth; root-only descriptors report zero. */
    uint32_t max_depth;
    /** Nonzero when any descriptor class name or legacy alias was accepted. */
    uint8_t uses_alias;
    /** Nonzero when any schema-only name without a documented value codec appeared. */
    uint8_t uses_schema_only;
    /** Nonzero when every node has a documented value encoding. */
    uint8_t all_value_encodings_documented;
    /** Nonzero when the root ByteProperty carries an enum type-tree child. */
    uint8_t root_is_byte_backed_enum;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_property_type_descriptor_info;

/**
 * Classify a stored property type name or property descriptor class name.
 *
 * Recognizes the canonical tag type names from specification 12 section 3,
 * property descriptor class names (ClassProperty, SoftClassProperty and the
 * documented Verse schema-only names), and the historical aliases
 * AssetObjectProperty (soft object value encoding) and OptionProperty (legacy
 * optional alias with no specified value layout). Unknown names return UASSET_OK
 * with UNKNOWN encoding and zero flags. Invalid arguments return
 * UASSET_ERROR_INVALID_ARGUMENT and leave out unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_property_type_classify_name(const char* type_name,
                                                            uasset_property_type_name_info* out,
                                                            uasset_error* error);

/**
 * Recursively validate a caller-supplied property type descriptor tree.
 *
 * Applies the documented type-parameter arity and child roles: container and
 * optional descriptors carry their recursive inner types; MapProperty carries
 * key then value; modern EnumProperty carries a non-None enum path and an
 * integral underlying numeric descriptor; ByteProperty carries zero or one
 * non-None enum-path child (distinguishing plain byte from enum-backed byte);
 * StructProperty carries one or two opaque struct identity/GUID path children. Documented
 * descriptor class names and legacy aliases are accepted and reported through
 * uses_alias. Schema-only names (Verse descriptors and OptionProperty) are
 * accepted for classification with all_value_encodings_documented zero.
 * Unknown names return UASSET_ERROR_UNSUPPORTED_OPERATION. Invalid arguments or
 * malformed descriptor trees return UASSET_ERROR_INVALID_ARGUMENT. out is unchanged
 * on error. error may be NULL.
 */
UASSET_API uasset_status uasset_property_type_validate_descriptor(
    const uasset_value_type_desc* descriptor, uasset_property_type_descriptor_info* out,
    uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
