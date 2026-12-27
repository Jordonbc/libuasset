// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_geometry_codec.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/wire_bits.h"
#include "property/tagged_stock_struct.h"

namespace libuasset::property_detail {
namespace {

constexpr const char* GBoundsSection = "tagged-bounds";
constexpr const char* GTransformSection = "tagged-transform";
constexpr const char* GFloatSection = "float-struct";
constexpr const char* GBox2DName = "Box2D";
constexpr const char* GBox2fName = "Box2f";
constexpr const char* GVector2DName = "Vector2D";
constexpr const char* GVector2fName = "Vector2f";
constexpr const char* GBoxSphereBoundsName = "BoxSphereBounds";
constexpr const char* GBoxSphereBounds3fName = "BoxSphereBounds3f";
constexpr const char* GVectorName = "Vector";
constexpr const char* GVector3fName = "Vector3f";
constexpr const char* GMinName = "Min";
constexpr const char* GMaxName = "Max";
constexpr const char* GOriginName = "Origin";
constexpr const char* GBoxExtentName = "BoxExtent";
constexpr const char* GSphereRadiusName = "SphereRadius";
constexpr const char* GFloatPropertyName = "FloatProperty";
constexpr const char* GDoublePropertyName = "DoubleProperty";
constexpr std::uint32_t GBinary32 = 4U;
constexpr std::uint32_t GBinary64 = 8U;

/** One parsed tagged stream anchored at its absolute export payload offset. */
struct LocatedStream {
    std::span<const std::uint8_t> payload;
    TaggedPropertyStream stream;
    std::uint64_t offset = 0U;
    std::uint32_t export_index = 0U;
    const TaggedPropertyTag* tag = nullptr;
};

/** Maps one stock transform member name to its presence bit and native codecs. */
struct TransformField {
    std::string_view name;
    std::uint32_t member;
    std::string_view stock_type;
    std::string_view float_type;
    FloatStructKind stock_kind;
    FloatStructKind float_kind;
    FloatStructWords DecodedTaggedTransform::* slot;
};

constexpr TransformField GTransformFields[] = {
    {"Rotation", GTaggedTransformRotation, "Quat", "Quat4f", FloatStructKind::Quat,
     FloatStructKind::Quat4f, &DecodedTaggedTransform::rotation},
    {"Translation", GTaggedTransformTranslation, "Vector", "Vector3f", FloatStructKind::Vector,
     FloatStructKind::Vector3f, &DecodedTaggedTransform::translation},
    {"Scale3D", GTaggedTransformScale3D, "Vector", "Vector3f", FloatStructKind::Vector,
     FloatStructKind::Vector3f, &DecodedTaggedTransform::scale3d}};

Error fail(const char* section, ErrorCategory category, const char* message) {
    return make_error(category, message, section);
}

Error float_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GFloatSection);
}

Error framing_error(Error source) {
    if (source.category == ErrorCategory::malformed_structure) {
        source.category = ErrorCategory::malformed_property;
    }
    return source;
}

/** True when a modern or legacy child tag is array-indexed. */
bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

/** True when a modern or legacy tag names one exact scalar property type. */
bool scalar_property_named(const TaggedPropertyTag& tag, std::string_view type_name) noexcept {
    if (tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag)) {
        return false;
    }
    if (!tag.modern) {
        return tag.root_type_name == type_name;
    }
    if (tag.type_tree.size() != 1U) {
        return false;
    }
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && scalar.name_text == type_name && scalar.children.empty();
}

/** Validates that a member is the exact stock native-serialized struct. */
bool stock_member_identity(const Package& package, const TaggedPropertyTag& field,
                           std::string_view expected_name) noexcept {
    if (unsupported_stock_struct_semantics(field)) {
        return false;
    }
    if (!stock_struct_named(package.names, field, expected_name)) {
        return false;
    }
    return !field.modern || field.has_binary_or_native_serialize;
}

