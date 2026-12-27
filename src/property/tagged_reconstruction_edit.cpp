// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_reconstruction_edit.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "property/export_resize_transaction.h"
#include "property/object_property_frame.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_writer.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "tagged-value-edit";

/** Prove only the selected struct; unrelated length-framed sibling bytes do not move. */
ValueResult<std::optional<property_detail::KnownTaggedStructShape>>
prove_struct_target(const Package& source, const TaggedReconstructionFrame& frame,
                    std::uint32_t ordinal) {
    const TaggedPropertyStream& stream = frame.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    const std::span<const std::uint8_t> script = frame.script();
    if (!tag.modern || tag.type_tree.size() != 1U || !tag.has_value_bytes ||
        tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || tag.has_extensions || stream.root_control_mask != 0U ||
        stream.root_has_overridden_operation) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Requires an ordinary complete tagged StructProperty",
                                          GSection));
    }
    if (stream.consumed_size != script.size() || tag.tag_offset > script.size() ||
        tag.tag_size > script.size() - tag.tag_offset ||
        tag.value_offset != tag.tag_offset + tag.tag_size ||
        tag.value_size > script.size() - tag.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StructProperty is outside the authoritative script",
                                          GSection));
    }
    ValueResult<property_detail::KnownTaggedStructShape> known =
        property_detail::inspect_known_tagged_struct_value(
            source, tag,
            script.subspan(static_cast<std::size_t>(tag.value_offset),
                           static_cast<std::size_t>(tag.value_size)));
    if (!known) {
        return std::unexpected(known.error());
    }
    return std::optional<property_detail::KnownTaggedStructShape>(std::move(*known));
}

/** Stage one tagged payload with a zero script start and its exact new script end. */
Status commit_tagged_payload(Package& source, std::uint32_t export_index,
                             std::span<const std::uint8_t> replacement, std::size_t script_end,
                             ExportPreflightLayout layout) {
    constexpr std::uint64_t GMaximumScriptEnd =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (script_end > GMaximumScriptEnd) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Tagged script is too large", GSection));
    }
    return commit_export_resize(source, export_index, replacement, 0,
                                static_cast<std::int64_t>(script_end), layout);
}

/** Append the exact non-script annotation after deterministic size validation. */
Status append_script_annotation(std::vector<std::uint8_t>& payload, std::size_t script_end,
                                std::span<const std::uint8_t> annotation) {
    constexpr std::uint64_t GMaximumScriptEnd =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (annotation.size() > payload.max_size() - script_end || script_end > GMaximumScriptEnd ||
        annotation.size() > GMaximumScriptEnd - script_end) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Resized export is too large", GSection));
    }
    payload.insert(payload.end(), annotation.begin(), annotation.end());
    return {};
}

} // namespace

ValueResult<TaggedReconstructionFrame>
open_tagged_reconstruction_frame(const Package& source, std::uint32_t export_index) {
    if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Reconstruction requires authoritative export script offsets", GSection));
    }
    ValueResult<ObjectPropertyFrameRead> read = read_export_property_frame(source, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    if (read->stream_offset != 0 || read->is_class_default_object || !read->has_lazy_guid_marker) {
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "Reconstruction requires a complete ordinary UObject without opaque bytes", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    if (payload.size() != read->native_tail_offset || read->stream_length > payload.size()) {
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "Reconstruction requires a complete ordinary UObject without opaque bytes", GSection));
    }
    if (read->parsed.properties.empty() ||
        read->parsed.properties.size() - 1U > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Invalid number of parsed property tags",
                                          "tagged-property"));
    }
    return TaggedReconstructionFrame{payload, std::move(read->parsed),
                                     static_cast<std::size_t>(read->stream_length)};
}

bool is_tagged_value_ordinal(const TaggedReconstructionFrame& frame,
                             std::uint32_t ordinal) noexcept {
    const std::vector<TaggedPropertyTag>& tags = frame.stream.properties;
    return ordinal < tags.size() && !tags[ordinal].terminator;
}

ValueResult<std::optional<property_detail::KnownTaggedStructShape>>
prove_tagged_edit_target(const Package& source, const TaggedReconstructionFrame& frame,
                         std::uint32_t ordinal) {
    const TaggedPropertyStream& stream = frame.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    if (tag.root_type_name != "StructProperty") {
        const Status proven = prove_reconstructable_tagged_stream(source, stream, frame.script());
        if (!proven) {
            return std::unexpected(proven.error());
        }
        return std::optional<property_detail::KnownTaggedStructShape>{};
    }
    return prove_struct_target(source, frame, ordinal);
}

Status replace_stationary_tagged_struct(Package& source, std::uint32_t export_index,
                                        const TaggedReconstructionFrame& frame,
                                        const TaggedPropertyTag& tag,
                                        const property_detail::KnownTaggedStructShape& expected,
                                        std::span<const std::uint8_t> bytes) {
    if (bytes.size() != tag.value_size) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Tagged StructProperty replacement must keep the existing value size", GSection));
    }
    const std::size_t offset = static_cast<std::size_t>(tag.value_offset);
    if (std::ranges::equal(bytes, frame.script().subspan(offset, bytes.size()))) {
        return {};
    }
    const ValueResult<property_detail::KnownTaggedStructShape> proposed =
        property_detail::inspect_known_tagged_struct_value(source, tag, bytes);
    if (!proposed) {
        return std::unexpected(proposed.error());
    }
    if (*proposed != expected) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Replacement changes the existing tagged struct shape",
                                          GSection));
    }
    std::vector<std::uint8_t> payload(frame.payload.begin(), frame.payload.end());
    std::ranges::copy(bytes, std::span(payload).subspan(offset, bytes.size()).begin());
    return commit_tagged_payload(source, export_index, payload, frame.script_size,
                                 ExportPreflightLayout::stationary);
}

