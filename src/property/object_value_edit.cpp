// SPDX-License-Identifier: MPL-2.0

#include "property/object_value_edit.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "core/numeric_types.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "package/package_writer.h"
#include "property/export_resize_transaction.h"
#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"
#include "property/tagged_reconstruction_edit.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_constants.h"
#include "property/typed_property_access.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "object-value-edit";
constexpr std::size_t GReferencePropertyWireBytes = sizeof(std::int32_t);

bool is_reference_property_type(std::string_view name) noexcept {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "InterfaceProperty" ||
           name == "WeakObjectProperty" || name == "LazyObjectProperty";
}

Error edit_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

/** Resolves a canonical object path or null request through existing package lookups. */
ValueResult<std::int32_t> reference_index_for(const Package& package,
                                              const ObjectValueEditValue& value) {
    if (value.reference_is_null) {
        return 0;
    }
    if (value.reference_path.empty()) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path must be non-empty or NULL"));
    }
    const ValueResult<PackageLookupMatch> match =
        find_object_path_matches(package, value.reference_path);
    if (!match) {
        return std::unexpected(match.error());
    }
    if (match->match_count > 1U) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path is ambiguous in package tables"));
    }
    const std::string package_path = package.summary.package_name.is_semantically_empty()
                                         ? std::string()
                                         : package.summary.package_name.to_utf8();
    const bool is_package_path =
        !package_path.empty() && object_paths_equal(package_path, value.reference_path);
    if (match->match_count == 0U) {
        // The package path has no reference row of its own: it encodes as index 0.
        if (is_package_path) {
            return std::int32_t{0};
        }
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path does not match a package object"));
    }
    if (is_package_path) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference edit path is ambiguous in package tables"));
    }
    if (match->index >= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                          "Reference package index exceeds the package range"));
    }
    return match->is_export ? static_cast<std::int32_t>(match->index) + 1
                            : -static_cast<std::int32_t>(match->index) - 1;
}

/** Private semantic conversion constrained by the target's existing numeric codec type. */
ValueResult<NumericValue> numeric_value_for(const ObjectValueEdit& edit, const NumericType& type) {
    NumericValue result{};
    result.kind = type.kind;
    switch (type.kind) {
    case NumericKind::int8:
    case NumericKind::int16:
    case NumericKind::int32:
    case NumericKind::int64:
        if (edit.kind != ObjectValueEditKind::signed_integer) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not a signed integer"));
        }
        break;
    case NumericKind::uint16:
    case NumericKind::uint32:
    case NumericKind::uint64:
        if (edit.kind != ObjectValueEditKind::unsigned_integer) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not an unsigned integer"));
        }
        break;
    case NumericKind::float32:
        if (edit.kind != ObjectValueEditKind::floating_point) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not floating point"));
        }
        result.value.f32 = edit.value.float_bits;
        return result;
    case NumericKind::float64:
        if (edit.kind != ObjectValueEditKind::floating_point) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not floating point"));
        }
        result.value.f64 = edit.value.floating_point;
        return result;
    default:
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation, "Stored numeric type is unsupported"));
    }
    switch (type.kind) {
    case NumericKind::int8:
        if (edit.value.signed_integer < std::numeric_limits<std::int8_t>::min() ||
            edit.value.signed_integer > std::numeric_limits<std::int8_t>::max()) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement int8 is out of range"));
        }
        result.value.i8 = static_cast<std::int8_t>(edit.value.signed_integer);
        break;
    case NumericKind::int16:
        if (edit.value.signed_integer < std::numeric_limits<std::int16_t>::min() ||
            edit.value.signed_integer > std::numeric_limits<std::int16_t>::max()) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement int16 is out of range"));
        }
        result.value.i16 = static_cast<std::int16_t>(edit.value.signed_integer);
        break;
    case NumericKind::int32:
        if (edit.value.signed_integer < std::numeric_limits<std::int32_t>::min() ||
            edit.value.signed_integer > std::numeric_limits<std::int32_t>::max()) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement int32 is out of range"));
        }
        result.value.i32 = static_cast<std::int32_t>(edit.value.signed_integer);
        break;
    case NumericKind::int64:
        result.value.i64 = edit.value.signed_integer;
        break;
    case NumericKind::uint16:
        if (edit.value.unsigned_integer > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement uint16 is out of range"));
        }
        result.value.u16 = static_cast<std::uint16_t>(edit.value.unsigned_integer);
        break;
    case NumericKind::uint32:
        if (edit.value.unsigned_integer > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement uint32 is out of range"));
        }
        result.value.u32 = static_cast<std::uint32_t>(edit.value.unsigned_integer);
        break;
    case NumericKind::uint64:
        result.value.u64 = edit.value.unsigned_integer;
        break;
    default:
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation, "Stored numeric type is unsupported"));
    }
    return result;
}