/** Parses the outer stream and accepts either named stock tagged struct. */
ValueResult<LocatedStream> open_outer_choice(const Package& package, PropertyStreamRange outer,
                                             std::uint32_t ordinal, std::string_view first_name,
                                             std::string_view second_name, bool& matched_first) {
    ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(package, outer);
    if (!parsed) {
        return std::unexpected(framing_error(parsed.error()));
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::invalid_argument,
                                    "Property ordinal outside the stock tagged stream"));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        tag.root_type_name != "StructProperty") {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                    "Selected property is not a supported stock tagged struct"));
    }
    if (tag.array_index < 0) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Stock struct property array index is negative"));
    }
    std::string identity_storage;
    std::string_view identity;
    if (tag.modern) {
        identity = stock_struct_identity(tag);
    } else {
        if (!tag.has_legacy_struct_name) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                        "Selected legacy property has no stock struct identity"));
        }
        ValueResult<std::string> resolved = package.names.resolve_utf8(tag.legacy_struct_name);
        if (!resolved) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                        "Selected legacy property has no stock struct identity"));
        }
        identity_storage = std::move(*resolved);
        identity = identity_storage;
    }
    if (identity == first_name) {
        matched_first = true;
    } else if (identity == second_name) {
        matched_first = false;
    } else {
        return std::unexpected(
            fail(GBoundsSection, ErrorCategory::unsupported_operation,
                 "Selected property is not a supported stock tagged struct variant"));
    }
    LocatedStream out;
    out.payload = parsed->payload;
    out.stream = std::move(parsed->stream);
    out.offset = outer.offset;
    out.export_index = outer.export_index;
    out.tag = &out.stream.properties[ordinal];
    return out;
}

/** Parses one nested struct field value as its own tagged stream. */
ValueResult<LocatedStream> open_nested_value(const Package& package, const LocatedStream& parent,
                                             const TaggedPropertyTag& field) {
    if (!field.has_value_bytes) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Nested struct field has no value bytes"));
    }
    PropertyStreamRange range{parent.offset + field.value_offset, field.value_size,
                              parent.export_index, 0U};
    ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(framing_error(parsed.error()));
    }
    if (!understood_struct_framing(parsed->stream)) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                    "Unknown property tag flags in stock nested struct"));
    }
    LocatedStream out;
    out.payload = parsed->payload;
    out.stream = std::move(parsed->stream);
    out.offset = parent.offset + field.value_offset;
    out.export_index = parent.export_index;
    return out;
}

/** Returns the exact stored value bytes of one validated member. */
ValueResult<std::span<const std::uint8_t>> member_wire(const LocatedStream& parent,
                                                       const TaggedPropertyTag& field) {
    if (!field.has_value_bytes) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Stock struct member has no value bytes"));
    }
    if (field.value_offset > std::numeric_limits<std::uint64_t>::max() - parent.offset) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Stock struct member offset overflows"));
    }
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > parent.payload.size() || field.value_size > parent.payload.size() - start) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Stock struct member exceeds the export payload"));
    }
    return parent.payload.subspan(static_cast<std::size_t>(start),
                                  static_cast<std::size_t>(field.value_size));
}

/** Finds one recognized nested member and returns its export-absolute value window. */
ValueResult<std::size_t> locate_member(const LocatedStream& parent, const TaggedPropertyTag& field,
                                       std::span<const std::uint8_t> replacement) {
    ValueResult<std::span<const std::uint8_t>> wire = member_wire(parent, field);
    if (!wire) {
        return std::unexpected(wire.error());
    }
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > replacement.size() ||
        field.value_size > replacement.size() - static_cast<std::size_t>(start)) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "Stock struct member exceeds the export payload"));
    }
    return static_cast<std::size_t>(start);
}

