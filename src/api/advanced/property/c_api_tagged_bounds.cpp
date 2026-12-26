#include <libuasset/advanced/property/tagged_bounds.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

namespace {

constexpr const char* GSection = "tagged-bounds";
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
constexpr std::uint32_t GFloatWireBytes = 4U;
constexpr std::uint32_t GDoubleWireBytes = 8U;

/** One parsed tagged stream with its absolute payload offset and optional tag. */
struct LocatedStream {
    ParsedTaggedExport parsed;
    std::uint64_t offset = 0U;
    std::uint32_t export_index = 0U;
    const TaggedPropertyTag* tag = nullptr;
};

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_status report_framing(uasset_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
}

/** True when a modern or legacy child tag is array-indexed. */
bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

/** True when a modern or legacy tag names one exact scalar property type. */
bool scalar_property_named(const TaggedPropertyTag& tag, std::string_view type_name) noexcept {
    if (tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag))
        return false;
    if (!tag.modern)
        return tag.root_type_name == type_name;
    if (tag.type_tree.size() != 1U)
        return false;
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && scalar.name_text == type_name && scalar.children.empty();
}

/** Parses one bounded nested tagged stream without accepting unknown flags. */
uasset_status open_stream(const Package& package, const uasset_tagged_stream_range& range,
                          LocatedStream& out, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return report_framing(error, parsed.error());
    if (!understood_struct_framing(parsed->stream))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Unknown property tag flags in stock nested struct");
    out.parsed = std::move(*parsed);
    out.offset = range.offset;
    out.export_index = range.export_index;
    out.tag = nullptr;
    return UASSET_OK;
}

/** Parses the outer stream and accepts either named stock tagged struct. */
uasset_status open_outer_choice(const Package& package, const uasset_tagged_stream_range& outer,
                                uint32_t ordinal, std::string_view first_name,
                                std::string_view second_name, LocatedStream& out,
                                bool& matched_first, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed)
        return report_framing(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Property ordinal outside the stock tagged stream");
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        tag.root_type_name != "StructProperty")
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock tagged struct");
    if (tag.array_index < 0)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct property array index is negative");
    std::string identity_storage;
    std::string_view identity;
    if (tag.modern) {
        identity = stock_struct_identity(tag);
    } else {
        if (!tag.has_legacy_struct_name)
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Selected legacy property has no stock struct identity");
        const ValueResult<std::string> resolved =
            package.names.resolve_utf8(tag.legacy_struct_name);
        if (!resolved)
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Selected legacy property has no stock struct identity");
        identity_storage = *resolved;
        identity = identity_storage;
    }
    if (identity == first_name)
        matched_first = true;
    else if (identity == second_name)
        matched_first = false;
    else
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock tagged struct variant");
    out.parsed = std::move(*parsed);
    out.offset = outer.offset;
    out.export_index = outer.export_index;
    out.tag = &out.parsed.stream.properties[ordinal];
    return UASSET_OK;
}

/** Parses one nested struct field value as its own tagged stream. */
uasset_status open_nested_value(const Package& package, const LocatedStream& parent,
                                const TaggedPropertyTag& field, LocatedStream& out,
                                uasset_error* error) {
    if (!field.has_value_bytes)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Nested struct field has no value bytes");
    const uasset_tagged_stream_range range{parent.offset + field.value_offset, field.value_size,
                                           parent.export_index, 0};
    return open_stream(package, range, out, error);
}

/** Returns the exact stored value bytes of one validated member. */
uasset_status member_wire(const LocatedStream& parent, const TaggedPropertyTag& field,
                          std::span<const std::uint8_t>& out, uasset_error* error) {
    if (!field.has_value_bytes)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct member has no value bytes");
    if (field.value_offset > std::numeric_limits<std::uint64_t>::max() - parent.offset)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY, "Stock struct member offset overflows");
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > parent.parsed.payload.size() ||
        field.value_size > parent.parsed.payload.size() - start)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "Stock struct member exceeds the export payload");
    out = parent.parsed.payload.subspan(static_cast<std::size_t>(start),
                                        static_cast<std::size_t>(field.value_size));
    return UASSET_OK;
}

/** Validates that a member is the exact stock native-serialized struct. */
bool stock_member_identity(const Package& package, const TaggedPropertyTag& field,
                           std::string_view expected_name) noexcept {
    if (unsupported_stock_struct_semantics(field))
        return false;
    if (!stock_struct_named(package.names, field, expected_name))
        return false;
    return !field.modern || field.has_binary_or_native_serialize;
}