struct SnapshotBinding {
    ObjectPropertyFrameRead frame;
    std::vector<std::uint8_t> raw;
};

/** Validate retained snapshot storage and exact tag/value bounds without live reads. */
ValueResult<SnapshotBinding> retain_snapshot(const ObjectPropertySnapshot& snapshot) {
    const ObjectPropertyFrameRead& frame = snapshot.frame;
    const std::size_t count = snapshot.entries.size();
    const std::vector<TaggedPropertyTag>& tags = frame.parsed.properties;
    if (count == 0U || count == std::numeric_limits<std::size_t>::max() ||
        tags.size() != count + 1U || !tags.back().terminator ||
        frame.parsed.raw.size() != frame.stream_length ||
        frame.parsed.consumed_size != frame.stream_length || !frame.class_stream ||
        frame.parsed.root_control_mask != 0U || frame.parsed.root_has_overridden_operation ||
        frame.stream_offset > std::numeric_limits<std::uint64_t>::max() - frame.stream_length ||
        frame.stream_length >
            std::numeric_limits<std::uint64_t>::max() - frame.native_tail_offset ||
        frame.export_index > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(edit_error(ErrorCategory::preservation,
                                          "Object property snapshot frame is unsupported"));
    }
    std::uint64_t cursor = frame.parsed.has_root_class_control ? 1U : 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        const ObjectPropertyEntry& entry = snapshot.entries[index];
        const TaggedPropertyTag& tag = tags[index];
        const std::uint64_t value_offset =
            tag.root_type_name == "BoolProperty" ? tag.tag_offset : tag.value_offset;
        const std::uint64_t value_size = tag.root_type_name == "BoolProperty" ? 0U : tag.value_size;
        if (entry.ordinal != index || tag.terminator || tag.tag_offset != cursor ||
            tag.tag_offset > frame.stream_length ||
            tag.tag_size > frame.stream_length - tag.tag_offset ||
            (tag.root_type_name != "BoolProperty" &&
             (!tag.has_value_bytes || tag.value_offset != tag.tag_offset + tag.tag_size ||
              tag.value_offset > frame.stream_length ||
              tag.value_size > frame.stream_length - tag.value_offset ||
              value_size != static_cast<std::uint64_t>(tag.size))) ||
            (tag.root_type_name == "BoolProperty" &&
             (tag.has_value_bytes || tag.size != 0 || tag.value_offset != 0U ||
              tag.value_size != 0U)) ||
            entry.name_text.empty() || entry.root_type_text.empty()) {
            return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                              "Snapshot property entry is invalid"));
        }
        cursor = tag.root_type_name == "BoolProperty" ? tag.tag_offset + tag.tag_size
                                                      : value_offset + value_size;
        if (cursor > frame.stream_length) {
            return std::unexpected(
                edit_error(ErrorCategory::malformed_property, "Snapshot property exceeds stream"));
        }
    }
    if (tags.back().tag_offset != cursor ||
        tags.back().tag_offset != frame.parsed.terminator_offset ||
        tags.back().tag_offset > frame.stream_length ||
        tags.back().tag_size > frame.stream_length - tags.back().tag_offset ||
        tags.back().tag_offset + tags.back().tag_size != frame.stream_length) {
        return std::unexpected(
            edit_error(ErrorCategory::malformed_property, "Snapshot terminator is not exact"));
    }
    return SnapshotBinding{frame, frame.parsed.raw};
}