/** Resolves exact lanes and component width for one recognized native float kind. */
Status float_layout(FloatStructKind kind, const PackageFileVersion& versions,
                    FloatStructLayout& out) noexcept {
    std::uint32_t lanes = 0U;
    bool lwc = false;
    switch (kind) {
    case FloatStructKind::Vector:
        lanes = 3U;
        lwc = true;
        break;
    case FloatStructKind::Vector3f:
        lanes = 3U;
        break;
    case FloatStructKind::Quat:
        lanes = 4U;
        lwc = true;
        break;
    case FloatStructKind::Quat4f:
        lanes = 4U;
        break;
    case FloatStructKind::Vector2d:
        lanes = 2U;
        lwc = true;
        break;
    case FloatStructKind::Vector2f:
        lanes = 2U;
        break;
    }
    if (lanes == 0U) {
        return std::unexpected(
            float_error(ErrorCategory::invalid_argument, "Unknown native float kind"));
    }
    if (versions.ue4 < kOldestLoadableUE4Version || versions.ue4 > kMaxSupportedUE4Version ||
        (versions.ue5 != 0 && versions.ue5 < kFirstUE5Version) ||
        versions.ue5 > kMaxSupportedUE5Version) {
        return std::unexpected(
            float_error(ErrorCategory::unsupported_version,
                        "Native float codec object version outside supported bounds"));
    }
    out.lanes = lanes;
    out.width =
        lwc && versions.ue5_at_least(ue5_version::kLargeWorldCoordinates) ? GBinary64 : GBinary32;
    return {};
}

/** Decodes one native float-struct member into exact IEEE-754 component bits. */
ValueResult<FloatStructWords> decode_float_words(const Package& package,
                                                 const LocatedStream& nested,
                                                 const TaggedPropertyTag& field,
                                                 FloatStructKind kind) {
    ValueResult<std::span<const std::uint8_t>> wire = member_wire(nested, field);
    if (!wire) {
        return std::unexpected(wire.error());
    }
    FloatStructLayout layout;
    const Status layout_status = float_layout(kind, package.summary.versions, layout);
    if (!layout_status) {
        return std::unexpected(layout_status.error());
    }
    if (wire->size() != layout.lanes * layout.width) {
        return std::unexpected(
            float_error(ErrorCategory::malformed_property, "Incorrect value length"));
    }
    FloatStructWords value;
    value.kind = static_cast<std::uint32_t>(kind);
    value.width = layout.width;
    for (std::uint32_t lane = 0; lane < layout.lanes; ++lane) {
        const std::uint8_t* word = wire->data() + lane * layout.width;
        value.bits[lane] = layout.width == GBinary64
                               ? read_wire_word<std::uint64_t>(word, package.byte_swapped)
                               : static_cast<std::uint64_t>(
                                     read_wire_word<std::uint32_t>(word, package.byte_swapped));
    }
    return value;
}

/** Encodes one native float-struct member without writing any bytes on failure. */
Status encode_float_words(const Package& package, std::span<std::uint8_t> out, FloatStructKind kind,
                          const FloatStructWords& value) {
    FloatStructLayout layout;
    const Status layout_status = float_layout(kind, package.summary.versions, layout);
    if (!layout_status) {
        return std::unexpected(layout_status.error());
    }
    if (out.size() != layout.lanes * layout.width ||
        value.kind != static_cast<std::uint32_t>(kind) || value.width != layout.width) {
        return std::unexpected(
            float_error(ErrorCategory::invalid_argument,
                        "Output size, kind or IEEE-754 component width mismatch"));
    }
    std::array<std::uint8_t, 32> buffer{};
    for (std::uint32_t lane = 0; lane < layout.lanes; ++lane) {
        std::uint8_t* word = buffer.data() + lane * layout.width;
        if (layout.width == GBinary64) {
            write_wire_word(word, value.bits[lane], package.byte_swapped);
        } else {
            if (value.bits[lane] > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(float_error(ErrorCategory::invalid_argument,
                                                   "Binary32 component has nonzero high bits"));
            }
            write_wire_word(word, static_cast<std::uint32_t>(value.bits[lane]),
                            package.byte_swapped);
        }
    }
    std::memcpy(out.data(), buffer.data(), out.size());
    return {};
}

