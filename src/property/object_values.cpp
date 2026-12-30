// SPDX-License-Identifier: MPL-2.0

#include "property/object_values.h"

#include <cstddef>
#include <limits>
#include <span>
#include <utility>

#include "property/object_property_frame.h"
#include "property/object_snapshot_binding.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "object-values";

NameRef root_type_reference(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

ValueResult<std::span<const std::uint8_t>>
locate_selected_value(const ObjectPropertySnapshot& snapshot, std::uint32_t ordinal,
                      const TaggedPropertyTag*& tag_out) {
    const ObjectPropertyFrameRead& frame = snapshot.frame;
    const std::vector<TaggedPropertyTag>& tags = frame.parsed.properties;
    if (ordinal >= snapshot.entries.size() || ordinal >= tags.size() || tags[ordinal].terminator ||
        snapshot.entries[ordinal].ordinal != ordinal) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Object property ordinal is out of range", GSection));
    }
    const std::vector<std::uint8_t>& raw = frame.parsed.raw;
    if (raw.size() != frame.stream_length) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Retained object property stream does not match its framed length", GSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.has_value_bytes) {
        tag_out = &tag;
        return std::span<const std::uint8_t>{};
    }
    if (tag.value_offset > raw.size() || tag.value_size > raw.size() - tag.value_offset) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Object property value lies outside the retained parsed stream", GSection));
    }
    const std::size_t start = static_cast<std::size_t>(tag.value_offset);
    const std::size_t length = static_cast<std::size_t>(tag.value_size);
    tag_out = &tag;
    return std::span<const std::uint8_t>(raw).subspan(start, length);
}

} // namespace

DecodedValueClassification classify_decoded_value(const DecodedValueNode& node) noexcept {
    DecodedValueClassification result;
    switch (node.kind) {
    case GValueKindNone:
        result.category = DecodedValueCategory::none;
        break;
    case GValueKindBool:
        result.category = DecodedValueCategory::boolean;
        result.boolean = node.boolean != 0U;
        break;
    case GValueKindInt8:
        result.category = DecodedValueCategory::integer;
        result.signed_integer = node.numeric.value.i8;
        break;
    case GValueKindInt16:
        result.category = DecodedValueCategory::integer;
        result.signed_integer = node.numeric.value.i16;
        break;
    case GValueKindInt32:
        result.category = DecodedValueCategory::integer;
        result.signed_integer = node.numeric.value.i32;
        break;
    case GValueKindInt64:
        result.category = DecodedValueCategory::integer;
        result.signed_integer = node.numeric.value.i64;
        break;
    case GValueKindUint8:
        result.category = DecodedValueCategory::unsigned_integer;
        result.unsigned_integer = node.byte_value;
        break;
    case GValueKindUint16:
        result.category = DecodedValueCategory::unsigned_integer;
        result.unsigned_integer = node.numeric.value.u16;
        break;
    case GValueKindUint32:
        result.category = DecodedValueCategory::unsigned_integer;
        result.unsigned_integer = node.numeric.value.u32;
        break;
    case GValueKindUint64:
        result.category = DecodedValueCategory::unsigned_integer;
        result.unsigned_integer = node.numeric.value.u64;
        break;
    case GValueKindFloat:
        result.category = DecodedValueCategory::floating_point;
        result.floating_point = static_cast<double>(node.numeric.value.f32);
        break;
    case GValueKindDouble:
        result.category = DecodedValueCategory::floating_point;
        result.floating_point = node.numeric.value.f64;
        break;
    case GValueKindFstring:
    case GValueKindUtf8String:
    case GValueKindAnsiString:
        result.category = DecodedValueCategory::string;
        break;
    case GValueKindName:
        result.category = DecodedValueCategory::name;
        result.has_name_text = true;
        break;
    case GValueKindEnum:
        result.category = DecodedValueCategory::enum_value;
        result.has_name_text = true;
        break;
    case GValueKindText:
        result.category = DecodedValueCategory::text;
        break;
    case GValueKindObjectRef:
    case GValueKindClassRef:
    case GValueKindInterfaceRef:
    case GValueKindWeakObjectRef:
    case GValueKindLazyObjectRef:
    case GValueKindSoftObjectRef:
    case GValueKindSoftClassRef:
        result.category = DecodedValueCategory::reference;
        break;
    case GValueKindDelegate:
    case GValueKindMulticastInlineDelegate:
    case GValueKindMulticastSparseDelegate:
        result.category = DecodedValueCategory::delegate;
        result.has_name_text = true;
        break;
    case GValueKindFieldPath:
        result.category = DecodedValueCategory::field_path;
        break;
    case GValueKindStruct:
        result.category = DecodedValueCategory::structure;
        break;
    case GValueKindArray:
        result.category = DecodedValueCategory::array;
        break;
    case GValueKindSet:
        result.category = DecodedValueCategory::set;
        break;
    case GValueKindMap:
        result.category = DecodedValueCategory::map;
        break;
    case GValueKindMapPair:
        result.category = DecodedValueCategory::map_entry;
        break;
    case GValueKindOptional:
        result.category = DecodedValueCategory::optional;
        break;
    case GValueKindByteArray:
        result.category = DecodedValueCategory::byte_array;
        break;
    case GValueKindUnknown:
        result.category = DecodedValueCategory::unknown;
        break;
    default:
        result.category = DecodedValueCategory::unknown;
        break;
    }
    return result;
}

