// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_variable.h"
#include "core/error.h"
#include "package/package.h"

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

/** Parsed caller-supplied object gate context. */
struct ObjectGateContext {
    /** Nonzero when loading a regenerating Blueprint. */
    bool legacy_regenerating_on_load = false;
    /** Nonzero when BGC CDO sparse class data is serializable. */
    bool sparse_class_data_serializable = false;
    /** Nonzero when the package has PKG_Cooked (sparse-data block condition). */
    bool sparse_class_data_cooked = false;
    /** Nonzero when BGC CDO sparse data is skipped. */
    bool sparse_class_data_skipped = false;
    /** Save-side nonzero when the class overrides archetype sparse class data. */
    bool sparse_class_data_overrides_archetype = false;
    /** Nonzero when resolved SparseClassDataStruct is missing/mismatched. */
    bool sparse_class_data_struct_unavailable = false;
    /** Nonzero when UUserDefinedStruct status is up to date. */
    bool user_defined_struct_status_up_to_date = false;
    /** Nonzero when UUserDefinedStruct skips Data for CDO/duplicate. */
    bool user_defined_struct_cdo_or_duplicate = false;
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
    /** Bytes consumed from trailing native tail by recognized fields. */
    std::uint64_t native_tail_consumed = 0U;
    /** Legacy UBlueprintCore discarded load bool presence/value. */
    bool has_legacy_discarded_bool = false;
    bool legacy_discarded_bool = false;
    /** Legacy SkeletonGeneratedClass ref presence/value. */
    bool has_legacy_skeleton = false;
    std::int32_t legacy_skeleton_ref = 0;
    /** Legacy GeneratedClass ref presence/value. */
    bool has_legacy_generated = false;
    std::int32_t legacy_generated_ref = 0;
    /** BGC CDO SparseClassDataStruct reference boundary. */
    bool has_sparse_class_struct_ref = false;
    std::int32_t sparse_class_struct_ref = 0;
    /** BGC CDO sparse class data boundary. */
    bool has_sparse_class_data = false;
    bool sparse_class_data_skipped = false;
    bool sparse_class_data_struct_unavailable = false;
    std::uint64_t sparse_class_data_offset = 0U;
    std::uint64_t sparse_class_data_size = 0U;
    /** UUserDefinedStruct Data tag boundary. */
    bool has_user_struct_data = false;
    bool user_struct_data_gate_satisfied = false;
    bool user_struct_data_skipped = false;
    bool user_struct_data_decoded = false;
    std::uint64_t user_struct_data_offset = 0U;
    std::uint64_t user_struct_data_size = 0U;
};

/**
 * Decodes one Blueprint-family export's reflected stream and specialized data.
 *
 * @param package Package supplying tables/versions.
 * @param export_index Export table index.
 * @param frame Private frame derived from authoritative export property discovery.
 * @param format Validated Blueprint format snapshot.
 * @param context Caller-supplied native-tail gate context.
 * @return Decoded snapshot or error.
 */
ValueResult<DecodedObject> decode_blueprint_object(const Package& package,
                                                   std::uint32_t export_index,
                                                   const blueprint_reflected::ReflectedFrame& frame,
                                                   const BlueprintFormat& format,
                                                   const ObjectGateContext& context);

} // namespace libuasset::blueprint_objects
