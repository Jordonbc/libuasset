// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_STRUCT_SERIALIZATION_H
#define LIBUASSET_ADVANCED_PROPERTY_STRUCT_SERIALIZATION_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Classified serialization form of one StructProperty value.
 *
 * The classification follows the documented native-serializer, untagged
 * binary (STRUCT_Immutable) and nested tagged decision order. It is derived
 * only from the stored tag, package versions and recognized stock struct
 * identity; payload bytes are never guessed or decoded by this API.
 */
typedef enum uasset_struct_serialization_mode {
    /** The stored tag and recognized identity do not determine a single form. */
    UASSET_STRUCT_SERIALIZATION_UNKNOWN = 0,
    /** A recognized native or direct stock serializer writes the value bytes. */
    UASSET_STRUCT_SERIALIZATION_NATIVE = 1,
    /** The value is a nested tagged property stream terminated by None. */
    UASSET_STRUCT_SERIALIZATION_TAGGED = 2,
    /** A caller-declared immutable schema selects untagged binary values. */
    UASSET_STRUCT_SERIALIZATION_BINARY = 3,
    /**
     * The modern binary/native flag is set, but the stored identity is not a
     * recognized native serializer. Custom native serializers and immutable
     * untagged binary values are indistinguishable from the tag alone.
     */
    UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY = 4
} uasset_struct_serialization_mode;

/**
 * Read-only classification snapshot for one StructProperty tag.
 *
 * Offsets are relative to the export payload, matching
 * uasset_tagged_property_info. When has_value_bytes is zero, value_offset and
 * value_size are zero. Stored tag bytes, including unknown flag bits, are
 * reported without modification and no native layout is decoded.
 */
typedef struct uasset_struct_serialization_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_struct_serialization_mode value. */
    uint32_t mode;
    /** Stored struct name reference when has_struct_name is nonzero. */
    uasset_name_ref struct_name;
    /** Stored modern StructProperty type-tree GUID child reference. */
    uasset_name_ref modern_guid_name;
    /** Export payload offset of the StructProperty tag. */
    uint64_t tag_offset;
    /** Serialized tag header byte count. */
    uint64_t tag_size;
    /** Export payload offset of the value region when has_value_bytes is nonzero. */
    uint64_t value_offset;
    /** Serialized value-region byte count when has_value_bytes is nonzero. */
    uint64_t value_size;
    /** Stored Size field, even for skipped serialization. */
    int32_t declared_size;
    /** Stored ArrayIndex, or zero when has_array_index is zero. */
    int32_t array_index;
    /** Stored legacy StructGuid bytes in native A, B, C, D word order. */
    uint8_t legacy_struct_guid[16];
    /** Nonzero when struct_name is meaningful. */
    uint8_t has_struct_name;
    /** Nonzero when modern_guid_name is meaningful. */
    uint8_t has_modern_guid;
    /** Nonzero when legacy_struct_guid holds a legacy tag StructGuid. */
    uint8_t has_legacy_struct_guid;
    /** Nonzero when array_index is meaningful. */
    uint8_t has_array_index;
    /** Nonzero when the tag carries a value region. */
    uint8_t has_value_bytes;
    /** Nonzero when the tag uses the modern complete-type encoding. */
    uint8_t modern;
    /** Uninterpreted modern tag flags byte; zero for legacy tags. */
    uint8_t tag_flags;
    /** Nonzero when the modern HasBinaryOrNativeSerialize (0x08) flag is set. */
    uint8_t has_binary_or_native_serialize;
    /** Nonzero when tag_flags contains undocumented bits. */
    uint8_t has_unknown_flags;
    /** Nonzero when the tag records skipped serialization. */
    uint8_t skipped_serialize;
    /** Nonzero when the identity is a recognized core stock struct identity. */
    uint8_t core_stock_identity;
    /** Nonzero when the recognized stock identity has a known native/direct form. */
    uint8_t known_native_serializer;
    /** Nonzero when the recognized stock identity is documented as tagged-only. */
    uint8_t known_tagged_only;
    /**
     * Nonzero when the existing immutable-schema decode gate accepts this tag:
     * legacy tags are accepted, while modern tags require the
     * HasBinaryOrNativeSerialize flag. This reports the tag gate, not the
     * selected serialization mode.
     */
    uint8_t immutable_schema_gate_open;
    /** Nonzero when decoding the selected value requires a resolved schema. */
    uint8_t schema_required;
    /** Nonzero when mode BINARY was selected from the caller's immutable declaration. */
    uint8_t selected_from_caller_schema;
} uasset_struct_serialization_info;

/**
 * Classifies one StructProperty tag without decoding its value bytes.
 *
 * The stream is parsed with the existing bounded tagged-stream reader. The
 * selected ordinal must be a non-terminator StructProperty. A recognized
 * modern core stock native serializer selected by HasBinaryOrNativeSerialize,
 * or a recognized legacy native stock identity, yields
 * UASSET_STRUCT_SERIALIZATION_NATIVE. A modern tag without the flag yields
 * UASSET_STRUCT_SERIALIZATION_TAGGED. A legacy recognized tagged-only stock
 * identity also yields UASSET_STRUCT_SERIALIZATION_TAGGED.
 *
 * When caller_declares_immutable_schema is nonzero, an otherwise unresolved
 * untagged struct is classified as UASSET_STRUCT_SERIALIZATION_BINARY only when
 * the immutable tag gate is open. Recognized native serializers take
 * precedence over immutable binary values. Unknown modern binary/native
 * tags without a caller immutable declaration yield
 * UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY; legacy unresolved identities
 * yield UASSET_STRUCT_SERIALIZATION_UNKNOWN. No custom native layout, immutable
 * field order, or unknown payload is inferred.
 *
 * @param package Non-NULL package handle supplying names and versions.
 * @param range Caller-verified tagged stream range in one export.
 * @param property_ordinal Zero-based property ordinal in the parsed stream.
 * @param caller_declares_immutable_schema Nonzero when a resolved immutable schema is available.
 * @param out Destination classification; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument, malformed or unresolved-schema error.
 */
UASSET_API uasset_status uasset_package_classify_struct_property(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, uint8_t caller_declares_immutable_schema,
    uasset_struct_serialization_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_STRUCT_SERIALIZATION_H */