/** Re-read one authoritative frame and require the complete stream to match. */
ValueResult<ObjectPropertyFrameRead> read_matching_stream(const Package& package,
                                                          const SnapshotBinding& expected) {
    ValueResult<ObjectPropertyFrameRead> current =
        read_export_property_frame(package, expected.frame.export_index);
    if (!current) {
        return std::unexpected(current.error());
    }
    const ObjectPropertyFrameRead& frame = *current;
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(expected.frame.export_index, payload) ||
        frame.export_index != expected.frame.export_index ||
        frame.stream_offset != expected.frame.stream_offset ||
        frame.stream_length != expected.frame.stream_length ||
        frame.native_tail_offset != expected.frame.native_tail_offset ||
        frame.lazy_guid != expected.frame.lazy_guid ||
        frame.class_stream != expected.frame.class_stream ||
        frame.is_class_default_object != expected.frame.is_class_default_object ||
        frame.has_lazy_guid_marker != expected.frame.has_lazy_guid_marker ||
        frame.has_lazy_guid != expected.frame.has_lazy_guid ||
        frame.parsed.byte_swapped != expected.frame.parsed.byte_swapped ||
        frame.parsed.has_root_class_control != expected.frame.parsed.has_root_class_control ||
        frame.parsed.root_control_mask != expected.frame.parsed.root_control_mask ||
        frame.parsed.root_has_overridden_operation !=
            expected.frame.parsed.root_has_overridden_operation ||
        frame.parsed.root_overridden_operation != expected.frame.parsed.root_overridden_operation ||
        frame.parsed.terminator_offset != expected.frame.parsed.terminator_offset ||
        frame.parsed.consumed_size != expected.frame.parsed.consumed_size ||
        frame.stream_offset > payload.size() ||
        frame.stream_length > payload.size() - frame.stream_offset ||
        !std::ranges::equal(payload.subspan(static_cast<std::size_t>(frame.stream_offset),
                                            static_cast<std::size_t>(frame.stream_length)),
                            expected.raw)) {
        return std::unexpected(edit_error(
            ErrorCategory::preservation,
            "Object property snapshot no longer matches the complete authoritative stream"));
    }
    if (frame.parsed.properties.size() != expected.frame.parsed.properties.size()) {
        return std::unexpected(
            edit_error(ErrorCategory::malformed_property, "Authoritative tag count is invalid"));
    }
    current->parsed.raw = expected.raw;
    return std::move(*current);
}

bool same_tag(const TaggedPropertyTag& left, const TaggedPropertyTag& right) {
    return left.root_type_name == right.root_type_name && left.name == right.name &&
           left.name_text == right.name_text && left.modern == right.modern &&
           left.legacy_type == right.legacy_type && left.has_array_index == right.has_array_index &&
           left.array_index == right.array_index && left.size == right.size &&
           left.flags == right.flags && left.has_property_guid == right.has_property_guid &&
           left.property_guid == right.property_guid &&
           left.has_extensions == right.has_extensions &&
           left.extension_mask == right.extension_mask &&
           left.has_overridable_information == right.has_overridable_information &&
           left.overridden_property_operation == right.overridden_property_operation &&
           left.has_external_objects == right.has_external_objects &&
           left.has_legacy_bool_value == right.has_legacy_bool_value &&
           left.legacy_bool_value == right.legacy_bool_value &&
           left.bool_wire_offset == right.bool_wire_offset &&
           left.bool_wire_mask == right.bool_wire_mask && left.tag_offset == right.tag_offset &&
           left.tag_size == right.tag_size && left.has_value_bytes == right.has_value_bytes &&
           left.value_offset == right.value_offset && left.value_size == right.value_size;
}

/** Re-check the selected tag+value positions and retained bytes after stream matching. */
Status verify_selected(const SnapshotBinding& expected, const ObjectPropertyFrameRead& current,
                       std::uint32_t ordinal) {
    const TaggedPropertyTag& before = expected.frame.parsed.properties[ordinal];
    const TaggedPropertyTag& tag = current.parsed.properties[ordinal];
    const std::span<const std::uint8_t> retained(expected.raw);
    const std::span<const std::uint8_t> raw(current.parsed.raw);
    if (same_tag(before, tag) && !tag.terminator &&
        std::ranges::equal(retained.subspan(static_cast<std::size_t>(before.tag_offset),
                                            static_cast<std::size_t>(before.tag_size)),
                           raw.subspan(static_cast<std::size_t>(tag.tag_offset),
                                       static_cast<std::size_t>(tag.tag_size))) &&
        (before.root_type_name == "BoolProperty" ||
         std::ranges::equal(retained.subspan(static_cast<std::size_t>(before.value_offset),
                                             static_cast<std::size_t>(before.value_size)),
                            raw.subspan(static_cast<std::size_t>(tag.value_offset),
                                        static_cast<std::size_t>(tag.value_size))))) {
        return {};
    }
    return std::unexpected(edit_error(ErrorCategory::preservation,
                                      "Selected object property tag and value are stale"));
}