/** Decodes one native float-struct member and writes output only on success. */
uasset_status decode_float_member(const Package& package, const LocatedStream& nested,
                                  const TaggedPropertyTag& field, std::uint32_t kind,
                                  uasset_float_struct_value& out, uasset_error* error) {
    std::span<const std::uint8_t> wire;
    const uasset_status located = member_wire(nested, field, wire, error);
    if (located != UASSET_OK)
        return located;
    uasset_float_struct_format format{};
    format.kind = kind;
    format.file_version_ue4 = package.summary.versions.ue4;
    format.file_version_ue5 = package.summary.versions.ue5;
    format.swapped = package.byte_swapped ? 1U : 0U;
    uasset_float_struct_value value{};
    const uasset_status decoded =
        uasset_float_struct_decode(&format, wire.data(), wire.size(), &value, error);
    if (decoded != UASSET_OK)
        return decoded;
    out = value;
    return UASSET_OK;
}

/** Stages a same-size export payload replacement. */
uasset_status apply_replacement(uasset_package* package, uint32_t export_index,
                                const std::vector<std::uint8_t>& replacement, uasset_error* error) {
    const ExportEntry& entry = package->package.exports.entries()[export_index];
    const Status applied = package->package.set_export_payload(
        export_index, replacement, entry.script_serialization_start_offset,
        entry.script_serialization_end_offset);
    return applied ? UASSET_OK : set_error(error, applied.error());
}

/** Finds one recognized nested member and returns its export-absolute value window. */
Status locate_member(const LocatedStream& parent, const TaggedPropertyTag& field,
                     std::span<const std::uint8_t> replacement, std::size_t& offset) {
    if (!field.has_value_bytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stock struct member has no value bytes", GSection));
    }
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > replacement.size() ||
        field.value_size > replacement.size() - static_cast<std::size_t>(start)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stock struct member exceeds the export payload",
                                          GSection));
    }
    offset = static_cast<std::size_t>(start);
    return {};
}

