// SPDX-License-Identifier: MPL-2.0

#include "world/level_property_access.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <utility>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/typed_property_access.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "level-fields";
constexpr std::int32_t GVectorComponents = 3;
constexpr std::size_t GWideVectorBytes = 24U;
constexpr std::size_t GNarrowVectorBytes = 12U;
constexpr std::size_t GGuidBytes = 16U;

} // namespace

LevelPropertyAccessor::LevelPropertyAccessor(const Package& package, std::uint32_t export_index)
    : package_(package), export_index_(export_index) {}

Status LevelPropertyAccessor::open() {
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package_, export_index_);
    if (!read) {
        return std::unexpected(read.error());
    }
    PropertyStreamRange range{};
    range.offset = read->stream_offset;
    range.length = read->stream_length;
    range.export_index = export_index_;
    range.class_stream = read->class_stream;
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package_, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    stream_offset_ = read->stream_offset;
    properties_ = parsed->stream.properties;
    return {};
}

Status LevelPropertyAccessor::decode(const std::string& name,
                                     std::optional<DecodedPropertyValue>& out, bool& found) {
    found = false;
    std::uint32_t ordinal = 0U;
    bool matched = false;
    for (std::size_t index = 0U; index < properties_.size(); ++index) {
        if (properties_[index].terminator) {
            break;
        }
        const ValueResult<std::string> resolved =
            resolve_name_ref(package_, properties_[index].name);
        if (resolved && *resolved == name) {
            ordinal = static_cast<std::uint32_t>(index);
            matched = true;
            break;
        }
    }
    if (!matched) {
        return {};
    }
    const TaggedPropertyTag& tag = properties_[ordinal];
    std::span<const std::uint8_t> payload;
    if (!package_.get_export_payload(export_index_, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        const std::uint64_t value_offset = stream_offset_ + tag.value_offset;
        if (value_offset > payload.size() ||
            tag.value_size > payload.size() - static_cast<std::size_t>(value_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Selected property value exceeds its export payload",
                                              GSection));
        }
        value_bytes = payload.subspan(static_cast<std::size_t>(value_offset),
                                      static_cast<std::size_t>(tag.value_size));
    }
    ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package_, tag, value_bytes, package_.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    out.emplace(std::move(*decoded));
    found = true;
    return {};
}

Status LevelPropertyAccessor::decode_field(const std::string& name,
                                           std::optional<DecodedPropertyValue>& out, bool& found) {
    bool matched = false;
    const Status status = decode(name, out, matched);
    found = status && matched;
    return status;
}

Status has_export_property(const Package& package, std::uint32_t export_index,
                           const std::string& name, bool& found) {
    found = false;
    LevelPropertyAccessor accessor(package, export_index);
    const Status opened = accessor.open();
    if (!opened) {
        return opened;
    }
    std::optional<DecodedPropertyValue> value;
    return accessor.decode(name, value, found);
}

Status find_raw_property(const Package& package, std::uint32_t export_index,
                         const std::string& name, const char* section, RawPropertyLookup& out) {
    out = RawPropertyLookup{};
    const ValueResult<ObjectPropertyFrameRead> frame =
        read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", section));
    }
    for (const TaggedPropertyTag& property : frame->parsed.properties) {
        if (property.terminator) {
            break;
        }
        const ValueResult<std::string> resolved = resolve_name_ref(package, property.name);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        if (*resolved != name) {
            continue;
        }
        if (out.found) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Duplicate top-level property name", section));
        }
        out.found = true;
        if (!property.has_value_bytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property has no serialized value bytes", section));
        }
        const std::uint64_t value_offset = frame->stream_offset + property.value_offset;
        if (value_offset > payload.size() ||
            property.value_size > payload.size() - static_cast<std::size_t>(value_offset)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property value exceeds the export payload",
                                              section));
        }
        out.has_value_bytes = true;
        out.value_bytes = payload.subspan(static_cast<std::size_t>(value_offset),
                                          static_cast<std::size_t>(property.value_size));
    }
    return {};
}

std::string node_text(const DecodedPropertyValue& value, ValueTextSpan span) {
    if (span.offset > value.text_pool.size() ||
        span.length > value.text_pool.size() - span.offset) {
        return {};
    }
    return std::string(value.text_pool.data() + span.offset, span.length);
}

Status value_root(const DecodedPropertyValue& value, const DecodedValueNode*& out) {
    if (value.nodes.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property value node is unavailable", GSection));
    }
    out = &value.nodes[0U];
    return {};
}