/** Decodes one stored SphereRadius scalar into exact IEEE-754 bits. */
ValueResult<BoundsScalar> decode_radius_member(const Package& package, const LocatedStream& nested,
                                               const TaggedPropertyTag& field,
                                               std::uint32_t width) {
    ValueResult<std::span<const std::uint8_t>> wire = member_wire(nested, field);
    if (!wire) {
        return std::unexpected(wire.error());
    }
    if (wire->size() != width) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                    "SphereRadius member byte width is incorrect"));
    }
    BinaryReader reader(*wire, package.byte_swapped);
    std::uint64_t bits = 0U;
    if (width == GBinary32) {
        std::uint32_t low = 0U;
        Status read = reader.read_u32(low);
        if (!read) {
            return std::unexpected(framing_error(read.error()));
        }
        bits = static_cast<std::uint64_t>(low);
    } else {
        std::uint64_t full = 0U;
        Status read = reader.read_u64(full);
        if (!read) {
            return std::unexpected(framing_error(read.error()));
        }
        bits = full;
    }
    return BoundsScalar{width, bits};
}

/** Writes one staged same-size replacement into the export payload. */
Status apply_replacement(Package& package, std::uint32_t export_index,
                         std::vector<std::uint8_t>& replacement,
                         std::span<const std::uint8_t> original) {
    if (std::equal(replacement.begin(), replacement.end(), original.begin())) {
        return {};
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    return package.set_export_payload(export_index, replacement,
                                      entry.script_serialization_start_offset,
                                      entry.script_serialization_end_offset);
}

/** Opens the selected outer property and its nested tagged struct value. */
ValueResult<LocatedStream> open_property_nested(const Package& package, PropertyStreamRange outer,
                                                std::uint32_t ordinal, std::string_view first_name,
                                                std::string_view second_name, bool& matched_first) {
    ValueResult<LocatedStream> property =
        open_outer_choice(package, outer, ordinal, first_name, second_name, matched_first);
    if (!property) {
        return std::unexpected(property.error());
    }
    return open_nested_value(package, *property, *property->tag);
}

/** Patches the recognized Box2D/Box2f members in one staged nested payload. */
Status patch_box2d_members(const Package& package, const LocatedStream& nested,
                           const DecodedTaggedBox2D& value, std::uint32_t high_precision,
                           std::vector<std::uint8_t>& replacement) {
    const char* member_struct = high_precision != 0U ? GVector2DName : GVector2fName;
    const FloatStructKind float_kind =
        high_precision != 0U ? FloatStructKind::Vector2d : FloatStructKind::Vector2f;
    std::uint32_t stored_present = 0U;
    std::uint32_t editable_present = 0U;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool is_min = tag.name_text == GMinName;
        if (!is_min && tag.name_text != GMaxName) {
            continue;
        }
        const std::uint32_t member = is_min ? GTaggedBox2DMin : GTaggedBox2DMax;
        if ((stored_present & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed Box2D member"));
        }
        stored_present |= member;
        if (!stock_member_identity(package, tag, member_struct)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                        "Unsupported Box2D member struct type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        editable_present |= member;
        if ((value.present & member) == 0U) {
            continue;
        }
        ValueResult<std::size_t> offset = locate_member(nested, tag, replacement);
        if (!offset) {
            return std::unexpected(offset.error());
        }
        Status encoded =
            encode_float_words(package,
                               std::span<std::uint8_t>(replacement.data() + *offset,
                                                       static_cast<std::size_t>(tag.value_size)),
                               float_kind, is_min ? value.min : value.max);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
    }
    if ((value.present & ~editable_present) != 0U) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped Box2D member"));
    }
    return {};
}

ValueResult<DecodedTaggedBox2D>
read_box2d_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    bool high_precision = true;
    ValueResult<LocatedStream> nested =
        open_property_nested(package, outer, ordinal, GBox2DName, GBox2fName, high_precision);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    const char* member_struct = high_precision ? GVector2DName : GVector2fName;
    const FloatStructKind float_kind =
        high_precision ? FloatStructKind::Vector2d : FloatStructKind::Vector2f;
    DecodedTaggedBox2D result;
    result.high_precision = high_precision ? 1U : 0U;
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : nested->stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool is_min = tag.name_text == GMinName;
        if (!is_min && tag.name_text != GMaxName) {
            continue;
        }
        const std::uint32_t member = is_min ? GTaggedBox2DMin : GTaggedBox2DMax;
        if ((seen & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed Box2D member"));
        }
        seen |= member;
        if (!stock_member_identity(package, tag, member_struct)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                        "Unsupported Box2D member struct type or flags"));
        }
        if (tag.skipped_serialize) {
            continue;
        }
        ValueResult<FloatStructWords> decoded =
            decode_float_words(package, *nested, tag, float_kind);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (is_min) {
            result.min = *decoded;
        } else {
            result.max = *decoded;
        }
        result.present |= member;
    }
    return result;
}

