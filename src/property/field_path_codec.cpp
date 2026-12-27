// SPDX-License-Identifier: MPL-2.0

#include "property/field_path_codec.h"

#include <utility>

#include "format/binary_io.h"
#include "package/package.h"

namespace libuasset::field_path_detail {
namespace {

constexpr const char* GSection = "field-path-property";
constexpr std::size_t GNameWireBytes = 8U;

Error path_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

Error normalize_path_error(const Error& source) {
    if (source.category == ErrorCategory::malformed_structure) {
        return make_error(ErrorCategory::malformed_property, source.message, GSection,
                          source.offset);
    }
    return source;
}

} // namespace

bool field_path_owner_serialized(const Package& package) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    return versions.field_path_owner_serialized();
}

ValueResult<std::span<const std::uint8_t>>
locate_field_path_value(const Package& package, PropertyStreamRange range, std::uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                          "FieldPath property ordinal is out of range"));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes) {
        return std::unexpected(path_error(ErrorCategory::unsupported_operation,
                                          "FieldPath tag has unsupported flags or no value bytes"));
    }
    if (tag.array_index < 0)
        return std::unexpected(
            path_error(ErrorCategory::malformed_property, "FieldPath tag array index is negative"));
    if (tag.modern) {
        if (tag.type_tree.size() != 1U) {
            return std::unexpected(path_error(ErrorCategory::unsupported_operation,
                                              "Modern FieldPath tag lacks an exact root type"));
        }
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty()) {
            return std::unexpected(
                path_error(ErrorCategory::unsupported_operation,
                           "Modern FieldPath tag has unsupported type parameters"));
        }
    }
    if (tag.root_type_name != "FieldPathProperty")
        return std::unexpected(
            path_error(ErrorCategory::unsupported_operation, "Tag is not a FieldPathProperty"));
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || tag.value_size > parsed->payload.size() - absolute) {
        return std::unexpected(path_error(ErrorCategory::malformed_property,
                                          "FieldPath value exceeds the parsed payload"));
    }
    return parsed->payload.subspan(static_cast<std::size_t>(absolute),
                                   static_cast<std::size_t>(tag.value_size));
}

ValueResult<DecodedFieldPath> decode_field_path_value(const Package& package,
                                                      std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, package.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count))
        return std::unexpected(
            path_error(ErrorCategory::malformed_property, "Truncated FieldPath segment count"));
    if (count < 0)
        return std::unexpected(
            path_error(ErrorCategory::malformed_property, "FieldPath segment count is negative"));
    const ParseLimits& limits = package.limits;
    if (static_cast<std::uint64_t>(count) > limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GNameWireBytes) {
        return std::unexpected(path_error(ErrorCategory::malformed_property,
                                          "FieldPath segment count exceeds remaining wire bounds"));
    }
    std::vector<NameRef> references;
    references.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        NameRef reference{};
        if (!reader.read_name_ref(reference))
            return std::unexpected(
                path_error(ErrorCategory::malformed_property, "Truncated FieldPath segment name"));
        if (!package.names.validate_reference(reference, limits)) {
            return std::unexpected(path_error(ErrorCategory::malformed_property,
                                              "FieldPath segment name is outside the name table"));
        }
        references.push_back(reference);
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const bool owner_gate = versions.field_path_owner_serialized();
    std::int32_t owner = 0;
    PackageIndexClassification owner_class{};
    DecodedFieldPath result{};
    if (owner_gate) {
        if (!reader.read_i32(owner))
            return std::unexpected(path_error(ErrorCategory::malformed_property,
                                              "Truncated FieldPath owner package index"));
        owner_class = classify_package_index(
            owner, static_cast<std::int32_t>(package.exports.entries().size()),
            static_cast<std::int32_t>(package.imports.entries().size()));
        if (!owner_class.valid) {
            return std::unexpected(
                path_error(ErrorCategory::malformed_property,
                           "FieldPath owner package index is outside the package tables"));
        }
        result.owner_serialized = true;
        result.owner_package_index = owner;
        result.owner_kind = owner_class.kind;
        result.owner_table_index = owner_class.resolved_index >= 0
                                       ? static_cast<std::int32_t>(owner_class.resolved_index)
                                       : -1;
    }
    if (!reader.at_end())
        return std::unexpected(
            path_error(ErrorCategory::malformed_property, "Trailing bytes after FieldPath value"));

    bool normalized_single_none = false;
    if (references.size() == 1U && package.names.is_none(references.front())) {
        references.clear();
        normalized_single_none = true;
        result.normalized_empty = true;
    }
    if (owner_gate && owner == 0) {
        references.clear();
        result.normalized_empty = true;
    }
    result.segments.reserve(references.size());
    for (const NameRef& reference : references)
        result.segments.push_back(reference);

    if (owner_gate && owner != 0 && !normalized_single_none) {
        const ValueResult<std::string> path = resolve_object_path(package, owner, {});
        if (!path)
            return std::unexpected(normalize_path_error(path.error()));
        result.path = *path;
    } else if (!references.empty()) {
        for (std::size_t index = 0; index < references.size(); ++index) {
            if (index != 0U)
                result.path.push_back('.');
            const ValueResult<std::string> part = package.names.resolve_utf8(references[index]);
            if (!part)
                return std::unexpected(normalize_path_error(part.error()));
            result.path += *part;
        }
    }
    return result;
}

Status validate_field_path_segment_count(const Package& package, std::uint64_t count) {
    if (count > GFieldPathMaxCount || count > package.limits.max_container_elements) {
        return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                          "FieldPath segment count is invalid or exceeds limits"));
    }
    return {};
}

ValueResult<std::vector<std::uint8_t>> encode_field_path_value(const Package& package,
                                                               const FieldPathSpec& spec) {
    const Status count_status = validate_field_path_segment_count(package, spec.segments.size());
    if (!count_status)
        return std::unexpected(count_status.error());
    const std::uint64_t count = static_cast<std::uint64_t>(spec.segments.size());
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const bool owner_gate = versions.field_path_owner_serialized();
    const bool has_owner = spec.owner_package_index != 0;
    if (!has_owner && count != 0U) {
        return std::unexpected(
            path_error(ErrorCategory::invalid_argument,
                       "FieldPath segments require a nonzero owner; no owner normalizes to an "
                       "empty path with segment_count zero"));
    }
    std::vector<NameRef> segments;
    if (has_owner) {
        const PackageIndexClassification owner = classify_package_index(
            spec.owner_package_index, static_cast<std::int32_t>(package.exports.entries().size()),
            static_cast<std::int32_t>(package.imports.entries().size()));
        if (!owner.valid) {
            return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                              "FieldPath owner is outside the package tables"));
        }
        if (!owner_gate) {
            return std::unexpected(
                path_error(ErrorCategory::unsupported_version,
                           "FieldPath owner requires the stored owner version gate"));
        }
        segments.reserve(spec.segments.size());
        for (const NameRef& reference : spec.segments) {
            if (!package.names.validate_reference(reference, package.limits)) {
                return std::unexpected(
                    path_error(ErrorCategory::invalid_argument,
                               "FieldPath segment name is outside the name table"));
            }
            segments.push_back(reference);
        }
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_i32(static_cast<std::int32_t>(segments.size()));
    for (const NameRef& reference : segments)
        writer.write_name_ref(reference);
    if (owner_gate)
        writer.write_i32(spec.owner_package_index);
    return writer.take_bytes();
}

} // namespace libuasset::field_path_detail
