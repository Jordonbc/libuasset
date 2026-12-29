// SPDX-License-Identifier: MPL-2.0

#include "property/reference_value_codec.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <vector>

#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "property/bool_scalar_codec.h"

namespace libuasset::property_detail {
namespace {

constexpr const char* GSection = "reference-value";
constexpr std::size_t GReferenceWidth = sizeof(std::int32_t);
constexpr std::size_t GGuidByteCount = sizeof(Guid);

std::uint32_t reference_kind_for_name(std::string_view name) noexcept {
    if (name == "ObjectProperty") {
        return static_cast<std::uint32_t>(ReferenceFieldKind::object);
    }
    if (name == "ClassProperty") {
        return static_cast<std::uint32_t>(ReferenceFieldKind::class_type);
    }
    if (name == "InterfaceProperty") {
        return static_cast<std::uint32_t>(ReferenceFieldKind::interface);
    }
    if (name == "WeakObjectProperty") {
        return static_cast<std::uint32_t>(ReferenceFieldKind::weak);
    }
    if (name == "LazyObjectProperty") {
        return static_cast<std::uint32_t>(ReferenceFieldKind::lazy);
    }
    return 0U;
}

struct LocatedReference {
    std::uint32_t kind = 0U;
    bool modern = false;
    std::uint64_t value_offset = 0U;
    std::span<const std::uint8_t> value;
    std::span<const std::uint8_t> payload;
    std::uint64_t absolute_value_offset = 0U;
};

/** Match one plain four-byte reference tag in either tag generation. */
ValueResult<LocatedReference> locate_reference(const Package& package, PropertyStreamRange range,
                                               std::uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Reference property ordinal is out of range", GSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Reference tag has unsupported flags or no value bytes",
                                          GSection));
    }
    if (tag.array_index < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference tag array index is negative", GSection));
    }
    if (tag.modern) {
        if (tag.type_tree.size() != 1U) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Modern reference tag lacks an exact root type",
                                              GSection));
        }
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty()) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Modern reference tag has unsupported type parameters", GSection));
        }
    } else if (tag.legacy_type.number != 0) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Legacy reference tag has a numbered type", GSection));
    }
    if (tag.value_size != GReferenceWidth) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference value must be exactly four bytes", GSection));
    }
    if (reference_kind_for_name(tag.root_type_name) == 0U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag type is not a supported reference property",
                                          GSection));
    }
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || GReferenceWidth > parsed->payload.size() - absolute) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference value exceeds the parsed payload", GSection));
    }
    return LocatedReference{
        reference_kind_for_name(tag.root_type_name),
        tag.modern,
        tag.value_offset,
        parsed->payload.subspan(static_cast<std::size_t>(absolute), GReferenceWidth),
        parsed->payload,
        absolute};
}

ValueResult<std::int32_t> read_index(std::span<const std::uint8_t> wire, bool swapped) {
    BinaryReader reader(wire, swapped);
    std::int32_t index = 0;
    if (!reader.read_i32(index)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated reference package index", GSection));
    }
    return index;
}

void write_index(std::int32_t package_index, bool swapped, std::uint8_t* out) noexcept {
    const std::uint32_t bits = static_cast<std::uint32_t>(package_index);
    for (std::size_t index = 0U; index < GReferenceWidth; ++index) {
        const std::size_t shift = swapped ? (GReferenceWidth - 1U - index) * 8U : index * 8U;
        out[index] = static_cast<std::uint8_t>((bits >> shift) & 0xFFU);
    }
}

} // namespace

std::size_t reference_value_wire_size() noexcept {
    return GReferenceWidth;
}

ValueResult<DecodedReferenceProperty> read_reference_property_value(const Package& package,
                                                                    PropertyStreamRange range,
                                                                    std::uint32_t ordinal) {
    ValueResult<LocatedReference> located = locate_reference(package, range, ordinal);
    if (!located) {
        return std::unexpected(located.error());
    }
    const ValueResult<std::int32_t> index = read_index(located->value, package.byte_swapped);
    if (!index) {
        return std::unexpected(index.error());
    }
    const PackageIndexClassification classified = classify_package_index_for(package, *index);
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference package index is outside the package tables",
                                          GSection));
    }
    DecodedReferenceProperty result{};
    result.property_kind = located->kind;
    result.modern_tag = located->modern;
    result.absolute_value_offset = located->absolute_value_offset;
    result.package_index = *index;
    result.valid = classified.valid;
    result.table_index =
        classified.resolved_index >= 0 ? static_cast<std::int32_t>(classified.resolved_index) : -1;
    switch (classified.kind) {
    case PackageIndexKind::null_reference:
        result.null_reference = true;
        break;
    case PackageIndexKind::local_export:
        result.local_export = true;
        break;
    case PackageIndexKind::imported_reference:
        result.imported_reference = true;
        break;
    default:
        result.table_index = -1;
        break;
    }
    return result;
}