Status write_box2d_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                            const DecodedTaggedBox2D& value) {
    bool matched_first = true;
    ValueResult<LocatedStream> nested =
        open_property_nested(package, outer, ordinal, GBox2DName, GBox2fName, matched_first);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    if ((value.high_precision != 0U) != matched_first) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::invalid_argument,
                                    "Box2D kind disagrees with property"));
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    Status patched =
        patch_box2d_members(package, *nested, value, value.high_precision, replacement);
    if (!patched) {
        return std::unexpected(patched.error());
    }
    return apply_replacement(package, outer.export_index, replacement, nested->payload);
}

/** Patches the recognized BoxSphereBounds members in one staged nested payload. */
Status patch_bounds_members(const Package& package, const LocatedStream& nested,
                            const DecodedBoxSphereBounds& value, std::uint32_t high_precision,
                            std::vector<std::uint8_t>& replacement) {
    const bool lwc = high_precision != 0U &&
                     package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    const char* member_struct = high_precision != 0U ? GVectorName : GVector3fName;
    const FloatStructKind float_kind =
        high_precision != 0U ? FloatStructKind::Vector : FloatStructKind::Vector3f;
    const char* radius_type = lwc ? GDoublePropertyName : GFloatPropertyName;
    const std::uint32_t radius_width = lwc ? GBinary64 : GBinary32;
    std::uint32_t stored_present = 0U;
    std::uint32_t editable_present = 0U;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool is_origin = tag.name_text == GOriginName;
        const bool is_extent = tag.name_text == GBoxExtentName;
        const bool is_radius = tag.name_text == GSphereRadiusName;
        if (!is_origin && !is_extent && !is_radius) {
            continue;
        }
        const std::uint32_t member = is_origin   ? GTaggedBoundsOrigin
                                     : is_extent ? GTaggedBoundsBoxExtent
                                                 : GTaggedBoundsSphereRadius;
        if ((stored_present & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed bounds member"));
        }
        stored_present |= member;
        if (tag.skipped_serialize) {
            continue;
        }
        editable_present |= member;
        if ((value.present & member) == 0U) {
            continue;
        }
        if (is_radius) {
            if (!scalar_property_named(tag, radius_type)) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                            "Unsupported SphereRadius member type or flags"));
            }
            if (value.sphere_radius.width != radius_width) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::invalid_argument,
                                            "SphereRadius width disagrees with the stored member"));
            }
            if (radius_width == GBinary32 &&
                value.sphere_radius.bits > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::invalid_argument,
                                            "Binary32 SphereRadius has nonzero high bits"));
            }
            ValueResult<std::size_t> offset = locate_member(nested, tag, replacement);
            if (!offset) {
                return std::unexpected(offset.error());
            }
            BinaryWriter writer(package.byte_swapped);
            if (radius_width == GBinary32) {
                writer.write_u32(static_cast<std::uint32_t>(value.sphere_radius.bits));
            } else {
                writer.write_u64(value.sphere_radius.bits);
            }
            std::copy(writer.view().begin(), writer.view().end(),
                      replacement.begin() + static_cast<std::ptrdiff_t>(*offset));
        } else {
            if (!stock_member_identity(package, tag, member_struct)) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                            "Unsupported bounds member struct type or flags"));
            }
            ValueResult<std::size_t> offset = locate_member(nested, tag, replacement);
            if (!offset) {
                return std::unexpected(offset.error());
            }
            Status encoded = encode_float_words(
                package,
                std::span<std::uint8_t>(replacement.data() + *offset,
                                        static_cast<std::size_t>(tag.value_size)),
                float_kind, is_origin ? value.origin : value.box_extent);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
        }
    }
    if ((value.present & ~editable_present) != 0U) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped bounds member"));
    }
    return {};
}

