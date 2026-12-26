#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One decoded UAnimBlueprint Groups entry: FName Name + FLinearColor Color. */
typedef struct uasset_blueprint_anim_group {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored group name reference. */
    uasset_name_ref name;
    /** Resolved group name text. */
    uasset_string name_text;
    /** Stored RGBA color components. */
    float rgba[4];
    /** Nonzero when the Name field was present. */
    uint8_t has_name;
    /** Nonzero when the Color field was present. */
    uint8_t has_color;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_anim_group;

/** Releases owned strings in an animation group and zeroes it. */
UASSET_API void uasset_blueprint_anim_group_release(uasset_blueprint_anim_group* value);

/** Returns the number of decoded Groups entries for an AnimBlueprint. */
UASSET_API uint32_t uasset_blueprint_object_anim_group_count(const uasset_blueprint_object* object);

/** Copies one Groups entry. Release with uasset_blueprint_anim_group_release. */
UASSET_API uasset_status uasset_blueprint_object_get_anim_group(const uasset_blueprint_object* object,
                                                    uint32_t index, uasset_blueprint_anim_group* out,
                                                    uasset_error* error);

/** One decoded UUserDefinedEnum DisplayNameMap entry (FName -> materialized FText). */
typedef struct uasset_blueprint_display_name_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored enumerator FName key reference. */
    uasset_name_ref name;
    /** Resolved key name text. */
    uasset_string name_text;
    /** Materialized display text when has_display_text is nonzero. */
    uasset_string display_text;
    /** Nonzero when the map value was present. */
    uint8_t has_value;
    /** Nonzero when FText display text was materialized. */
    uint8_t has_display_text;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_display_name_entry;

/** Releases owned strings in a display-name entry and zeroes it. */
UASSET_API void uasset_blueprint_display_name_entry_release(uasset_blueprint_display_name_entry* value);

/** Returns the number of DisplayNameMap entries on a UserDefinedEnum. */
UASSET_API uint32_t uasset_blueprint_object_display_name_count(const uasset_blueprint_object* object);

/** Copies one DisplayNameMap entry. */
UASSET_API uasset_status uasset_blueprint_object_get_display_name(const uasset_blueprint_object* object,
                                                      uint32_t index,
                                                      uasset_blueprint_display_name_entry* out,
                                                      uasset_error* error);

/** One decoded UUserDefinedStruct PropertyIDs entry ({FGuid, FName}). */
typedef struct uasset_blueprint_property_id_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored property name reference. */
    uasset_name_ref name;
    /** Resolved property name text. */
    uasset_string name_text;
    /** Stored property GUID bytes in little-endian word order. */
    uint8_t guid[16];
    /** Nonzero when the GUID field was present. */
    uint8_t has_guid;
    /** Nonzero when the name field was present. */
    uint8_t has_name;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_blueprint_property_id_entry;

/** Releases owned strings in a property-id entry and zeroes it. */
UASSET_API void uasset_blueprint_property_id_entry_release(uasset_blueprint_property_id_entry* value);

/** Returns the number of PropertyIDs entries on a UserDefinedStruct. */
UASSET_API uint32_t uasset_blueprint_object_property_id_count(const uasset_blueprint_object* object);

/** Copies one PropertyIDs entry. */
UASSET_API uasset_status uasset_blueprint_object_get_property_id(const uasset_blueprint_object* object,
                                                     uint32_t index,
                                                     uasset_blueprint_property_id_entry* out,
                                                     uasset_error* error);

/**
 * Returns the decoded element count of an array-like reflected field (for
 * example Widget Blueprint Bindings/Animations). Scalar or absent fields
 * return a count of zero with UASSET_OK when the field is structurally absent.
 */
UASSET_API uasset_status uasset_blueprint_object_field_array_count(const uasset_blueprint_object* object,
                                                       uint32_t field_id, uint32_t* out_count,
                                                       uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H */
