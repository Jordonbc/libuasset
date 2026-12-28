// SPDX-License-Identifier: MPL-2.0

#include "property/typed_property_access.h"

#include <string>
#include <unordered_map>

#include "core/versioning.h"
#include "property/object_property_frame.h"
#include "property/tagged_stream_parse.h"

namespace libuasset {

namespace {

ValueResult<const TaggedPropertyTag*> find_tag(const TaggedPropertyStream& stream, uint32_t ordinal,
                                               const char* description) {
    const std::vector<TaggedPropertyTag>& tags = stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, description));
    }
    return &tags[ordinal];
}

ValueResult<BoolPropertyField> locate_bool_from_parsed(std::span<const std::uint8_t> payload,
                                                       const TaggedPropertyStream& stream,
                                                       std::uint64_t stream_offset,
                                                       uint32_t ordinal) {
    const ValueResult<const TaggedPropertyTag*> tag_result =
        find_tag(stream, ordinal, "Bool index is outside the tagged stream");
    if (!tag_result) {
        return std::unexpected(tag_result.error());
    }
    const TaggedPropertyTag& tag = **tag_result;
    const bool plain_type = tag.root_type_name == "BoolProperty" &&
                            (tag.modern ? tag.type_tree.front().children.empty() &&
                                              tag.type_tree.front().name.number == 0
                                        : tag.legacy_type.number == 0 && tag.has_legacy_bool_value);
    if (plain_type && tag.size != 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "A tagged BoolProperty must have Size=0", "bool-property",
                                          tag.tag_offset));
    }
    if (!plain_type || tag.skipped_serialize || tag.has_binary_or_native_serialize ||
        tag.has_unknown_flags || tag.has_value_bytes ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported inline BoolProperty",
                                          "bool-property"));
    }
    if (tag.bool_wire_mask == 0 || tag.bool_wire_offset < tag.tag_offset ||
        tag.bool_wire_offset - tag.tag_offset >= tag.tag_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Inline bool lies outside its tag header",
                                          "bool-property"));
    }
    const std::size_t offset = static_cast<std::size_t>(stream_offset + tag.bool_wire_offset);
    if (offset >= payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Inline bool lies outside the export payload",
                                          "bool-property"));
    }
    return BoolPropertyField{payload, offset, tag.bool_wire_mask};
}

ValueResult<NumericPropertyField> locate_numeric_from_parsed(std::span<const std::uint8_t> payload,
                                                             const TaggedPropertyStream& stream,
                                                             std::uint64_t stream_offset,
                                                             uint32_t ordinal) {
    const ValueResult<const TaggedPropertyTag*> tag_result =
        find_tag(stream, ordinal, "Numeric property index is outside the stream");
    if (!tag_result) {
        return std::unexpected(tag_result.error());
    }
    const TaggedPropertyTag& tag = **tag_result;
    const NumericType* type = nullptr;
    for (const NumericType& candidate : GNumericTypes) {
        if (candidate.name == tag.root_type_name) {
            type = &candidate;
            break;
        }
    }
    if (!type || !tag.has_value_bytes || tag.has_binary_or_native_serialize ||
        tag.has_unknown_flags ||
        (tag.modern &&
         (!tag.type_tree.front().children.empty() || tag.type_tree.front().name.number != 0)) ||
        (!tag.modern && tag.legacy_type.number != 0)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported plain numeric scalar"));
    }
    if (tag.value_size != type->width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored Size differs from the numeric type's width",
                                          "numeric-property", tag.tag_offset));
    }
    const std::size_t offset = static_cast<std::size_t>(stream_offset + tag.value_offset);
    if (offset > payload.size() || type->width > payload.size() - offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Numeric value lies outside the export payload",
                                          "numeric-property"));
    }
    return NumericPropertyField{payload, type, offset};
}

std::uint64_t mix_diagnostic_hash(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

} // namespace

ValueResult<ParsedPropertyStreamView> parse_property_stream_range(const Package& package,
                                                                  PropertyStreamRange range) {
    std::span<const std::uint8_t> payload;
    if (range.class_stream > 1 || !package.get_export_payload(range.export_index, payload) ||
        range.offset > payload.size() || range.length > payload.size() - range.offset) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid tagged stream range or export index"));
    }
    const std::span<const std::uint8_t> bytes = payload.subspan(
        static_cast<std::size_t>(range.offset), static_cast<std::size_t>(range.length));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> parsed =
        parse_exact_tagged_stream(bytes, range.class_stream != 0, versions, package.names,
                                  package.limits, package.byte_swapped);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return ParsedPropertyStreamView{payload, std::move(*parsed), range.offset};
}