ValueResult<DecodedBoxSphereBounds> read_box_sphere_bounds_property(const Package& package,
                                                                    PropertyStreamRange outer,
                                                                    std::uint32_t ordinal) {
    bool high_precision = true;
    ValueResult<LocatedStream> nested = open_property_nested(
        package, outer, ordinal, GBoxSphereBoundsName, GBoxSphereBounds3fName, high_precision);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    const bool lwc = high_precision &&
                     package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    const char* member_struct = high_precision ? GVectorName : GVector3fName;
    const FloatStructKind float_kind =
        high_precision ? FloatStructKind::Vector : FloatStructKind::Vector3f;
    const char* radius_type = lwc ? GDoublePropertyName : GFloatPropertyName;
    const std::uint32_t radius_width = lwc ? GBinary64 : GBinary32;
    DecodedBoxSphereBounds result;
    result.high_precision = high_precision ? 1U : 0U;
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : nested->stream.properties) {
        if (tag.terminator) {
            break;
        }
        if (tag.name.number != 0) {
            continue;
        }
        const bool is_origin = tag.name_text == GOriginName;
        const bool is_extent = tag.name_text == GBoxExtentName;
        const bool is_radius = tag.name_text == GSphereRadiusName;
        if (!is_origin && !is_extent && !is_radius) {
            continue;
        }
        const std::uint32_t member = is_origin   ? GTaggedBoundsOrigin
                                     : is_extent ? GTaggedBoundsBoxExtent
                                                 : GTaggedBoundsSphereRadius;
        if ((seen & member) != 0U || array_indexed(tag)) {
            return std::unexpected(fail(GBoundsSection, ErrorCategory::malformed_property,
                                        "Duplicate or array-indexed bounds member"));
        }
        seen |= member;
        if (is_radius) {
            if (!scalar_property_named(tag, radius_type)) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                            "Unsupported SphereRadius member type or flags"));
            }
            if (tag.skipped_serialize) {
                continue;
            }
            ValueResult<BoundsScalar> radius =
                decode_radius_member(package, *nested, tag, radius_width);
            if (!radius) {
                return std::unexpected(radius.error());
            }
            result.sphere_radius = *radius;
        } else {
            if (!stock_member_identity(package, tag, member_struct)) {
                return std::unexpected(fail(GBoundsSection, ErrorCategory::unsupported_operation,
                                            "Unsupported bounds member struct type or flags"));
            }
            if (tag.skipped_serialize) {
                continue;
            }
            ValueResult<FloatStructWords> decoded =
                decode_float_words(package, *nested, tag, float_kind);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            if (is_origin) {
                result.origin = *decoded;
            } else {
                result.box_extent = *decoded;
            }
        }
        result.present |= member;
    }
    return result;
}

Status write_box_sphere_bounds_property(Package& package, PropertyStreamRange outer,
                                        std::uint32_t ordinal, std::uint32_t high_precision,
                                        const DecodedBoxSphereBounds& value) {
    bool matched_first = true;
    ValueResult<LocatedStream> nested = open_property_nested(
        package, outer, ordinal, GBoxSphereBoundsName, GBoxSphereBounds3fName, matched_first);
    if (!nested) {
        return std::unexpected(nested.error());
    }
    if ((high_precision != 0U) != matched_first) {
        return std::unexpected(fail(GBoundsSection, ErrorCategory::invalid_argument,
                                    "Bounds kind disagrees with property"));
    }
    std::vector<std::uint8_t> replacement(nested->payload.begin(), nested->payload.end());
    Status patched = patch_bounds_members(package, *nested, value, high_precision, replacement);
    if (!patched) {
        return std::unexpected(patched.error());
    }
    return apply_replacement(package, outer.export_index, replacement, nested->payload);
}