ValueResult<DecodedReferenceProperty>
read_stock_modern_reference_property_value(const Package& package, PropertyStreamRange range,
                                           std::uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->stream.root_control_mask != 0U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unsupported reference root framing", GSection));
    }
    for (const TaggedPropertyTag& other : parsed->stream.properties) {
        if (other.has_unknown_flags) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Unknown tag framing in reference stream", GSection));
        }
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Reference property ordinal is out of range", GSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.modern || !tag.has_value_bytes || tag.has_extensions || tag.skipped_serialize ||
        tag.has_binary_or_native_serialize || tag.bool_true || tag.array_index < 0 ||
        tag.type_tree.size() != 1U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Expected a plain modern reference tag", GSection));
    }
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0U || !root.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Reference tag has unsupported type parameters",
                                          GSection));
    }
    std::uint32_t kind = 0U;
    if (tag.root_type_name == "ObjectProperty") {
        kind = static_cast<std::uint32_t>(ReferenceFieldKind::object);
    } else if (tag.root_type_name == "WeakObjectProperty") {
        kind = static_cast<std::uint32_t>(ReferenceFieldKind::weak);
    } else if (tag.root_type_name == "LazyObjectProperty") {
        kind = static_cast<std::uint32_t>(ReferenceFieldKind::lazy);
    } else {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported package-index reference",
                                          GSection));
    }
    if (tag.value_size != GReferenceWidth) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference value must be exactly four bytes", GSection));
    }
    const std::uint64_t absolute = static_cast<std::uint64_t>(range.offset) + tag.value_offset;
    if (absolute > parsed->payload.size() || GReferenceWidth > parsed->payload.size() - absolute) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference value exceeds the export payload", GSection));
    }
    const ValueResult<std::int32_t> index =
        read_index(parsed->payload.subspan(static_cast<std::size_t>(absolute), GReferenceWidth),
                   package.byte_swapped);
    if (!index) {
        return std::unexpected(index.error());
    }
    const PackageIndexClassification classified = classify_package_index_for(package, *index);
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored reference index is outside the package tables",
                                          GSection));
    }
    DecodedReferenceProperty result{};
    result.property_kind = kind;
    result.package_index = *index;
    result.absolute_value_offset = absolute;
    result.modern_tag = true;
    result.valid = true;
    result.table_index =
        classified.resolved_index >= 0 ? static_cast<std::int32_t>(classified.resolved_index) : -1;
    switch (classified.kind) {
    case PackageIndexKind::null_reference:
        result.null_reference = true;
        break;
    case PackageIndexKind::local_export:
        result.local_export = true;
        break;
    case PackageIndexKind::imported_reference:
        result.imported_reference = true;
        break;
    default:
        result.table_index = -1;
        break;
    }
    return result;
}

Status encode_reference_value(const Package& package, std::int32_t package_index,
                              std::span<std::uint8_t> wire) {
    if (wire.size() != GReferenceWidth) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Package, output and four output bytes are required",
                                          GSection));
    }
    if (!classify_package_index_for(package, package_index).valid) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Reference package index is outside the package tables",
                                          GSection));
    }
    write_index(package_index, package.byte_swapped, wire.data());
    return {};
}

ValueResult<DecodedLazyGuidAnnotation>
decode_lazy_guid_annotation(const Package& package, std::span<const std::uint8_t> bytes,
                            std::size_t& consumed) {
    const std::size_t marker_bytes = std::min(bytes.size(), GReferenceWidth);
    const ValueResult<std::uint8_t> present =
        decode_archive_bool32(package.byte_swapped, bytes.subspan(0U, marker_bytes));
    if (!present) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or invalid 32-bit lazy GUID presence marker",
                                          GSection));
    }
    BinaryReader reader(bytes, package.byte_swapped);
    if (!reader.skip(GReferenceWidth)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or invalid 32-bit lazy GUID presence marker",
                                          GSection));
    }
    DecodedLazyGuidAnnotation result{};
    if (*present != 0U) {
        Guid guid{};
        if (!reader.read_guid(guid)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Truncated lazy GUID annotation", GSection));
        }
        if (guid.is_zero()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Lazy GUID annotation is zero", GSection));
        }
        result.has_guid = true;
        result.guid = guid;
    }
    consumed = static_cast<std::size_t>(reader.position());
    return result;
}