ValueResult<ObjectPropertySnapshot>
read_object_property_snapshot(const Package& package, std::uint32_t export_index,
                              std::uint64_t mutation_context_digest) {
    ValueResult<ObjectPropertyFrameRead> frame = read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    const std::vector<TaggedPropertyTag>& tags = frame->parsed.properties;
    if (tags.empty() || !tags.back().terminator) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Parsed object property stream has no None terminator",
                                          GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    if (frame->stream_offset > payload.size() ||
        frame->stream_length > payload.size() - frame->stream_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Object property stream lies outside the export payload",
                                          GSection));
    }
    const std::size_t stream_offset = static_cast<std::size_t>(frame->stream_offset);
    const std::size_t stream_length = static_cast<std::size_t>(frame->stream_length);
    if (frame->parsed.raw.size() != stream_length) {
        frame->parsed.raw.assign(payload.begin() + static_cast<std::ptrdiff_t>(stream_offset),
                                 payload.begin() +
                                     static_cast<std::ptrdiff_t>(stream_offset + stream_length));
    }
    const std::size_t count = tags.size() - 1U;
    if (count > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Object property stream has too many tags", GSection));
    }
    ObjectPropertySnapshot snapshot;
    snapshot.entries.reserve(count);
    for (std::size_t index = 0U; index < count; ++index) {
        const TaggedPropertyTag& tag = tags[index];
        if (tag.terminator) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Object property stream has an early None terminator",
                                              GSection));
        }
        if (tag.modern && tag.type_tree.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Modern property tag has no root type node",
                                              GSection));
        }
        const NameRef root_type = root_type_reference(tag);
        const ValueResult<std::string> name_text = package.names.resolve_utf8(tag.name);
        if (!name_text) {
            return std::unexpected(name_text.error());
        }
        const ValueResult<std::string> root_type_text = package.names.resolve_utf8(root_type);
        if (!root_type_text) {
            return std::unexpected(root_type_text.error());
        }
        ObjectPropertyEntry entry;
        entry.ordinal = static_cast<std::uint32_t>(index);
        entry.name_text = *name_text;
        entry.root_type_text = *root_type_text;
        entry.array_index = tag.has_array_index ? tag.array_index : 0;
        entry.has_array_index = tag.has_array_index;
        snapshot.entries.push_back(std::move(entry));
    }
    snapshot.package_identity = &package;
    snapshot.interpretation_digest = snapshot_interpretation_digest(package);
    snapshot.mutation_context_digest = mutation_context_digest;
    snapshot.frame = std::move(*frame);
    return snapshot;
}

ObjectPropertyLookupResult
find_object_property_by_name(const ObjectPropertySnapshot& snapshot, std::string_view resolved_name,
                             std::optional<std::int32_t> static_array_index) {
    ObjectPropertyLookupResult result;
    for (const ObjectPropertyEntry& entry : snapshot.entries) {
        if (entry.name_text != resolved_name) {
            continue;
        }
        if (static_array_index.has_value() && entry.array_index != *static_array_index) {
            continue;
        }
        if (result.match_count == 0U) {
            result.ordinal = entry.ordinal;
        }
        ++result.match_count;
    }
    if (result.match_count == 0U) {
        result.state = ObjectPropertyLookupState::absent;
    } else if (result.match_count == 1U) {
        result.state = ObjectPropertyLookupState::found;
    } else {
        result.state = ObjectPropertyLookupState::ambiguous;
    }
    return result;
}

ValueResult<DecodedPropertyValue>
decode_object_property_value(const Package& package, const ObjectPropertySnapshot& snapshot,
                             std::uint32_t ordinal, const ParseLimits& limits) {
    const TaggedPropertyTag* tag = nullptr;
    const ValueResult<std::span<const std::uint8_t>> value_bytes =
        locate_selected_value(snapshot, ordinal, tag);
    if (!value_bytes) {
        return std::unexpected(value_bytes.error());
    }
    return decode_tagged_property_value(package, *tag, *value_bytes, limits);
}

ValueResult<DecodedPropertyValue> decode_object_property_value_with_resolver(
    const Package& package, const ObjectPropertySnapshot& snapshot, std::uint32_t ordinal,
    const ParseLimits& limits, const EnumSchemaResolver& resolver) {
    const TaggedPropertyTag* tag = nullptr;
    const ValueResult<std::span<const std::uint8_t>> value_bytes =
        locate_selected_value(snapshot, ordinal, tag);
    if (!value_bytes) {
        return std::unexpected(value_bytes.error());
    }
    return decode_tagged_property_value_with_resolver(package, *tag, *value_bytes, limits,
                                                      resolver);
}

} // namespace libuasset