/** Explicitly reject unsupported encodings and types for the selected property. */
Status check_selected_supported(const TaggedPropertyTag& tag) {
    if (tag.terminator || tag.skipped_serialize || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize || tag.has_overridable_information ||
        tag.has_external_objects || tag.has_legacy_inner_type || tag.has_legacy_value_type ||
        tag.has_legacy_struct_name || tag.has_legacy_struct_guid || tag.has_legacy_enum_name) {
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Selected property encoding is unsupported"));
    }
    const bool plain_type = tag.modern ? tag.type_tree.size() == 1U &&
                                             tag.type_tree.front().children.empty() &&
                                             tag.type_tree.front().name.number == 0
                                       : tag.legacy_type.number == 0;
    if (tag.root_type_name == "BoolProperty") {
        const bool plain = tag.modern ? plain_type : plain_type && tag.has_legacy_bool_value;
        const std::uint8_t expected_mask =
            tag.modern ? GTagFlagBoolTrue : static_cast<std::uint8_t>(0x01U);
        if (!plain || tag.has_value_bytes || tag.size != 0 || tag.bool_wire_mask != expected_mask ||
            tag.bool_wire_offset < tag.tag_offset ||
            tag.bool_wire_offset - tag.tag_offset >= tag.tag_size) {
            return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                              "Selected BoolProperty encoding is unsupported"));
        }
        return {};
    }
    if (!tag.has_value_bytes || tag.value_offset != tag.tag_offset + tag.tag_size) {
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Selected property has no bounded inline value"));
    }
    if (tag.root_type_name == "StrProperty") {
        if (!plain_type || !tag.modern || tag.bool_true || tag.has_array_index ||
            tag.has_property_guid) {
            return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                              "Selected StrProperty encoding is unsupported"));
        }
        return {};
    }
    if (tag.root_type_name == "NameProperty") {
        if (!plain_type || tag.bool_true ||
            tag.value_size != property_detail::GNamePropertyWireBytes) {
            return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                              "Selected NameProperty encoding is unsupported"));
        }
        return {};
    }
    if (is_reference_property_type(tag.root_type_name)) {
        if (!plain_type || tag.bool_true || tag.array_index < 0 ||
            tag.value_size != GReferencePropertyWireBytes) {
            return std::unexpected(
                edit_error(ErrorCategory::unsupported_operation,
                           "Selected reference property encoding is unsupported"));
        }
        return {};
    }
    const NumericType* type = numeric_type(tag.root_type_name);
    if (type == nullptr || !plain_type || tag.bool_true || tag.value_size != type->width) {
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation,
                       "Selected property is not a supported fixed-width scalar"));
    }
    return {};
}

/** Decode exactly one FString with the established reader and ensure full consumption. */
ValueResult<FString> read_exact_fstring(const Package& package,
                                        std::span<const std::uint8_t> wire) {
    BinaryReader reader(wire, package.byte_swapped);
    ValueResult<FString> value = reader.read_fstring(package.limits);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (reader.remaining() != 0U) {
        return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                          "FString does not consume its value span"));
    }
    return value;
}

std::optional<NumericType> numeric_type_for_value_kind(std::uint32_t kind) {
    std::string_view name;
    switch (kind) {
    case GValueKindInt8:
        name = "Int8Property";
        break;
    case GValueKindInt16:
        name = "Int16Property";
        break;
    case GValueKindInt32:
        name = "IntProperty";
        break;
    case GValueKindInt64:
        name = "Int64Property";
        break;
    case GValueKindUint16:
        name = "UInt16Property";
        break;
    case GValueKindUint32:
        name = "UInt32Property";
        break;
    case GValueKindUint64:
        name = "UInt64Property";
        break;
    case GValueKindFloat:
        name = "FloatProperty";
        break;
    case GValueKindDouble:
        name = "DoubleProperty";
        break;
    default:
        return std::nullopt;
    }
    return *numeric_type(name);
}