/** Decodes one stored SphereRadius scalar into exact IEEE bits. */
uasset_status decode_radius_member(const Package& package, const LocatedStream& nested,
                                   const TaggedPropertyTag& field, std::uint32_t width,
                                   uasset_tagged_bounds_scalar& out, uasset_error* error) {
    std::span<const std::uint8_t> wire;
    const uasset_status located = member_wire(nested, field, wire, error);
    if (located != UASSET_OK)
        return located;
    if (wire.size() != width)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "SphereRadius member byte width is incorrect");
    BinaryReader reader(wire, package.byte_swapped);
    std::uint64_t bits = 0U;
    if (width == GFloatWireBytes) {
        std::uint32_t low = 0U;
        const Status read = reader.read_u32(low);
        if (!read)
            return report_framing(error, read.error());
        bits = static_cast<std::uint64_t>(low);
    } else {
        std::uint64_t full = 0U;
        const Status read = reader.read_u64(full);
        if (!read)
            return report_framing(error, read.error());
        bits = full;
    }
    uasset_tagged_bounds_scalar value{};
    value.width = width;
    value.bits = bits;
    out = value;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_get_tagged_box2d_property(uasset_package* package,
                                                       const uasset_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       uasset_tagged_box2d_value* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            bool is_box2d = true;
            uasset_status status = open_outer_choice(package->package, *outer, ordinal, GBox2DName,
                                                     GBox2fName, property, is_box2d, error);
            if (status != UASSET_OK)
                return status;
            LocatedStream nested;
            status = open_nested_value(package->package, property, *property.tag, nested, error);
            if (status != UASSET_OK)
                return status;
            const char* member_struct = is_box2d ? GVector2DName : GVector2fName;
            const std::uint32_t float_kind =
                is_box2d ? UASSET_FLOAT_STRUCT_VECTOR2D : UASSET_FLOAT_STRUCT_VECTOR2F;
            uasset_tagged_box2d_value result{};
            result.kind = is_box2d ? UASSET_TAGGED_BOX2D : UASSET_TAGGED_BOX2F;
            std::uint32_t seen = 0U;
            for (const TaggedPropertyTag& tag : nested.parsed.stream.properties) {
                if (tag.terminator)
                    break;
                if (tag.name.number != 0)
                    continue;
                const bool is_min = tag.name_text == GMinName;
                if (!is_min && tag.name_text != GMaxName)
                    continue;
                const std::uint32_t member =
                    is_min ? UASSET_TAGGED_BOX2D_MIN : UASSET_TAGGED_BOX2D_MAX;
                if ((seen & member) != 0U || array_indexed(tag))
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate or array-indexed Box2D member");
                seen |= member;
                if (!stock_member_identity(package->package, tag, member_struct))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Box2D member struct type or flags");
                if (tag.skipped_serialize)
                    continue;
                if (is_min) {
                    status = decode_float_member(package->package, nested, tag, float_kind,
                                                 result.min, error);
                } else {
                    status = decode_float_member(package->package, nested, tag, float_kind,
                                                 result.max, error);
                }
                if (status != UASSET_OK)
                    return status;
                result.present |= member;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected tagged Box2D decode failure");
}

uasset_status uasset_package_set_tagged_box2d_property(uasset_package* package,
                                                       const uasset_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       const uasset_tagged_box2d_value* value,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            if ((value->present & ~(UASSET_TAGGED_BOX2D_MIN | UASSET_TAGGED_BOX2D_MAX)) != 0U ||
                value->present == 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Select one or more Box2D members to replace");
            LocatedStream property;
            bool is_box2d = true;
            uasset_status status = open_outer_choice(package->package, *outer, ordinal, GBox2DName,
                                                     GBox2fName, property, is_box2d, error);
            if (status != UASSET_OK)
                return status;
            const uint32_t expected_kind = is_box2d ? UASSET_TAGGED_BOX2D : UASSET_TAGGED_BOX2F;
            if (value->kind != expected_kind)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Box2D kind disagrees with property");
            LocatedStream nested;
            status = open_nested_value(package->package, property, *property.tag, nested, error);
            if (status != UASSET_OK)
                return status;
            const char* member_struct = is_box2d ? GVector2DName : GVector2fName;
            const uint32_t float_kind =
                is_box2d ? UASSET_FLOAT_STRUCT_VECTOR2D : UASSET_FLOAT_STRUCT_VECTOR2F;
            std::vector<uint8_t> replacement(nested.parsed.payload.begin(),
                                             nested.parsed.payload.end());
            uint32_t stored_present = 0U;
            uint32_t editable_present = 0U;
            for (const TaggedPropertyTag& tag : nested.parsed.stream.properties) {
                if (tag.terminator)
                    break;
                if (tag.name.number != 0)
                    continue;
                const bool is_min = tag.name_text == GMinName;
                if (!is_min && tag.name_text != GMaxName)
                    continue;
                const uint32_t member = is_min ? UASSET_TAGGED_BOX2D_MIN : UASSET_TAGGED_BOX2D_MAX;
                if ((stored_present & member) != 0U || array_indexed(tag))
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate or array-indexed Box2D member");
                stored_present |= member;
                if (!stock_member_identity(package->package, tag, member_struct))
                    return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                "Unsupported Box2D member struct type or flags");
                if (tag.skipped_serialize)
                    continue;
                editable_present |= member;
                if ((value->present & member) == 0U)
                    continue;
                std::span<const std::uint8_t> wire;
                status = member_wire(nested, tag, wire, error);
                if (status != UASSET_OK)
                    return status;
                std::size_t offset = 0U;
                const Status located = locate_member(nested, tag, replacement, offset);
                if (!located)
                    return set_error(error, located.error());
                uasset_float_struct_format format{};
                format.kind = float_kind;
                format.file_version_ue4 = package->package.summary.versions.ue4;
                format.file_version_ue5 = package->package.summary.versions.ue5;
                format.swapped = package->package.byte_swapped ? 1U : 0U;
                const uasset_float_struct_value* selected = is_min ? &value->min : &value->max;
                uasset_float_struct_value copy = *selected;
                copy.kind = float_kind;
                const uasset_status encoded = uasset_float_struct_encode(
                    &format, &copy, replacement.data() + offset, wire.size(), error);
                if (encoded != UASSET_OK)
                    return encoded;
            }
            if ((value->present & ~editable_present) != 0U)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot replace an omitted or skipped Box2D member");
            if (std::equal(replacement.begin(), replacement.end(), nested.parsed.payload.begin()))
                return UASSET_OK;
            return apply_replacement(package, outer->export_index, replacement, error);
        },
        GSection, "Unexpected tagged Box2D edit failure");
}