Status reconstruct_tagged_value(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                                TaggedReconstructionFrame& frame,
                                std::span<const std::uint8_t> bytes) {
    TaggedPropertyStream& stream = frame.stream;
    const TaggedPropertyTag& tag = stream.properties[ordinal];
    const Status replacement_proved = prove_reconstructable_tagged_value(source, tag, bytes);
    if (!replacement_proved) {
        return replacement_proved;
    }
    const std::span<const std::uint8_t> script = frame.script();
    if (std::ranges::equal(bytes, script.subspan(static_cast<std::size_t>(tag.value_offset),
                                                 static_cast<std::size_t>(tag.value_size)))) {
        return {};
    }
    // The generic writer treats other explicit overrides as authorization to
    // relocate them. That does not prove opaque offsets in those pending edits.
    if (source.loaded_from_source && bytes.size() != tag.value_size) {
        for (std::size_t index = 0; index < source.export_payload_overrides.size(); ++index) {
            if (index != export_index && source.export_payload_overrides[index]) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation,
                               "Another export has a pending replacement; save and reopen "
                               "before resizing",
                               GSection));
            }
        }
    }
    stream.raw.assign(script.begin(), script.end());
    ValueResult<std::vector<std::uint8_t>> replacement =
        replace_tagged_property_value(stream, ordinal, bytes);
    if (!replacement) {
        return std::unexpected(replacement.error());
    }
    const std::size_t script_end = replacement->size();
    const Status appended = append_script_annotation(*replacement, script_end,
                                                     frame.payload.subspan(frame.script_size));
    if (!appended) {
        return appended;
    }
    return commit_tagged_payload(source, export_index, *replacement, script_end,
                                 ExportPreflightLayout::ordinary);
}

Status resize_tagged_fstring(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                             std::span<const std::uint8_t> wire) {
    ValueResult<TaggedReconstructionFrame> frame =
        open_tagged_reconstruction_frame(source, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    if (!is_tagged_value_ordinal(*frame, ordinal)) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid StrProperty ordinal", GSection));
    }
    const TaggedPropertyTag& tag = frame->stream.properties[ordinal];
    if (tag.root_type_name != "StrProperty") {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a standard StrProperty", GSection));
    }
    const Status supported =
        prove_reconstructable_tagged_stream(source, frame->stream, frame->script());
    if (!supported) {
        return supported;
    }
    return reconstruct_tagged_value(source, export_index, ordinal, *frame, wire);
}

Status edit_tagged_stream(Package& source, std::uint32_t export_index, std::uint32_t ordinal,
                          TaggedStreamEditKind operation, const PropertyTagDescriptor* descriptor,
                          std::span<const std::uint8_t> value) {
    if ((operation == TaggedStreamEditKind::replace || operation == TaggedStreamEditKind::insert) &&
        descriptor == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Stream edit requires a tag descriptor", GSection));
    }
    ValueResult<TaggedReconstructionFrame> frame =
        open_tagged_reconstruction_frame(source, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    const ExportEntry original_entry = source.exports.entries()[export_index];
    const std::span<const std::uint8_t> old_payload = frame->payload;
    const Status old_proof = prove_offset_independent_uobject(source, original_entry, old_payload);
    if (!old_proof) {
        return old_proof;
    }
    TaggedPropertyStream& stream = frame->stream;
    const std::span<const std::uint8_t> script = frame->script();
    stream.raw.assign(script.begin(), script.end());
    PropertyTagEncodingContext context{&source, nullptr};
    ValueResult<std::vector<std::uint8_t>> edited =
        std::unexpected(make_error(ErrorCategory::internal_error, "Unset stream edit"));
    switch (operation) {
    case TaggedStreamEditKind::replace:
        edited = replace_tagged_property_entry(stream, ordinal, *descriptor, value, context);
        break;
    case TaggedStreamEditKind::insert:
        edited = insert_tagged_property_entry(stream, ordinal, *descriptor, value, context);
        break;
    case TaggedStreamEditKind::remove:
        edited = remove_tagged_property_entry(stream, ordinal);
        break;
    default:
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Unknown stream edit operation", GSection));
    }
    if (!edited) {
        return std::unexpected(edited.error());
    }
    const std::uint64_t script_end = edited->size();
    const Status appended = append_script_annotation(*edited, static_cast<std::size_t>(script_end),
                                                     old_payload.subspan(frame->script_size));
    if (!appended) {
        return appended;
    }
    ExportEntry proposed_entry = original_entry;
    proposed_entry.script_serialization_start_offset = 0;
    proposed_entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    const Status new_proof = prove_offset_independent_uobject(source, proposed_entry, *edited);
    if (!new_proof) {
        return new_proof;
    }
    return commit_tagged_payload(source, export_index, *edited,
                                 static_cast<std::size_t>(script_end),
                                 ExportPreflightLayout::ordinary);
}

} // namespace libuasset
