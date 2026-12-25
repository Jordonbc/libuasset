#ifndef LIBUASSET_ADVANCED_PROPERTY_ENUM_OBJECT_H
#define LIBUASSET_ADVANCED_PROPERTY_ENUM_OBJECT_H

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/property/property_lookup.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned read-only snapshot of a UEnum/UUserDefinedEnum class-family export.
 *
 * Only the generic object payload frame (script-property stream plus lazy
 * marker) and reflected tagged properties are exposed. Undocumented native
 * UEnum Names/member/enumerator fields are intentionally not decoded or
 * guessed; callers can access any reflected tagged property such as
 * DisplayNameMap through the generic lookup/value APIs when present.
 */
typedef struct lu_enum_object lu_enum_object;

/** Enum family inferred from the resolved class path. */
typedef enum lu_enum_object_class {
    /** Unresolved or unsupported enum class family. */
    LU_ENUM_OBJECT_UNKNOWN = 0,
    /** CoreUObject.Enum (or a class named Enum). */
    LU_ENUM_OBJECT_ENUM = 1,
    /** Engine.UserDefinedEnum (or a class named UserDefinedEnum). */
    LU_ENUM_OBJECT_USER_DEFINED = 2
} lu_enum_object_class;

/** Summary of one enum object export frame. */
typedef struct lu_enum_object_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_enum_object_class. */
    uint32_t class_kind;
    /** lu_object_payload_family from the generic frame. */
    uint32_t family;
    /** Raw stored export object flags. */
    uint32_t object_flags;
    /** Export class package index. */
    int32_t class_ref;
    /** Number of top-level reflected tagged properties. */
    uint32_t property_count;
    /** Export payload byte size. */
    uint64_t payload_size;
    /** Tagged script stream offset relative to payload. */
    uint64_t script_offset;
    /** Tagged script stream length. */
    uint64_t script_size;
    /** First opaque byte after framing known to the snapshot. */
    uint64_t native_tail_offset;
    /** Uninterpreted trailing byte count. */
    uint64_t native_tail_size;
    /** Lazy GUID words in native byte order. */
    uint32_t lazy_guid_words[4];
    /** Nonzero when a validated script block is present. */
    uint8_t has_script_block;
    /** Nonzero when a lazy marker is present. */
    uint8_t has_lazy_marker;
    /** Nonzero when the lazy marker carried a GUID. */
    uint8_t has_lazy_guid;
    /** Nonzero when the export carries the class-default-object flag. */
    uint8_t is_class_default_object;
    /** Reserved, zero. */
    uint8_t reserved[4];
} lu_enum_object_info;

/** One reflected tagged property of an enum object. */
typedef struct lu_enum_object_property_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based non-terminating tag ordinal. */
    uint32_t property_ordinal;
    /** Declared tag value Size field. */
    int32_t declared_size;
    /** Effective static ArrayIndex (stored value or zero). */
    int32_t array_index;
    /** Serialized property name FName. */
    lu_name_ref name;
    /** Serialized root type FName. */
    lu_name_ref root_type;
    /** Tag offset relative to the export payload. */
    uint64_t tag_offset;
    /** Tag header byte length. */
    uint64_t tag_size;
    /** Value region offset relative to the export payload. */
    uint64_t value_offset;
    /** Value region byte length. */
    uint64_t value_size;
    /** Stored PropertyGuid bytes when has_property_guid is nonzero. */
    uint8_t property_guid[16];
    /** Nonzero when the tag carried an ArrayIndex field. */
    uint8_t has_array_index;
    /** Nonzero when the tag carried a PropertyGuid field. */
    uint8_t has_property_guid;
    /** Nonzero when the tag is a SkippedSerialize marker. */
    uint8_t skipped_serialize;
    /** Nonzero when the tag carries a value byte region. */
    uint8_t has_value_bytes;
    /** Reserved, zero. */
    uint8_t reserved[4];
} lu_enum_object_property_info;

/**
 * Decodes one UEnum/UUserDefinedEnum class-family export's generic frame and
 * reflected tagged property metadata.
 *
 * Resolved class paths whose final class name is Enum or UserDefinedEnum are
 * accepted (for example /Script/CoreUObject.Enum or
 * /Script/Engine.UserDefinedEnum). Native enum byte layouts are not decoded.
 * On failure *out_object is unchanged. Release success with
 * lu_enum_object_release. error may be NULL.
 */
LU_API lu_status lu_package_decode_enum_object(const lu_package* package, uint32_t export_index,
                                               lu_enum_object** out_object, lu_error* error);

/** Copies the enum object summary. out is unchanged on error. */
LU_API lu_status lu_enum_object_get_info(const lu_enum_object* object,
                                         lu_enum_object_info* out_info, lu_error* error);

/** Copies the resolved class path text (UTF-8). */
LU_API lu_status lu_enum_object_get_class_path(const lu_enum_object* object, lu_string* out,
                                               lu_error* error);

/** Returns the number of reflected tagged properties. */
LU_API uint32_t lu_enum_object_property_count(const lu_enum_object* object);

/** Copies one reflected property descriptor by ordinal. */
LU_API lu_status lu_enum_object_get_property(const lu_enum_object* object, uint32_t ordinal,
                                             lu_enum_object_property_info* out, lu_error* error);

/**
 * Looks up a reflected tagged property by identity (name/PropertyGuid/type
 * root/ArrayIndex) using the generic lookup helper. The lookup result can be
 * decoded with lu_property_lookup_result_decode_value.
 */
LU_API lu_status lu_enum_object_lookup_properties(const lu_package* package,
                                                  const lu_enum_object* object,
                                                  const lu_property_lookup_key* key,
                                                  lu_property_lookup_result** out_result,
                                                  lu_error* error);

/** Decodes one reflected property's semantic value by property ordinal. */
LU_API lu_status lu_enum_object_decode_property_value(const lu_package* package,
                                                      const lu_enum_object* object,
                                                      uint32_t property_ordinal,
                                                      lu_property_value** out_value,
                                                      lu_error* error);

/** Releases an enum object snapshot. NULL is accepted. */
LU_API void lu_enum_object_release(lu_enum_object* object);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_ENUM_OBJECT_H */
