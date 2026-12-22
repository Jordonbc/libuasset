#pragma once

#include <cstdint>
#include <vector>

#include "blueprint_decode.h"
#include "blueprint_reflected.h"
#include "blueprint_variable.h"
#include "error.h"
#include "package.h"

namespace libuasset::blueprint_objects {

/** One decoded variable collection (NewVariables or GeneratedVariables). */
struct VariableCollection {
    /** True when the reflected field was present (even if empty). */
    bool present = false;
    /** Decoded variable entries in wire order. */
    std::vector<blueprint_variable::DecodedVariable> entries;
};

/** One decoded UAnimBlueprint Groups entry. */
struct AnimGroupEntry {
    /** Stored Name reference. */
    NameRef name{};
    /** Resolved Name text. */
    std::string name_text;
    /** Stored linear color RGBA components. */
    float rgba[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    /** Presence flags. */
    bool has_name = false;
    bool has_color = false;
};

/** One decoded UUserDefinedEnum DisplayNameMap entry. */
struct DisplayNameEntry {
    /** Stored key name reference. */
    NameRef name{};
    /** Resolved key text. */
    std::string name_text;
    /** Materialized display text. */
    std::string display_text;
    /** Presence flags. */
    bool has_value = false;
    bool has_text = false;
};

/** One decoded UUserDefinedStruct PropertyIDs entry. */
struct PropertyIdEntry {
    /** Stored GUID. */
    Guid guid{};
    /** Stored name reference. */
    NameRef name{};
    /** Resolved name text. */
    std::string name_text;
    /** Presence flags. */
    bool has_guid = false;
    bool has_name = false;
};

/** Complete decoded Blueprint-family object snapshot. */
struct DecodedObject {
    /** Generic reflected object model. */
    blueprint_reflected::ReflectedObject reflected;
    /** NewVariables collection. */
    VariableCollection new_variables;
    /** GeneratedVariables collection. */
    VariableCollection generated_variables;
    /** WidgetVariableNameToGuidMap entries. */
    std::vector<blueprint_reflected::GuidMapEntry> widget_variable_guids;
    /** Decoded AnimBlueprint Groups entries. */
    std::vector<AnimGroupEntry> anim_groups;
    /** Decoded UserDefinedEnum DisplayNameMap entries. */
    std::vector<DisplayNameEntry> display_names;
    /** Decoded UserDefinedStruct PropertyIDs entries. */
    std::vector<PropertyIdEntry> property_ids;
};

/**
 * Decodes one Blueprint-family export's reflected stream and specialized data.
 *
 * @param package Package supplying tables/versions.
 * @param export_index Export table index.
 * @param frame Frame returned by lu_package_read_export_properties.
 * @param format Validated Blueprint format snapshot.
 * @return Decoded snapshot or error.
 */
ValueResult<DecodedObject> decode_blueprint_object(const Package& package,
                                                   std::uint32_t export_index,
                                                   const lu_object_property_frame& frame,
                                                   const BlueprintFormat& format);

} // namespace libuasset::blueprint_objects