/** Validates and decodes all recognized transform members before trusting offsets. */
ValueResult<DecodedTaggedTransform>
read_transform_members(const Package& package, const LocatedStream& nested, bool high_precision) {
    DecodedTaggedTransform result;
    result.high_precision = high_precision ? 1U : 0U;
    result.payload = nested.payload;
    result.export_index = nested.export_index;
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator) {
            break;
        }
        for (const TransformField& field : GTransformFields) {
            if (tag.name.number != 0 || tag.name_text != field.name) {
                continue;
            }
            if ((seen & field.member) != 0U || tag.array_index != 0) {
                return std::unexpected(fail(GTransformSection, ErrorCategory::malformed_property,
                                            "Duplicate or array-indexed transform member"));
            }
            seen |= field.member;
            if (unsupported_stock_struct_semantics(tag) ||
                !stock_struct_named(package.names, tag,
                                    high_precision ? field.stock_type : field.float_type)) {
                return std::unexpected(
                    fail(GTransformSection, ErrorCategory::unsupported_operation,
                         "Unsupported transform member flags or struct identity"));
            }
            if (tag.skipped_serialize) {
                break;
            }
            if ((tag.modern && !tag.has_binary_or_native_serialize) || !tag.has_value_bytes) {
                return std::unexpected(
                    fail(GTransformSection, ErrorCategory::unsupported_operation,
                         "Transform member does not contain a native struct value"));
            }
            if (tag.value_offset > std::numeric_limits<std::uint64_t>::max() - nested.offset ||
                nested.offset + tag.value_offset > nested.payload.size() ||
                tag.value_size > nested.payload.size() - nested.offset - tag.value_offset) {
                return std::unexpected(fail(GTransformSection, ErrorCategory::malformed_property,
                                            "Transform member exceeds the export payload"));
            }
            const std::size_t offset = static_cast<std::size_t>(nested.offset + tag.value_offset);
            const FloatStructKind kind = high_precision ? field.stock_kind : field.float_kind;
            ValueResult<FloatStructWords> decoded = decode_float_words(package, nested, tag, kind);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            decoded->export_offset = offset;
            decoded->export_size = static_cast<std::size_t>(tag.value_size);
            result.*(field.slot) = *decoded;
            result.present |= field.member;
            break;
        }
    }
    return result;
}

/** Parses only the caller-supplied outer range and the selected nested tag. */
ValueResult<DecodedTaggedTransform>
locate_transform(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(package, outer);
    if (!parsed) {
        return std::unexpected(framing_error(parsed.error()));
    }
    if (!understood_struct_framing(parsed->stream)) {
        return std::unexpected(fail(GTransformSection, ErrorCategory::unsupported_operation,
                                    "Unknown outer property tag flags"));
    }
    const std::vector<TaggedPropertyTag>& properties = parsed->stream.properties;
    if (ordinal >= properties.size() || properties[ordinal].terminator) {
        return std::unexpected(fail(GTransformSection, ErrorCategory::invalid_argument,
                                    "Transform property index is out of range"));
    }
    const TaggedPropertyTag& tag = properties[ordinal];
    std::string identity_text;
    std::string_view type = stock_struct_identity(tag);
    if (!tag.modern) {
        if (tag.root_type_name != "StructProperty" || !tag.has_legacy_struct_name) {
            return std::unexpected(
                fail(GTransformSection, ErrorCategory::unsupported_operation,
                     "Selected property is not a supported stock nested tagged transform"));
        }
        ValueResult<std::string> legacy = package.names.resolve_utf8(tag.legacy_struct_name);
        if (!legacy) {
            return std::unexpected(
                fail(GTransformSection, ErrorCategory::unsupported_operation,
                     "Selected property is not a supported stock nested tagged transform"));
        }
        identity_text = std::move(*legacy);
        type = identity_text;
    }
    const bool high_precision = type == "Transform";
    if ((!high_precision && type != "Transform3f") || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag)) {
        return std::unexpected(
            fail(GTransformSection, ErrorCategory::unsupported_operation,
                 "Selected property is not a supported stock nested tagged transform"));
    }
    PropertyStreamRange range{outer.offset + tag.value_offset, tag.value_size, outer.export_index,
                              0U};
    ValueResult<ParsedPropertyStreamView> nested = parse_property_stream_range(package, range);
    if (!nested) {
        return std::unexpected(framing_error(nested.error()));
    }
    if (!understood_struct_framing(nested->stream)) {
        return std::unexpected(fail(GTransformSection, ErrorCategory::unsupported_operation,
                                    "Unknown nested property tag flags"));
    }
    LocatedStream located;
    located.payload = nested->payload;
    located.stream = std::move(nested->stream);
    located.offset = nested->offset;
    located.export_index = outer.export_index;
    return read_transform_members(package, located, high_precision);
}