Status value_bool(const DecodedPropertyValue& value, bool& out) {
    const DecodedValueNode* root = nullptr;
    const Status root_status = value_root(value, root);
    if (!root_status) {
        return root_status;
    }
    if (root->kind == GValueKindBool) {
        out = root->boolean != 0U;
        return {};
    }
    return std::unexpected(
        make_error(ErrorCategory::malformed_property, "Property value is not a boolean", GSection));
}

Status value_number(const DecodedPropertyValue& value, double& out) {
    const DecodedValueNode* root = nullptr;
    const Status root_status = value_root(value, root);
    if (!root_status) {
        return root_status;
    }
    if (root->kind < GValueKindInt8 || root->kind > GValueKindDouble) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property value is not numeric", GSection));
    }
    switch (root->numeric.kind) {
    case NumericKind::int8:
        out = static_cast<double>(root->numeric.value.i8);
        return {};
    case NumericKind::int16:
        out = static_cast<double>(root->numeric.value.i16);
        return {};
    case NumericKind::int32:
        out = static_cast<double>(root->numeric.value.i32);
        return {};
    case NumericKind::int64:
        out = static_cast<double>(root->numeric.value.i64);
        return {};
    case NumericKind::uint16:
        out = static_cast<double>(root->numeric.value.u16);
        return {};
    case NumericKind::uint32:
        out = static_cast<double>(root->numeric.value.u32);
        return {};
    case NumericKind::uint64:
        out = static_cast<double>(root->numeric.value.u64);
        return {};
    case NumericKind::float32:
        out = static_cast<double>(root->numeric.value.f32);
        return {};
    case NumericKind::float64:
        out = root->numeric.value.f64;
        return {};
    default:
        break;
    }
    return std::unexpected(
        make_error(ErrorCategory::malformed_property, "Numeric kind is invalid", GSection));
}

Status value_int(const DecodedPropertyValue& value, std::int64_t& out) {
    constexpr double kInt64MinAsDouble = -9223372036854775808.0;
    constexpr double kInt64MaxExclusiveAsDouble = 9223372036854775808.0;
    const DecodedValueNode* root = nullptr;
    const Status root_status = value_root(value, root);
    if (!root_status) {
        return root_status;
    }
    if (root->kind < GValueKindInt8 || root->kind > GValueKindDouble) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property value is not numeric", GSection));
    }
    switch (root->numeric.kind) {
    case NumericKind::int8:
        out = static_cast<std::int64_t>(root->numeric.value.i8);
        return {};
    case NumericKind::int16:
        out = static_cast<std::int64_t>(root->numeric.value.i16);
        return {};
    case NumericKind::int32:
        out = static_cast<std::int64_t>(root->numeric.value.i32);
        return {};
    case NumericKind::int64:
        out = root->numeric.value.i64;
        return {};
    case NumericKind::uint16:
        out = static_cast<std::int64_t>(root->numeric.value.u16);
        return {};
    case NumericKind::uint32:
        out = static_cast<std::int64_t>(root->numeric.value.u32);
        return {};
    case NumericKind::uint64:
        if (root->numeric.value.u64 >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Unsigned integer value exceeds int64 range",
                                              GSection));
        }
        out = static_cast<std::int64_t>(root->numeric.value.u64);
        return {};
    case NumericKind::float32:
    case NumericKind::float64: {
        const double number = root->numeric.kind == NumericKind::float32
                                  ? static_cast<double>(root->numeric.value.f32)
                                  : root->numeric.value.f64;
        if (!std::isfinite(number) || number < kInt64MinAsDouble ||
            number >= kInt64MaxExclusiveAsDouble || std::trunc(number) != number) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Floating-point value is not an exact in-range int64",
                                              GSection));
        }
        out = static_cast<std::int64_t>(number);
        return {};
    }
    default:
        break;
    }
    return std::unexpected(
        make_error(ErrorCategory::malformed_property, "Numeric kind is invalid", GSection));
}

bool value_name_ref(const DecodedValueNode& node, NameRef& out) noexcept {
    if (!node.has_name_ref) {
        return false;
    }
    out = node.name_ref;
    return true;
}

std::string resolved_name_text(const Package& package, NameRef name) {
    const ValueResult<std::string> text = resolve_name_ref(package, name);
    return text ? *text : std::string();
}