Status validate_nested_numeric_leaf(const Package& package, const TaggedPropertyTag& root_tag,
                                    const DecodedPropertyValue& document, std::uint32_t node_index,
                                    const ObjectValueEdit& edit,
                                    const property_detail::KnownTaggedStructShape& shape,
                                    NumericType& out_type) {
    if (node_index == 0U || node_index >= document.nodes.size() ||
        document.nodes[0].kind != GValueKindStruct || document.nodes[0].role != GValueRoleRoot ||
        root_tag.root_type_name != "StructProperty" || !root_tag.has_value_bytes ||
        document.value_bytes.size() != root_tag.value_size ||
        document.value_bytes.size() != document.nodes[0].value_size) {
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Selected tree is not an exact root struct value"));
    }
    const DecodedValueNode& node = document.nodes[node_index];
    const std::optional<NumericType> type = numeric_type_for_value_kind(node.kind);
    if (node.role != GValueRoleField || node.parent_index != 0U || !type ||
        (node.flags & GValueFlagConverted) != 0U || node.value_size != type->width ||
        node.numeric.kind != type->kind) {
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation,
                       "Nested edit requires a direct fixed-width numeric struct field"));
    }
    const std::string_view type_name = type->name;
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> nested =
        parse_tagged_property_stream(document.value_bytes, false, versions, package.names,
                                     package.limits, diagnostics, package.byte_swapped, false);
    if (!nested || nested->consumed_size != document.value_bytes.size() ||
        nested->root_control_mask != 0U || nested->root_has_overridden_operation) {
        return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                          "Decoded struct body is not an exact tagged stream"));
    }
    const TaggedPropertyTag* matched = nullptr;
    for (const TaggedPropertyTag& tag : nested->properties) {
        if (!tag.terminator && tag.root_type_name == type_name &&
            tag.value_offset == node.value_offset && tag.value_size == node.value_size) {
            if (matched != nullptr) {
                return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                                  "Nested numeric field identity is ambiguous"));
            }
            matched = &tag;
        }
    }
    if (matched == nullptr) {
        return std::unexpected(edit_error(ErrorCategory::preservation,
                                          "Selected nested numeric field bytes are stale"));
    }
    const bool proved_record = std::ranges::any_of(
        shape.ordered_records, [&](const property_detail::StrictTaggedStructRecord& record) {
            return !record.terminator && record.value_offset == node.value_offset &&
                   record.value_size == node.value_size &&
                   record.header.size() == matched->tag_size &&
                   std::ranges::equal(record.header,
                                      std::span<const std::uint8_t>(document.value_bytes)
                                          .subspan(static_cast<std::size_t>(matched->tag_offset),
                                                   static_cast<std::size_t>(matched->tag_size)));
        });
    if (!proved_record) {
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation,
                       "Nested numeric field is outside the proved struct shape"));
    }
    const ValueResult<NumericValue> old_value = decode_numeric_scalar(
        *type, package.byte_swapped,
        std::span<const std::uint8_t>(document.value_bytes)
            .subspan(static_cast<std::size_t>(node.value_offset), type->width));
    if (!old_value) {
        return std::unexpected(old_value.error());
    }
    const ValueResult<NumericValue> replacement = numeric_value_for(edit, *type);
    if (!replacement) {
        return std::unexpected(replacement.error());
    }
    out_type = *type;
    return {};
}

/** Reuse the existing stationary preflight as the no-op and publication proof. */
Status check_stationary(Package& package) {
    const ValueResult<WriteResult> proof = serialize_stationary_package(package);
    return proof ? Status{} : Status{std::unexpected(proof.error())};
}

/** Preserve package state on failure, then prove the original layout before publishing.
 *
 * The source layout is checked after the authoritative commit with the existing
 * script bounds retained so a same-width edit keeps its range; a writer that
 * cannot preserve header/export/tail positions leaves the bytes unchanged.
 * An exception during that preflight unwinds through the shared transaction.
 */
