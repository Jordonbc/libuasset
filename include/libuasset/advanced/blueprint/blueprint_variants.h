#ifndef LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H
#define LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One decoded UAnimBlueprint Groups entry: FName Name + FLinearColor Color. */
typedef struct lu_blueprint_anim_group {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored group name reference. */
    lu_name_ref name;
    /** Resolved group name text. */
    lu_string name_text;
    /** Stored RGBA color components. */
    float rgba[4];
    /** Nonzero when the Name field was present. */
    uint8_t has_name;
    /** Nonzero when the Color field was present. */
    uint8_t has_color;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} lu_blueprint_anim_group;

/** Releases owned strings in an animation group and zeroes it. */
LU_API void lu_blueprint_anim_group_release(lu_blueprint_anim_group* value);

/** Returns the number of decoded Groups entries for an AnimBlueprint. */
LU_API uint32_t lu_blueprint_object_anim_group_count(const lu_blueprint_object* object);

/** Copies one Groups entry. Release with lu_blueprint_anim_group_release. */
LU_API lu_status lu_blueprint_object_get_anim_group(const lu_blueprint_object* object,
                                                    uint32_t index, lu_blueprint_anim_group* out,
                                                    lu_error* error);

/** One decoded UUserDefinedEnum DisplayNameMap entry (FName -> materialized FText). */
typedef struct lu_blueprint_display_name_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored enumerator FName key reference. */
    lu_name_ref name;
    /** Resolved key name text. */
    lu_string name_text;
    /** Materialized display text when has_display_text is nonzero. */
    lu_string display_text;
    /** Nonzero when the map value was present. */
    uint8_t has_value;
    /** Nonzero when FText display text was materialized. */
    uint8_t has_display_text;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} lu_blueprint_display_name_entry;

/** Releases owned strings in a display-name entry and zeroes it. */
LU_API void lu_blueprint_display_name_entry_release(lu_blueprint_display_name_entry* value);

/** Returns the number of DisplayNameMap entries on a UserDefinedEnum. */
LU_API uint32_t lu_blueprint_object_display_name_count(const lu_blueprint_object* object);

/** Copies one DisplayNameMap entry. */
LU_API lu_status lu_blueprint_object_get_display_name(const lu_blueprint_object* object,
                                                      uint32_t index,
                                                      lu_blueprint_display_name_entry* out,
                                                      lu_error* error);

/** One decoded UUserDefinedStruct PropertyIDs entry ({FGuid, FName}). */
typedef struct lu_blueprint_property_id_entry {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored property name reference. */
    lu_name_ref name;
    /** Resolved property name text. */
    lu_string name_text;
    /** Stored property GUID bytes in little-endian word order. */
    uint8_t guid[16];
    /** Nonzero when the GUID field was present. */
    uint8_t has_guid;
    /** Nonzero when the name field was present. */
    uint8_t has_name;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} lu_blueprint_property_id_entry;

/** Releases owned strings in a property-id entry and zeroes it. */
LU_API void lu_blueprint_property_id_entry_release(lu_blueprint_property_id_entry* value);

/** Returns the number of PropertyIDs entries on a UserDefinedStruct. */
LU_API uint32_t lu_blueprint_object_property_id_count(const lu_blueprint_object* object);

/** Copies one PropertyIDs entry. */
LU_API lu_status lu_blueprint_object_get_property_id(const lu_blueprint_object* object,
                                                     uint32_t index,
                                                     lu_blueprint_property_id_entry* out,
                                                     lu_error* error);

/**
 * Returns the decoded element count of an array-like reflected field (for
 * example Widget Blueprint Bindings/Animations). Scalar or absent fields
 * return a count of zero with LU_OK when the field is structurally absent.
 */
LU_API lu_status lu_blueprint_object_field_array_count(const lu_blueprint_object* object,
                                                       uint32_t field_id, uint32_t* out_count,
                                                       lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_BLUEPRINT_BLUEPRINT_VARIANTS_H */