Status value_object_ref(const DecodedValueNode& node, std::int32_t& out) {
    if (!node.has_package_index) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property value does not carry an object reference",
                                          GSection));
    }
    out = node.package_index;
    return {};
}

Status value_vector(const Package& package, const DecodedPropertyValue& value, double out[3]) {
    const DecodedValueNode* root = nullptr;
    const Status root_status = value_root(value, root);
    if (!root_status) {
        return root_status;
    }
    const bool wide = package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    const std::size_t expected = wide ? GWideVectorBytes : GNarrowVectorBytes;
    if (root->value_size == expected && root->value_offset <= value.value_bytes.size() &&
        root->value_size <= value.value_bytes.size() - root->value_offset) {
        BinaryReader reader(std::span<const std::uint8_t>(
                                value.value_bytes.data() + root->value_offset, root->value_size),
                            wide ? package.byte_swapped : value.byte_swapped);
        for (std::size_t index = 0U; index < GVectorComponents; ++index) {
            if (wide) {
                Status status = reader.read_f64(out[index]);
                if (!status) {
                    return status;
                }
            } else {
                float number = 0.0F;
                Status status = reader.read_f32(number);
                if (!status) {
                    return status;
                }
                out[index] = static_cast<double>(number);
            }
        }
        return {};
    }
    double values[GVectorComponents] = {0.0, 0.0, 0.0};
    bool found[GVectorComponents] = {false, false, false};
    const char* names[GVectorComponents] = {"X", "Y", "Z"};
    std::uint32_t child = root->first_child;
    while (child != GValueNoIndex) {
        if (child >= value.nodes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property value node is unavailable", GSection));
        }
        const DecodedValueNode& child_info = value.nodes[child];
        const std::string label = resolved_name_text(package, child_info.property_name);
        for (std::size_t index = 0U; index < GVectorComponents; ++index) {
            if (label == names[index]) {
                if (child_info.kind < GValueKindInt8 || child_info.kind > GValueKindDouble) {
                    found[index] = false;
                } else {
                    DecodedPropertyValue single{};
                    single.nodes.push_back(child_info);
                    Status status = value_number(single, values[index]);
                    found[index] = status.has_value();
                }
            }
        }
        child = child_info.next_sibling;
    }
    if (root->kind == GValueKindStruct && (found[0] || found[1] || found[2])) {
        out[0] = values[0];
        out[1] = values[1];
        out[2] = values[2];
        return {};
    }
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "Vector struct layout is not decodable", GSection));
}

bool decode_component_wire(const Package& package, const DecodedPropertyValue& value,
                           const std::string& field, double* out, std::size_t count) {
    for (std::uint32_t index = 0U; index < value.nodes.size(); ++index) {
        const DecodedValueNode& node = value.nodes[index];
        if (node.kind != GValueKindStruct && node.kind != GValueKindNone) {
            continue;
        }
        if (resolved_name_text(package, node.property_name) != field) {
            continue;
        }
        if (node.value_offset > value.value_bytes.size() ||
            node.value_size > value.value_bytes.size() - node.value_offset) {
            return false;
        }
        const std::size_t wide_size = count * 8U;
        const std::size_t narrow_size = count * 4U;
        const bool wide = node.value_size == wide_size;
        if (!wide && node.value_size != narrow_size) {
            return false;
        }
        BinaryReader reader(std::span<const std::uint8_t>(
                                value.value_bytes.data() + node.value_offset, node.value_size),
                            value.byte_swapped);
        for (std::size_t i = 0U; i < count; ++i) {
            if (wide) {
                if (!reader.read_f64(out[i])) {
                    return false;
                }
            } else {
                float number = 0.0F;
                if (!reader.read_f32(number)) {
                    return false;
                }
                out[i] = static_cast<double>(number);
            }
        }
        return true;
    }
    return false;
}

Status decode_guid_wire(const Package& package, std::span<const std::uint8_t> wire,
                        std::uint32_t out_words[4]) {
    if (wire.size() != GGuidBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FGuid struct value is not sixteen wire bytes",
                                          "world-levels-reflected"));
    }
    BinaryReader reader(wire, package.byte_swapped);
    Guid guid;
    if (!reader.read_guid(guid)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FGuid value is truncated", "world-levels-reflected"));
    }
    out_words[0] = guid.a;
    out_words[1] = guid.b;
    out_words[2] = guid.c;
    out_words[3] = guid.d;
    return {};
}

} // namespace libuasset