Status commit_spot(Package& package, const ObjectPropertyFrameRead& frame,
                   std::vector<std::uint8_t> replacement) {
    const ExportEntry& entry = package.exports.entries()[frame.export_index];
    return commit_export_resize(
        package, frame.export_index, replacement, entry.script_serialization_start_offset,
        entry.script_serialization_end_offset, ExportPreflightLayout::stationary);
}

} // namespace

Status apply_object_value_edit(Package& package, const ObjectPropertySnapshot& snapshot,
                               const ObjectValueEdit& edit) {
    const ValueResult<SnapshotBinding> retained = retain_snapshot(snapshot);
    if (!retained) {
        return std::unexpected(retained.error());
    }
    if (edit.ordinal >= snapshot.entries.size()) {
        return std::unexpected(
            edit_error(ErrorCategory::invalid_argument, "Object property ordinal is out of range"));
    }
    ValueResult<ObjectPropertyFrameRead> current = read_matching_stream(package, *retained);
    if (!current) {
        return std::unexpected(current.error());
    }
    const Status target_matches = verify_selected(*retained, *current, edit.ordinal);
    if (!target_matches) {
        return target_matches;
    }
    const TaggedPropertyTag& tag = current->parsed.properties[edit.ordinal];
    const Status supported = check_selected_supported(tag);
    if (!supported) {
        return supported;
    }
    if (tag.root_type_name != "BoolProperty") {
        const Status proven =
            prove_reconstructable_tagged_stream(package, current->parsed, current->parsed.raw);
        if (!proven) {
            return proven;
        }
    }
    const std::span<const std::uint8_t> value_wire =
        tag.root_type_name == "BoolProperty"
            ? std::span<const std::uint8_t>{}
            : std::span<const std::uint8_t>(current->parsed.raw)
                  .subspan(static_cast<std::size_t>(tag.value_offset),
                           static_cast<std::size_t>(tag.value_size));
    if (tag.root_type_name != "BoolProperty") {
        const Status value_proved = prove_reconstructable_tagged_value(package, tag, value_wire);
        if (!value_proved) {
            return value_proved;
        }
    }
    const PropertyStreamRange range{current->stream_offset, current->stream_length,
                                    current->export_index,
                                    static_cast<std::uint8_t>(current->class_stream ? 1U : 0U)};
    if (tag.root_type_name == "BoolProperty") {
        if (edit.kind != ObjectValueEditKind::boolean) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument, "Replacement value is not a Boolean"));
        }
        ValueResult<BoolPropertyField> field =
            locate_bool_property_field(package, range, edit.ordinal);
        if (!field) {
            return std::unexpected(field.error());
        }
        if (field->offset !=
                current->stream_offset + static_cast<std::size_t>(tag.bool_wire_offset) ||
            field->mask != tag.bool_wire_mask) {
            return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                              "Located bool does not match authoritative tag"));
        }
        const std::uint8_t old_value = (field->export_bytes[field->offset] & field->mask) ? 1U : 0U;
        if (edit.value.boolean == (old_value != 0U)) {
            return check_stationary(package);
        }
        std::vector<std::uint8_t> replacement = copy_export_payload(field->export_bytes);
        std::uint8_t& byte = replacement[field->offset];
        byte = static_cast<std::uint8_t>((byte & ~field->mask) |
                                         (edit.value.boolean ? field->mask : 0U));
        return commit_spot(package, *current, std::move(replacement));
    }
    if (tag.root_type_name == "StrProperty") {
        ValueResult<FString> existing = read_exact_fstring(package, value_wire);
        if (!existing) {
            return std::unexpected(existing.error());
        }
        if (edit.kind != ObjectValueEditKind::string) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not a StrProperty"));
        }
        BinaryWriter writer(package.byte_swapped);
        const Status encoded = writer.write_fstring(edit.value.string);
        if (!encoded) {
            return encoded;
        }
        if (writer.size() != value_wire.size()) {
            return resize_tagged_fstring(package, current->export_index, edit.ordinal,
                                         writer.bytes());
        }
        if (std::ranges::equal(writer.bytes(), value_wire)) {
            return check_stationary(package);
        }
        const std::size_t offset =
            current->stream_offset + static_cast<std::size_t>(tag.value_offset);
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(current->export_index, payload)) {
            return std::unexpected(
                edit_error(ErrorCategory::malformed_property, "Export payload is unavailable"));
        }
        std::vector<std::uint8_t> replacement = copy_export_payload(payload);
        std::copy(writer.bytes().begin(), writer.bytes().end(),
                  replacement.begin() + static_cast<std::ptrdiff_t>(offset));
        return commit_spot(package, *current, std::move(replacement));
    }
    if (tag.root_type_name == "NameProperty") {
        if (edit.kind != ObjectValueEditKind::name) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not a NameProperty"));
        }
        const ValueResult<NameRef> existing =
            property_detail::read_bare_name_property(package, value_wire);
        if (!existing) {
            return std::unexpected(existing.error());
        }
        if (!property_detail::name_property_index_exists(package, edit.value.name.index)) {
            return std::unexpected(
                edit_error(ErrorCategory::invalid_argument,
                           "Replacement name index is outside the package table"));
        }
        if (*existing == edit.value.name) {
            return check_stationary(package);
        }
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(current->export_index, payload)) {
            return std::unexpected(
                edit_error(ErrorCategory::malformed_property, "Export payload is unavailable"));
        }
        const std::size_t offset =
            current->stream_offset + static_cast<std::size_t>(tag.value_offset);
        std::vector<std::uint8_t> replacement = copy_export_payload(payload);
        property_detail::write_validated_bare_name_property(
            package, edit.value.name,
            std::span<std::uint8_t>(replacement)
                .subspan(offset, property_detail::GNamePropertyWireBytes));
        return commit_spot(package, *current, std::move(replacement));
    }
    if (is_reference_property_type(tag.root_type_name)) {
        if (edit.kind != ObjectValueEditKind::reference) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement value is not a reference"));
        }
        const ValueResult<std::int32_t> replacement_index =
            reference_index_for(package, edit.value);
        if (!replacement_index) {
            return std::unexpected(replacement_index.error());
        }
        BinaryReader reader(value_wire, package.byte_swapped);
        std::int32_t current_index = 0;
        if (!reader.read_i32(current_index) || reader.remaining() != 0U) {
            return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                              "Stored reference value is not four bytes"));
        }
        const PackageIndexClassification stored_class = classify_package_index(
            current_index, static_cast<std::int32_t>(package.exports.entries().size()),
            static_cast<std::int32_t>(package.imports.entries().size()));
        if (!stored_class.valid) {
            return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                              "Stored reference index is outside package tables"));
        }
        if (*replacement_index == current_index) {
            return check_stationary(package);
        }
        if (tag.root_type_name == "LazyObjectProperty" && *replacement_index != 0) {
            return std::unexpected(
                edit_error(ErrorCategory::unsupported_operation,
                           "Lazy reference retarget requires caller-validated GUID proof"));
        }
        const PackageIndexClassification replacement_class = classify_package_index(
            *replacement_index, static_cast<std::int32_t>(package.exports.entries().size()),
            static_cast<std::int32_t>(package.imports.entries().size()));
        if (!replacement_class.valid) {
            return std::unexpected(edit_error(ErrorCategory::invalid_argument,
                                              "Replacement index is outside package tables"));
        }
        BinaryWriter writer(package.byte_swapped);
        writer.write_i32(*replacement_index);
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(current->export_index, payload)) {
            return std::unexpected(
                edit_error(ErrorCategory::malformed_property, "Export payload is unavailable"));
        }
        const std::size_t offset =
            current->stream_offset + static_cast<std::size_t>(tag.value_offset);
        std::vector<std::uint8_t> replacement = copy_export_payload(payload);
        std::copy(writer.bytes().begin(), writer.bytes().end(),
                  replacement.begin() + static_cast<std::ptrdiff_t>(offset));
        return commit_spot(package, *current, std::move(replacement));
    }
    ValueResult<NumericPropertyField> field =
        locate_numeric_property_field(package, range, edit.ordinal);
    if (!field) {
        return std::unexpected(field.error());
    }
    if (field->offset != current->stream_offset + static_cast<std::size_t>(tag.value_offset) ||
        numeric_type(tag.root_type_name) != field->type) {
        return std::unexpected(edit_error(ErrorCategory::malformed_property,
                                          "Located numeric does not match authoritative tag"));
    }
    const ValueResult<NumericValue> replacement_value = numeric_value_for(edit, *field->type);
    if (!replacement_value) {
        return std::unexpected(replacement_value.error());
    }
    const std::span<const std::uint8_t> wire =
        field->export_bytes.subspan(field->offset, field->type->width);
    const ValueResult<NumericValue> old_value =
        decode_numeric_scalar(*field->type, package.byte_swapped, wire);
    if (!old_value) {
        return std::unexpected(old_value.error());
    }
    std::vector<std::uint8_t> replacement = copy_export_payload(field->export_bytes);
    const std::span<std::uint8_t> target(replacement.data() + field->offset, field->type->width);
    const Status encoded =
        encode_numeric_scalar(*field->type, package.byte_swapped, *replacement_value, target);
    if (!encoded) {
        return encoded;
    }
    if (std::ranges::equal(target, wire)) {
        return check_stationary(package);
    }
    return commit_spot(package, *current, std::move(replacement));
}