Status encode_lazy_guid_annotation(const Package& package, bool has_guid, const Guid& guid,
                                   std::span<std::uint8_t> wire) {
    const std::size_t expected = has_guid ? GReferenceWidth + GGuidByteCount : GReferenceWidth;
    if (wire.size() != expected) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Lazy GUID annotation output size does not match presence", GSection));
    }
    if (has_guid && guid.is_zero()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Present lazy GUID annotation must be nonzero",
                                          GSection));
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_bool32(has_guid);
    if (has_guid) {
        writer.write_guid(guid);
    }
    std::memcpy(wire.data(), writer.bytes().data(), expected);
    return {};
}

Status write_reference_property_value(Package& package, PropertyStreamRange range,
                                      std::uint32_t ordinal, std::uint32_t expected_property_kind,
                                      std::int32_t package_index, bool allow_lazy_retarget) {
    if (expected_property_kind == 0U ||
        expected_property_kind > static_cast<std::uint32_t>(ReferenceFieldKind::lazy)) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Package, range and a supported reference kind are required", GSection));
    }
    ValueResult<LocatedReference> located = locate_reference(package, range, ordinal);
    if (!located) {
        return std::unexpected(located.error());
    }
    const std::uint32_t stored_kind = located->kind;
    if (stored_kind != expected_property_kind) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Requested reference kind does not match the stored tag",
                                          GSection));
    }
    const ValueResult<std::int32_t> original = read_index(located->value, package.byte_swapped);
    if (!original) {
        return std::unexpected(original.error());
    }
    if (!classify_package_index_for(package, *original).valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored reference index is outside the package tables",
                                          GSection));
    }
    if (package_index == *original) {
        return {};
    }
    if (stored_kind == static_cast<std::uint32_t>(ReferenceFieldKind::lazy) && package_index != 0 &&
        !allow_lazy_retarget) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Lazy reference retarget requires a caller-validated GUID annotation", GSection));
    }
    if (!classify_package_index_for(package, package_index).valid) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Replacement index is outside the same package tables",
                                          GSection));
    }
    std::vector<std::uint8_t> next(located->payload.begin(), located->payload.end());
    const std::size_t offset = static_cast<std::size_t>(range.offset);
    if (offset > next.size() || located->value_offset > next.size() - offset ||
        GReferenceWidth > next.size() - offset - located->value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reference value lies outside the export payload",
                                          GSection));
    }
    const std::size_t value_offset = offset + static_cast<std::size_t>(located->value_offset);
    write_index(package_index, package.byte_swapped, next.data() + value_offset);
    const ExportEntry& entry = package.exports[range.export_index];
    return package.set_export_payload(range.export_index, next,
                                      entry.script_serialization_start_offset,
                                      entry.script_serialization_end_offset);
}

Status write_lazy_reference_property_value(Package& package, PropertyStreamRange range,
                                           std::uint32_t ordinal, std::int32_t package_index,
                                           const Guid& target_guid) {
    const bool guid_present = package_index != 0;
    if (!guid_present) {
        if (!target_guid.is_zero()) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "Null lazy reference retarget requires zero GUID words", GSection));
        }
        return write_reference_property_value(
            package, range, ordinal, static_cast<std::uint32_t>(ReferenceFieldKind::lazy), 0, true);
    }
    const std::size_t export_count = package.exports.size();
    const std::int64_t export_index = static_cast<std::int64_t>(package_index) - 1;
    if (export_index < 0 || static_cast<std::size_t>(export_index) >= export_count) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Lazy retarget must point to an existing local export",
                                          GSection));
    }
    const ExportEntry& target = package.exports[static_cast<std::size_t>(export_index)];
    if (!target.has_script_offsets || target.script_serialization_start_offset != 0 ||
        target.script_serialization_end_offset <= 0) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Lazy retarget requires an authoritative target script frame", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(static_cast<std::uint32_t>(export_index), payload) ||
        static_cast<std::uint64_t>(target.script_serialization_end_offset) > payload.size()) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Target export payload does not contain its script boundary", GSection));
    }
    const std::size_t marker_offset =
        static_cast<std::size_t>(target.script_serialization_end_offset);
    std::size_t consumed = 0U;
    const ValueResult<DecodedLazyGuidAnnotation> annotation =
        decode_lazy_guid_annotation(package, payload.subspan(marker_offset), consumed);
    if (!annotation) {
        return std::unexpected(annotation.error());
    }
    if (!annotation->has_guid || annotation->guid != target_guid) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Target object does not carry the caller-validated lazy GUID annotation", GSection));
    }
    return write_reference_property_value(package, range, ordinal,
                                          static_cast<std::uint32_t>(ReferenceFieldKind::lazy),
                                          package_index, true);
}

} // namespace libuasset::property_detail