ValueResult<DecodedTaggedTransform>
read_transform_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal) {
    return locate_transform(package, outer, ordinal);
}

Status write_transform_member(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                              std::uint32_t member, const FloatStructWords& value) {
    const TransformField* selected = nullptr;
    for (const TransformField& field : GTransformFields) {
        if (field.member == member) {
            selected = &field;
            break;
        }
    }
    if (selected == nullptr) {
        return std::unexpected(fail(GTransformSection, ErrorCategory::invalid_argument,
                                    "Select one transform member"));
    }
    ValueResult<DecodedTaggedTransform> decoded = locate_transform(package, outer, ordinal);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if ((decoded->present & member) == 0U) {
        return std::unexpected(fail(GTransformSection, ErrorCategory::unsupported_operation,
                                    "Cannot replace an omitted or skipped transform member"));
    }
    const FloatStructWords& current = (*decoded).*(selected->slot);
    std::vector<std::uint8_t> replacement(decoded->payload.begin(), decoded->payload.end());
    Status encoded = encode_float_words(
        package,
        std::span<std::uint8_t>(replacement.data() + current.export_offset, current.export_size),
        decoded->high_precision != 0U ? selected->stock_kind : selected->float_kind, value);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return apply_replacement(package, decoded->export_index, replacement, decoded->payload);
}

} // namespace

ValueResult<DecodedTaggedBox2D> read_tagged_box2d_property(const Package& package,
                                                           PropertyStreamRange outer,
                                                           std::uint32_t ordinal) {
    return read_box2d_property(package, outer, ordinal);
}

Status write_tagged_box2d_property(Package& package, PropertyStreamRange outer,
                                   std::uint32_t ordinal, const DecodedTaggedBox2D& value) {
    return write_box2d_property(package, outer, ordinal, value);
}

ValueResult<DecodedBoxSphereBounds>
read_tagged_box_sphere_bounds_property(const Package& package, PropertyStreamRange outer,
                                       std::uint32_t ordinal) {
    return read_box_sphere_bounds_property(package, outer, ordinal);
}

Status write_tagged_box_sphere_bounds_property(Package& package, PropertyStreamRange outer,
                                               std::uint32_t ordinal, std::uint32_t high_precision,
                                               const DecodedBoxSphereBounds& value) {
    return write_box_sphere_bounds_property(package, outer, ordinal, high_precision, value);
}

ValueResult<DecodedTaggedTransform> read_tagged_transform_property(const Package& package,
                                                                   PropertyStreamRange outer,
                                                                   std::uint32_t ordinal) {
    return read_transform_property(package, outer, ordinal);
}

Status write_tagged_transform_member(Package& package, PropertyStreamRange outer,
                                     std::uint32_t ordinal, std::uint32_t member,
                                     const FloatStructWords& value) {
    return write_transform_member(package, outer, ordinal, member, value);
}

} // namespace libuasset::property_detail