Status apply_object_nested_numeric_edit(Package& package, const ObjectPropertySnapshot& snapshot,
                                        const DecodedPropertyValue& document,
                                        std::uint32_t node_index, const ObjectValueEdit& edit) {
    const ValueResult<SnapshotBinding> retained = retain_snapshot(snapshot);
    if (!retained) {
        return std::unexpected(retained.error());
    }
    if (edit.ordinal >= snapshot.entries.size()) {
        return std::unexpected(
            edit_error(ErrorCategory::invalid_argument, "Object property ordinal is out of range"));
    }
    ValueResult<ObjectPropertyFrameRead> current = read_matching_stream(package, *retained);
    if (!current) {
        return std::unexpected(current.error());
    }
    const Status target_matches = verify_selected(*retained, *current, edit.ordinal);
    if (!target_matches) {
        return target_matches;
    }
    const TaggedPropertyTag& root_tag = current->parsed.properties[edit.ordinal];
    if (root_tag.root_type_name != "StructProperty" ||
        !std::ranges::equal(document.value_bytes,
                            std::span<const std::uint8_t>(current->parsed.raw)
                                .subspan(static_cast<std::size_t>(root_tag.value_offset),
                                         static_cast<std::size_t>(root_tag.value_size)))) {
        return std::unexpected(edit_error(ErrorCategory::preservation,
                                          "Decoded struct bytes do not match the snapshot"));
    }
    std::span<const std::uint8_t> payload;
    if (current->stream_offset != 0U || current->is_class_default_object ||
        !current->has_lazy_guid_marker ||
        !package.get_export_payload(current->export_index, payload) ||
        payload.size() != current->native_tail_offset || current->stream_length > payload.size()) {
        return std::unexpected(
            edit_error(ErrorCategory::unsupported_operation,
                       "Nested numeric edit requires a complete ordinary UObject frame"));
    }
    TaggedReconstructionFrame frame{payload, std::move(current->parsed),
                                    static_cast<std::size_t>(current->stream_length)};
    ValueResult<std::optional<TaggedStructShape>> shape =
        prove_tagged_edit_target(package, frame, edit.ordinal);
    if (!shape) {
        return std::unexpected(shape.error());
    }
    if (!*shape) {
        return std::unexpected(edit_error(ErrorCategory::unsupported_operation,
                                          "Nested numeric edit requires a proved struct target"));
    }
    NumericType type{};
    const Status leaf = validate_nested_numeric_leaf(package, frame.stream.properties[edit.ordinal],
                                                     document, node_index, edit, **shape, type);
    if (!leaf) {
        return leaf;
    }
    const ValueResult<NumericValue> replacement = numeric_value_for(edit, type);
    if (!replacement) {
        return std::unexpected(replacement.error());
    }
    std::vector<std::uint8_t> body = document.value_bytes;
    const std::span<std::uint8_t> target = std::span<std::uint8_t>(body).subspan(
        static_cast<std::size_t>(document.nodes[node_index].value_offset), type.width);
    const Status encoded = encode_numeric_scalar(type, package.byte_swapped, *replacement, target);
    if (!encoded) {
        return encoded;
    }
    return replace_stationary_tagged_struct(package, snapshot.frame.export_index, frame,
                                            frame.stream.properties[edit.ordinal], **shape, body);
}

} // namespace libuasset