uasset_status uasset_package_get_tagged_box_sphere_bounds_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    uasset_tagged_box_sphere_bounds_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedStream property;
            bool is_bounds = true;
            uasset_status status =
                open_outer_choice(package->package, *outer, ordinal, GBoxSphereBoundsName,
                                  GBoxSphereBounds3fName, property, is_bounds, error);
            if (status != UASSET_OK)
                return status;
            LocatedStream nested;
            status = open_nested_value(package->package, property, *property.tag, nested, error);
            if (status != UASSET_OK)
                return status;
            const char* member_struct = is_bounds ? GVectorName : GVector3fName;
            const std::uint32_t float_kind =
                is_bounds ? UASSET_FLOAT_STRUCT_VECTOR : UASSET_FLOAT_STRUCT_VECTOR3F;
            const bool lwc =
                package->package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
            const char* radius_type = is_bounds && lwc ? GDoublePropertyName : GFloatPropertyName;
            const std::uint32_t radius_width =
                is_bounds && lwc ? GDoubleWireBytes : GFloatWireBytes;
            uasset_tagged_box_sphere_bounds_value result{};
            result.kind =
                is_bounds ? UASSET_TAGGED_BOX_SPHERE_BOUNDS : UASSET_TAGGED_BOX_SPHERE_BOUNDS3F;
            std::uint32_t seen = 0U;
            for (const TaggedPropertyTag& tag : nested.parsed.stream.properties) {
                if (tag.terminator)
                    break;
                if (tag.name.number != 0)
                    continue;
                const bool is_origin = tag.name_text == GOriginName;
                const bool is_extent = tag.name_text == GBoxExtentName;
                const bool is_radius = tag.name_text == GSphereRadiusName;
                if (!is_origin && !is_extent && !is_radius)
                    continue;
                const std::uint32_t member = is_origin   ? UASSET_TAGGED_BOUNDS_ORIGIN
                                             : is_extent ? UASSET_TAGGED_BOUNDS_BOX_EXTENT
                                                         : UASSET_TAGGED_BOUNDS_SPHERE_RADIUS;
                if ((seen & member) != 0U || array_indexed(tag))
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate or array-indexed bounds member");
                seen |= member;
                if (is_radius) {
                    if (!scalar_property_named(tag, radius_type))
                        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Unsupported SphereRadius member type or flags");
                    if (tag.skipped_serialize)
                        continue;
                    status = decode_radius_member(package->package, nested, tag, radius_width,
                                                  result.sphere_radius, error);
                } else {
                    if (!stock_member_identity(package->package, tag, member_struct))
                        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Unsupported bounds member struct type or flags");
                    if (tag.skipped_serialize)
                        continue;
                    if (is_origin) {
                        status = decode_float_member(package->package, nested, tag, float_kind,
                                                     result.origin, error);
                    } else {
                        status = decode_float_member(package->package, nested, tag, float_kind,
                                                     result.box_extent, error);
                    }
                }
                if (status != UASSET_OK)
                    return status;
                result.present |= member;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected tagged box sphere bounds decode failure");
}