void collect_tagged_stream_diagnostics(const TaggedPropertyStream& stream, std::uint64_t base,
                                       std::vector<Diagnostic>& out) {
    const std::vector<TaggedPropertyTag>& tags = stream.properties;
    const std::size_t count = tags.empty() ? 0U : tags.size() - 1U;
    auto add_diagnostic = [&](Severity severity, std::uint64_t tag_offset, std::string message) {
        Diagnostic diagnostic;
        diagnostic.severity = severity;
        diagnostic.category = ErrorCategory::malformed_property;
        diagnostic.message = std::move(message);
        diagnostic.section = "property-tag";
        diagnostic.offset = base + tag_offset;
        diagnostic.has_offset = true;
        out.push_back(std::move(diagnostic));
    };
    auto warning = [&](std::uint64_t tag_offset, std::string message) {
        add_diagnostic(Severity::warning, tag_offset, std::move(message));
    };
    auto error_diagnostic = [&](std::uint64_t tag_offset, std::string message) {
        add_diagnostic(Severity::error, tag_offset, std::move(message));
    };
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> identity_buckets;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> guid_buckets;
    for (std::size_t index = 0; index < count; ++index) {
        const TaggedPropertyTag& tag = tags[index];
        if (tag.has_unknown_flags) {
            warning(tag.tag_offset, "Property tag has unknown flag bits");
        }
        if (tag.skipped_serialize && tag.size != 0) {
            warning(tag.tag_offset,
                    "SkippedSerialize tag has nonzero Size; no value bytes are present");
        }
        if (tag.modern && tag.root_type_name == "BoolProperty" && !tag.type_tree.empty() &&
            !tag.type_tree.front().children.empty()) {
            error_diagnostic(tag.tag_offset, "BoolProperty type tree has unexpected child types");
        }
        if (tag.has_array_index && tag.array_index < 0) {
            error_diagnostic(tag.tag_offset, "Property tag has negative ArrayIndex at ordinal " +
                                                 std::to_string(index));
        }
        const std::int32_t array_index = tag.has_array_index ? tag.array_index : 0;
        const std::uint64_t identity_hash = mix_diagnostic_hash(
            mix_diagnostic_hash(mix_diagnostic_hash(0U, static_cast<std::uint64_t>(tag.name.index)),
                                static_cast<std::uint64_t>(tag.name.number)),
            static_cast<std::uint64_t>(array_index));
        std::vector<std::size_t>& identity_bucket = identity_buckets[identity_hash];
        for (const std::size_t previous : identity_bucket) {
            const TaggedPropertyTag& other = tags[previous];
            const std::int32_t other_array = other.has_array_index ? other.array_index : 0;
            if (tag.name.index == other.name.index && tag.name.number == other.name.number &&
                array_index == other_array) {
                warning(tag.tag_offset, "Duplicate property tag identity at ordinal " +
                                            std::to_string(index) + " (matches ordinal " +
                                            std::to_string(previous) + ")");
                break;
            }
        }
        identity_bucket.push_back(index);
        if (tag.has_property_guid) {
            const std::uint64_t guid_hash = mix_diagnostic_hash(
                mix_diagnostic_hash(
                    mix_diagnostic_hash(mix_diagnostic_hash(0U, tag.property_guid.a),
                                        tag.property_guid.b),
                    tag.property_guid.c),
                tag.property_guid.d);
            std::vector<std::size_t>& guid_bucket = guid_buckets[guid_hash];
            for (const std::size_t previous : guid_bucket) {
                const TaggedPropertyTag& other = tags[previous];
                if (other.has_property_guid && tag.property_guid.a == other.property_guid.a &&
                    tag.property_guid.b == other.property_guid.b &&
                    tag.property_guid.c == other.property_guid.c &&
                    tag.property_guid.d == other.property_guid.d) {
                    warning(tag.tag_offset, "Duplicate PropertyGuid value at ordinal " +
                                                std::to_string(index) + " (matches ordinal " +
                                                std::to_string(previous) + ")");
                    break;
                }
            }
            guid_bucket.push_back(index);
        }
    }
}

ValueResult<BoolPropertyField> locate_bool_property_field(const Package& package,
                                                          uint32_t export_index, uint32_t ordinal) {
    const ValueResult<ObjectPropertyFrameRead> frame =
        read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", "bool-property"));
    }
    return locate_bool_from_parsed(payload, frame->parsed, frame->stream_offset, ordinal);
}

ValueResult<BoolPropertyField>
locate_bool_property_field(const Package& package, PropertyStreamRange range, uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return locate_bool_from_parsed(parsed->payload, parsed->stream, parsed->offset, ordinal);
}

ValueResult<NumericPropertyField>
locate_numeric_property_field(const Package& package, uint32_t export_index, uint32_t ordinal) {
    const ValueResult<ObjectPropertyFrameRead> frame =
        read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", "numeric-property"));
    }
    return locate_numeric_from_parsed(payload, frame->parsed, frame->stream_offset, ordinal);
}

ValueResult<NumericPropertyField>
locate_numeric_property_field(const Package& package, PropertyStreamRange range, uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return locate_numeric_from_parsed(parsed->payload, parsed->stream, parsed->offset, ordinal);
}

std::vector<std::uint8_t> copy_export_payload(std::span<const std::uint8_t> payload) {
    return std::vector<std::uint8_t>(payload.begin(), payload.end());
}

Status commit_export_payload(Package& package, uint32_t export_index,
                             std::vector<std::uint8_t> replacement) {
    const ExportEntry& entry = package.exports[export_index];
    return package.set_export_payload(export_index, replacement,
                                      entry.script_serialization_start_offset,
                                      entry.script_serialization_end_offset);
}

} // namespace libuasset
