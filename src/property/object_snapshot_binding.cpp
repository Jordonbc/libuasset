// SPDX-License-Identifier: MPL-2.0

#include "property/object_snapshot_binding.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "property/property_fnv1a.h"
#include "property/property_tag_predicates.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "object-values";

Error binding_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

using property_digest_detail::fnv1a_mix_text;
using property_digest_detail::fnv1a_mix_word;
using property_digest_detail::kFnv1aOffsetBasis;

} // namespace

/** Digest of package metadata that controls name/version/wire interpretation. */
std::uint64_t snapshot_interpretation_digest(const Package& package) {
    std::uint64_t digest = kFnv1aOffsetBasis;
    const PackageFileVersion& versions = package.summary.versions;
    fnv1a_mix_word(digest, package.byte_swapped ? 1U : 0U);
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(
                               static_cast<std::uint32_t>(versions.legacy_file_version)));
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(static_cast<std::uint32_t>(versions.ue4)));
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(static_cast<std::uint32_t>(versions.ue5)));
    fnv1a_mix_word(digest,
                   static_cast<std::uint64_t>(static_cast<std::uint32_t>(versions.licensee)));
    for (const CustomVersionEntry& entry : package.summary.custom_versions.entries()) {
        fnv1a_mix_word(digest, entry.key.a);
        fnv1a_mix_word(digest, entry.key.b);
        fnv1a_mix_word(digest, entry.key.c);
        fnv1a_mix_word(digest, entry.key.d);
        fnv1a_mix_word(digest,
                       static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.version)));
    }
    for (const NameEntry& entry : package.names) {
        fnv1a_mix_text(digest, entry.name.to_utf8());
    }
    fnv1a_mix_text(digest, package.summary.package_name.to_utf8());
    fnv1a_mix_word(digest, package.imports.size());
    for (const ImportEntry& entry : package.imports) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.class_package.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.class_package.number));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.class_name.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.class_name.number));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.object_name.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.object_name.number));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.package_name.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.package_name.number));
        fnv1a_mix_word(digest,
                       static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.outer_index)));
    }
    fnv1a_mix_word(digest, package.exports.size());
    for (const ExportEntry& entry : package.exports) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.object_name.index));
        fnv1a_mix_word(digest,
                       static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.class_index)));
        fnv1a_mix_word(digest,
                       static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.outer_index)));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.object_flags));
    }
    fnv1a_mix_word(digest, package.soft_object_paths.entries.size());
    for (const SoftObjectPath& entry : package.soft_object_paths.entries) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(package.summary.versions.ue5));
        fnv1a_mix_word(digest,
                       static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.variant)));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.package_name.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.asset_name.index));
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.legacy_asset_path.index));
        fnv1a_mix_text(digest, entry.sub_path.bytes);
        fnv1a_mix_text(digest, entry.legacy_sub_path.to_utf8());
        fnv1a_mix_text(digest, entry.legacy_full_path.to_utf8());
    }
    return digest;
}

namespace {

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

} // namespace