uasset_status uasset_package_set_tagged_box_sphere_bounds_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    const uasset_tagged_box_sphere_bounds_value* value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            constexpr uint32_t GAllMembers = UASSET_TAGGED_BOUNDS_ORIGIN |
                                             UASSET_TAGGED_BOUNDS_BOX_EXTENT |
                                             UASSET_TAGGED_BOUNDS_SPHERE_RADIUS;
            if (!package || !outer || !value)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            if ((value->present & ~GAllMembers) != 0U || value->present == 0U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Select one or more bounds members to replace");
            LocatedStream property;
            bool is_bounds = true;
            uasset_status status =
                open_outer_choice(package->package, *outer, ordinal, GBoxSphereBoundsName,
                                  GBoxSphereBounds3fName, property, is_bounds, error);
            if (status != UASSET_OK)
                return status;
            const uint32_t expected_kind =
                is_bounds ? UASSET_TAGGED_BOX_SPHERE_BOUNDS : UASSET_TAGGED_BOX_SPHERE_BOUNDS3F;
            if (value->kind != expected_kind)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Bounds kind disagrees with property");
            LocatedStream nested;
            status = open_nested_value(package->package, property, *property.tag, nested, error);
            if (status != UASSET_OK)
                return status;
            const char* member_struct = is_bounds ? GVectorName : GVector3fName;
            const uint32_t float_kind =
                is_bounds ? UASSET_FLOAT_STRUCT_VECTOR : UASSET_FLOAT_STRUCT_VECTOR3F;
            const bool lwc =
                package->package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
            const char* radius_type = is_bounds && lwc ? GDoublePropertyName : GFloatPropertyName;
            const uint32_t radius_width = is_bounds && lwc ? GDoubleWireBytes : GFloatWireBytes;
            std::vector<uint8_t> replacement(nested.parsed.payload.begin(),
                                             nested.parsed.payload.end());
            uint32_t stored_present = 0U;
            uint32_t editable_present = 0U;
            for (const TaggedPropertyTag& tag : nested.parsed.stream.properties) {
                if (tag.terminator)
                    break;
                if (tag.name.number != 0)
                    continue;
                const bool is_origin = tag.name_text == GOriginName;
                const bool is_extent = tag.name_text == GBoxExtentName;
                const bool is_radius = tag.name_text == GSphereRadiusName;
                if (!is_origin && !is_extent && !is_radius)
                    continue;
                const uint32_t member = is_origin   ? UASSET_TAGGED_BOUNDS_ORIGIN
                                        : is_extent ? UASSET_TAGGED_BOUNDS_BOX_EXTENT
                                                    : UASSET_TAGGED_BOUNDS_SPHERE_RADIUS;
                if ((stored_present & member) != 0U || array_indexed(tag))
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate or array-indexed bounds member");
                stored_present |= member;
                if (tag.skipped_serialize)
                    continue;
                editable_present |= member;
                if ((value->present & member) == 0U)
                    continue;
                if (is_radius) {
                    if (!scalar_property_named(tag, radius_type))
                        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Unsupported SphereRadius member type or flags");
                    const uasset_tagged_bounds_scalar& radius = value->sphere_radius;
                    if (radius.width != radius_width)
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "SphereRadius width disagrees with the stored member");
                    if (radius_width == GFloatWireBytes &&
                        radius.bits > std::numeric_limits<std::uint32_t>::max())
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Binary32 SphereRadius has nonzero high bits");
                    std::span<const std::uint8_t> wire;
                    status = member_wire(nested, tag, wire, error);
                    if (status != UASSET_OK)
                        return status;
                    std::size_t offset = 0U;
                    const Status located = locate_member(nested, tag, replacement, offset);
                    if (!located)
                        return set_error(error, located.error());
                    BinaryWriter writer(package->package.byte_swapped);
                    if (radius_width == GFloatWireBytes) {
                        writer.write_u32(static_cast<std::uint32_t>(radius.bits));
                    } else {
                        writer.write_u64(radius.bits);
                    }
                    std::copy(writer.view().begin(), writer.view().end(),
                              replacement.begin() + static_cast<std::ptrdiff_t>(offset));
                } else {
                    if (!stock_member_identity(package->package, tag, member_struct))
                        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Unsupported bounds member struct type or flags");
                    std::span<const std::uint8_t> wire;
                    status = member_wire(nested, tag, wire, error);
                    if (status != UASSET_OK)
                        return status;
                    std::size_t offset = 0U;
                    const Status located = locate_member(nested, tag, replacement, offset);
                    if (!located)
                        return set_error(error, located.error());
                    uasset_float_struct_format format{};
                    format.kind = float_kind;
                    format.file_version_ue4 = package->package.summary.versions.ue4;
                    format.file_version_ue5 = package->package.summary.versions.ue5;
                    format.swapped = package->package.byte_swapped ? 1U : 0U;
                    uasset_float_struct_value copy = is_origin ? value->origin : value->box_extent;
                    copy.kind = float_kind;
                    const uasset_status encoded = uasset_float_struct_encode(
                        &format, &copy, replacement.data() + offset, wire.size(), error);
                    if (encoded != UASSET_OK)
                        return encoded;
                }
            }
            if ((value->present & ~editable_present) != 0U)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot replace an omitted or skipped bounds member");
            if (std::equal(replacement.begin(), replacement.end(), nested.parsed.payload.begin()))
                return UASSET_OK;
            return apply_replacement(package, outer->export_index, replacement, error);
        },
        GSection, "Unexpected tagged box sphere bounds edit failure");
}
