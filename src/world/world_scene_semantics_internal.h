// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/property_values.h"
#include "world/world_scene_semantics.h"

namespace libuasset::scene_semantics_detail {

/** Strict decoder section name shared by world scene semantics errors. */
inline constexpr const char* GSection = GWorldSceneSemanticsSection;

/** Standard property type names shared by strict field decoders. */
inline constexpr std::string_view GBoolProperty = "BoolProperty";
inline constexpr std::string_view GNameProperty = "NameProperty";

/**
 * Builds a classified error in the shared world scene semantics section.
 *
 * @param category Error category.
 * @param message Diagnostic message text.
 * @return Classified error.
 */
Error fail(ErrorCategory category, std::string message);

/**
 * Returns the root node of a decoded property value.
 *
 * @param value Decoded value.
 * @return Pointer to the root node or a malformed-property error.
 */
ValueResult<const DecodedValueNode*> value_root_node(const DecodedPropertyValue& value);

/**
 * Decodes one exact top-level value region, requiring full byte consumption.
 *
 * @param package Source package.
 * @param tag Top-level tagged field.
 * @param value_bytes Exact value bytes of the field.
 * @return Decoded value or a classified error.
 */
ValueResult<DecodedPropertyValue> decode_exact_value(const Package& package,
                                                     const TaggedPropertyTag& tag,
                                                     std::span<const std::uint8_t> value_bytes);

/**
 * Validates an exact BoolProperty or NameProperty type tree.
 *
 * @param package Source package.
 * @param tag Top-level tagged field.
 * @param expected Expected leaf property type name.
 * @return Status of the type tree validation.
 */
Status validate_leaf_type(const Package& package, const TaggedPropertyTag& tag,
                          std::string_view expected);

/**
 * Validates a StructProperty type tree for one stock CoreUObject struct family.
 *
 * @param package Source package.
 * @param tag Top-level tagged field.
 * @param allowed_names Accepted struct identity names.
 * @param out_name Resolved struct identity name.
 * @return Status of the type tree validation.
 */
Status validate_stock_struct_type(const Package& package, const TaggedPropertyTag& tag,
                                  std::span<const std::string_view> allowed_names,
                                  std::string& out_name);

/**
 * Decodes exact named numeric axes of a stock vector/rotator/quaternion struct.
 *
 * @param value Decoded struct value.
 * @param expected_struct Expected struct identity name.
 * @param expected_axes Ordered axis property names.
 * @param out Output numeric axes, up to four entries.
 * @return Status of the axis decoding.
 */
Status decode_struct_axes(const DecodedPropertyValue& value, const std::string& expected_struct,
                          std::span<const std::string_view> expected_axes, double out[4]);

/**
 * Reads one strict top-level tag by exact resolved name.
 *
 * @param frame Export property frame.
 * @param package Source package.
 * @param wanted Wanted resolved field name.
 * @param found Whether the field was found.
 * @param tag Found tag pointer; null when absent.
 * @param value_bytes Exact value bytes for the found field.
 * @return Status of locating the field.
 */
Status find_strict_tag(const ExportPropertyFrame& frame, const Package& package,
                       std::string_view wanted, bool& found, const TaggedPropertyTag*& tag,
                       std::span<const std::uint8_t>& value_bytes);

/**
 * Decodes an ArrayProperty<ObjectProperty> into validated raw package indices.
 *
 * @param package Source package.
 * @param tag Top-level array tagged field.
 * @param value_bytes Exact value bytes of the field.
 * @param out Decoded raw package indices.
 * @return Status of the array decoding.
 */
Status decode_object_ref_array(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes,
                               std::vector<std::int32_t>& out);

/**
 * Reads one strict top-level ObjectProperty value and classifies its reference.
 *
 * @param package Source package.
 * @param tag Top-level object tagged field.
 * @param value_bytes Exact value bytes of the field.
 * @param out_ref Decoded raw package index.
 * @return Status of the field decoding.
 */
Status decode_object_ref_field(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes, std::int32_t& out_ref);

} // namespace libuasset::scene_semantics_detail