ValueResult<ObjectSnapshotBinding> retain_object_snapshot(const Package& package,
                                                          const ObjectPropertySnapshot& snapshot) {
    const ObjectPropertyFrameRead& frame = snapshot.frame;
    const std::size_t count = snapshot.entries.size();
    const std::vector<TaggedPropertyTag>& tags = frame.parsed.properties;
    if (count == std::numeric_limits<std::size_t>::max() || tags.size() != count + 1U ||
        !tags.back().terminator || frame.parsed.raw.size() != frame.stream_length ||
        frame.parsed.consumed_size != frame.stream_length || !frame.class_stream ||
        frame.parsed.root_control_mask != 0U || frame.parsed.root_has_overridden_operation ||
        frame.stream_offset > std::numeric_limits<std::uint64_t>::max() - frame.stream_length ||
        frame.stream_length >
            std::numeric_limits<std::uint64_t>::max() - frame.native_tail_offset ||
        frame.export_index > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(binding_error(ErrorCategory::preservation,
                                             "Object property snapshot frame is unsupported"));
    }
    std::uint64_t cursor = frame.parsed.has_root_class_control ? 1U : 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        const ObjectPropertyEntry& entry = snapshot.entries[index];
        const TaggedPropertyTag& tag = tags[index];
        const bool bare = property_mutation_detail::tag_has_no_value_region(tag);
        if (entry.ordinal != index || tag.terminator || tag.tag_offset != cursor ||
            tag.tag_offset > frame.stream_length ||
            tag.tag_size > frame.stream_length - tag.tag_offset || (bare && tag.has_value_bytes) ||
            (!bare && (!tag.has_value_bytes || tag.value_offset != tag.tag_offset + tag.tag_size ||
                       tag.value_offset > frame.stream_length ||
                       tag.value_size > frame.stream_length - tag.value_offset ||
                       tag.value_size != static_cast<std::uint64_t>(tag.size))) ||
            entry.name_text.empty() || entry.root_type_text.empty()) {
            return std::unexpected(binding_error(ErrorCategory::malformed_property,
                                                 "Snapshot property entry is invalid"));
        }
        cursor = bare ? tag.tag_offset + tag.tag_size : tag.value_offset + tag.value_size;
        if (cursor > frame.stream_length) {
            return std::unexpected(binding_error(ErrorCategory::malformed_property,
                                                 "Snapshot property exceeds stream"));
        }
    }
    if (tags.back().tag_offset != cursor ||
        tags.back().tag_offset != frame.parsed.terminator_offset ||
        tags.back().tag_offset > frame.stream_length ||
        tags.back().tag_size > frame.stream_length - tags.back().tag_offset ||
        tags.back().tag_offset + tags.back().tag_size != frame.stream_length) {
        return std::unexpected(
            binding_error(ErrorCategory::malformed_property, "Snapshot terminator is not exact"));
    }
    if (snapshot.package_identity != &package ||
        snapshot.interpretation_digest != snapshot_interpretation_digest(package)) {
        return std::unexpected(binding_error(
            ErrorCategory::preservation,
            "Object property snapshot belongs to another package or stale package metadata"));
    }
    return ObjectSnapshotBinding{frame, frame.parsed.raw, snapshot.package_identity,
                                 snapshot.interpretation_digest};
}

ValueResult<ObjectPropertyFrameRead>
read_matching_object_stream(const Package& package, const ObjectSnapshotBinding& expected) {
    if (expected.package_identity != &package) {
        return std::unexpected(binding_error(
            ErrorCategory::preservation, "Object property snapshot belongs to another package"));
    }
    if (expected.interpretation_digest != snapshot_interpretation_digest(package)) {
        return std::unexpected(
            binding_error(ErrorCategory::preservation,
                          "Package names or versions changed after the snapshot was taken"));
    }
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
        return std::unexpected(binding_error(
            ErrorCategory::preservation,
            "Object property snapshot no longer matches the complete authoritative stream"));
    }
    if (frame.parsed.properties.size() != expected.frame.parsed.properties.size()) {
        return std::unexpected(
            binding_error(ErrorCategory::malformed_property, "Authoritative tag count is invalid"));
    }
    current->parsed.raw = expected.raw;
    return std::move(*current);
}

Status verify_selected_object_entry(const ObjectSnapshotBinding& expected,
                                    const ObjectPropertyFrameRead& current, std::uint32_t ordinal) {
    if (ordinal >= expected.frame.parsed.properties.size() ||
        ordinal >= current.parsed.properties.size()) {
        return std::unexpected(binding_error(ErrorCategory::invalid_argument,
                                             "Selected object property ordinal is out of range"));
    }
    const TaggedPropertyTag& before = expected.frame.parsed.properties[ordinal];
    const TaggedPropertyTag& tag = current.parsed.properties[ordinal];
    const std::span<const std::uint8_t> retained(expected.raw);
    const std::span<const std::uint8_t> raw(current.parsed.raw);
    if (same_tag(before, tag) && !tag.terminator &&
        std::ranges::equal(retained.subspan(static_cast<std::size_t>(before.tag_offset),
                                            static_cast<std::size_t>(before.tag_size)),
                           raw.subspan(static_cast<std::size_t>(tag.tag_offset),
                                       static_cast<std::size_t>(tag.tag_size))) &&
        (property_mutation_detail::tag_has_no_value_region(before) ||
         std::ranges::equal(retained.subspan(static_cast<std::size_t>(before.value_offset),
                                             static_cast<std::size_t>(before.value_size)),
                            raw.subspan(static_cast<std::size_t>(tag.value_offset),
                                        static_cast<std::size_t>(tag.value_size))))) {
        return {};
    }
    return std::unexpected(binding_error(ErrorCategory::preservation,
                                         "Selected object property tag and value are stale"));
}

} // namespace libuasset
