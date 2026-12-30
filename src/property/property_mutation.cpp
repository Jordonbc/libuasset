// SPDX-License-Identifier: MPL-2.0

#include "property/property_mutation.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "package/package_authoring_references.h"
#include "package/package_writer.h"
#include "property/export_resize_transaction.h"
#include "property/object_snapshot_binding.h"
#include "property/property_fnv1a.h"
#include "property/property_mutation_internal.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_writer.h"

namespace libuasset {

namespace {

using property_mutation_detail::mutation_error;

constexpr std::uint32_t GNoOrdinal = UINT32_MAX;
constexpr std::size_t GPathFieldIndex = 0U;
constexpr std::uint64_t GMaximumScriptEnd =
    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());

ValueResult<NameRef> descriptor_name_ref(const Package& package,
                                         const PropertyTagDescriptor& descriptor) {
    const ValueResult<std::string> text =
        package.names.resolve_utf8(NameRef{descriptor.name.index, descriptor.name.number});
    if (!text) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Insert field name is unresolved"));
    }
    return descriptor.name;
}

std::string descriptor_root_type_name(const Package& package,
                                      const PropertyTagDescriptor& descriptor) {
    if (descriptor.type_tree.name.index != 0 || descriptor.type_tree.name.number != 0 ||
        !descriptor.type_tree.name_text.empty()) {
        if (!descriptor.type_tree.name_text.empty()) {
            return descriptor.type_tree.name_text;
        }
        const ValueResult<std::string> text = package.names.resolve_utf8(descriptor.type_tree.name);
        if (text) {
            return *text;
        }
    }
    if (descriptor.legacy_type.index != 0 || descriptor.legacy_type.number != 0) {
        const ValueResult<std::string> text = package.names.resolve_utf8(descriptor.legacy_type);
        if (text) {
            return *text;
        }
    }
    return {};
}

bool is_plain_non_reference_property_type(std::string_view type) noexcept {
    static constexpr std::string_view kTypes[] = {
        "BoolProperty",    "Int8Property",   "Int16Property",  "Int32Property",
        "Int64Property",   "UInt16Property", "UInt32Property", "UInt64Property",
        "FloatProperty",   "DoubleProperty", "StrProperty",    "Utf8StrProperty",
        "AnsiStrProperty", "NameProperty",   "ByteProperty",   "EnumProperty"};
    for (const std::string_view candidate : kTypes) {
        if (candidate == type) {
            return true;
        }
    }
    return false;
}

bool value_may_change_references(const PropertyMutationValue& value, std::size_t depth) {
    if (depth > property_mutation_detail::GMaxMutationPathDepth) {
        return true;
    }
    switch (value.kind) {
    case PropertyMutationValueKind::reference:
    case PropertyMutationValueKind::soft_reference:
    case PropertyMutationValueKind::raw_bytes:
    case PropertyMutationValueKind::delegate_function:
    case PropertyMutationValueKind::delegate_unbound:
    case PropertyMutationValueKind::field_path:
        return true;
    default:
        break;
    }
    if (value.map_key && value_may_change_references(*value.map_key, depth + 1U)) {
        return true;
    }
    return value.map_value && value_may_change_references(*value.map_value, depth + 1U);
}

bool is_reference_bearing_property_type(std::string_view type) noexcept {
    static constexpr std::string_view kTypes[] = {
        "DelegateProperty", "MulticastInlineDelegateProperty", "MulticastSparseDelegateProperty",
        "FieldPathProperty", "TextProperty"};
    for (const std::string_view candidate : kTypes) {
        if (candidate == type) {
            return true;
        }
    }
    return false;
}

/** True when a successfully applied mutation cannot alter package references. */
bool mutation_proven_reference_free(const PropertyMutation& mutation, std::string_view root_type) {
    switch (mutation.operation) {
    case PropertyEditOperation::replace:
    case PropertyEditOperation::optional_set:
        return !is_reference_bearing_property_type(root_type) &&
               !value_may_change_references(mutation.value, 0U);
    case PropertyEditOperation::insert:
        return !is_reference_bearing_property_type(root_type) &&
               !value_may_change_references(mutation.value, 0U);
    case PropertyEditOperation::remove:
        return mutation.path.size() == 1U && is_plain_non_reference_property_type(root_type);
    case PropertyEditOperation::optional_unset:
        return false;
    }
    return false;
}

void mix_name_ref(std::uint64_t& digest, const NameRef& reference) {
    using property_digest_detail::fnv1a_mix_word;
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(reference.index));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(reference.number));
}

void mix_export_entry(std::uint64_t& digest, const ExportEntry& entry) {
    using property_digest_detail::fnv1a_mix_word;
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.class_index));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.super_index));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.template_index));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.outer_index));
    mix_name_ref(digest, entry.object_name);
    fnv1a_mix_word(digest, entry.object_flags);
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.serial_size));
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.serial_offset));
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.script_serialization_start_offset));
    fnv1a_mix_word(digest, static_cast<std::uint64_t>(entry.script_serialization_end_offset));
    fnv1a_mix_word(digest, entry.has_script_offsets ? 1U : 0U);
    fnv1a_mix_word(digest, entry.forced_export ? 1U : 0U);
    fnv1a_mix_word(digest, entry.not_for_client ? 1U : 0U);
    fnv1a_mix_word(digest, entry.not_for_server ? 1U : 0U);
    fnv1a_mix_word(digest, entry.has_package_guid ? 1U : 0U);
    fnv1a_mix_word(digest, entry.package_flags);
    fnv1a_mix_word(digest, entry.is_inherited_instance ? 1U : 0U);
    fnv1a_mix_word(digest, entry.not_always_loaded_for_editor_game ? 1U : 0U);
    fnv1a_mix_word(digest, entry.is_asset ? 1U : 0U);
    fnv1a_mix_word(digest, entry.generate_public_hash ? 1U : 0U);
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.first_export_dependency));
    fnv1a_mix_word(
        digest, static_cast<std::uint32_t>(entry.serialization_before_serialization_dependencies));
    fnv1a_mix_word(digest,
                   static_cast<std::uint32_t>(entry.create_before_serialization_dependencies));
    fnv1a_mix_word(digest,
                   static_cast<std::uint32_t>(entry.serialization_before_create_dependencies));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.create_before_create_dependencies));
}

void mix_bytes(std::uint64_t& digest, std::span<const std::uint8_t> bytes) {
    using property_digest_detail::fnv1a_mix_bytes;
    using property_digest_detail::fnv1a_mix_word;
    fnv1a_mix_word(digest, bytes.size());
    if (!bytes.empty()) {
        fnv1a_mix_bytes(digest, bytes.data(), bytes.size());
    }
}

void mix_diagnostic(std::uint64_t& digest, const Diagnostic& diagnostic) {
    using property_digest_detail::fnv1a_mix_text;
    using property_digest_detail::fnv1a_mix_word;
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(diagnostic.severity));
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(diagnostic.category));
    fnv1a_mix_text(digest, diagnostic.message);
    fnv1a_mix_text(digest, diagnostic.section);
    fnv1a_mix_word(digest, diagnostic.has_offset ? 1U : 0U);
    fnv1a_mix_word(digest, diagnostic.offset);
    fnv1a_mix_text(digest, diagnostic.path);
    fnv1a_mix_text(digest, diagnostic.limit);
    fnv1a_mix_word(digest, diagnostic.no_output ? 1U : 0U);
}

void mix_diagnostics(std::uint64_t& digest, const Diagnostics& diagnostics) {
    using property_digest_detail::fnv1a_mix_word;
    fnv1a_mix_word(digest, diagnostics.items().size());
    for (const Diagnostic& diagnostic : diagnostics.items()) {
        mix_diagnostic(digest, diagnostic);
    }
}

std::uint64_t package_mutation_digest(const Package& package) {
    using property_digest_detail::fnv1a_mix_bytes;
    using property_digest_detail::fnv1a_mix_text;
    using property_digest_detail::fnv1a_mix_word;
    std::uint64_t digest = property_digest_detail::kFnv1aOffsetBasis;
    fnv1a_mix_word(digest, package.modified ? 1U : 0U);
    fnv1a_mix_word(digest, package.loaded_from_source ? 1U : 0U);
    fnv1a_mix_word(digest, package.programmatic ? 1U : 0U);
    fnv1a_mix_word(digest, package.byte_swapped ? 1U : 0U);
    fnv1a_mix_word(digest, package.loaded_name_count);
    fnv1a_mix_word(digest, package.end_tag_offset);
    fnv1a_mix_word(digest, static_cast<std::uint32_t>(
                               package.summary.names_referenced_from_export_data_count));
    fnv1a_mix_word(digest, package.summary.name_count);
    fnv1a_mix_word(digest, package.summary.export_count);
    fnv1a_mix_word(digest, package.summary.import_count);
    fnv1a_mix_word(digest, package.summary.package_flags);
    mix_bytes(digest, package.original_bytes);
    fnv1a_mix_word(digest, package.names.size());
    for (const NameEntry& entry : package.names) {
        fnv1a_mix_text(digest, entry.name.to_utf8());
        fnv1a_mix_word(digest, entry.name.is_wide() ? 1U : 0U);
        fnv1a_mix_word(digest, entry.non_case_preserving_hash);
        fnv1a_mix_word(digest, entry.case_preserving_hash);
        fnv1a_mix_word(digest, entry.has_hashes ? 1U : 0U);
    }
    fnv1a_mix_word(digest, package.imports.size());
    for (const ImportEntry& entry : package.imports) {
        mix_name_ref(digest, entry.class_package);
        mix_name_ref(digest, entry.class_name);
        mix_name_ref(digest, entry.object_name);
        mix_name_ref(digest, entry.package_name);
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.outer_index));
        fnv1a_mix_word(digest, entry.has_package_name ? 1U : 0U);
        fnv1a_mix_word(digest, entry.import_optional ? 1U : 0U);
    }
    fnv1a_mix_word(digest, package.exports.size());
    for (const ExportEntry& entry : package.exports) {
        mix_export_entry(digest, entry);
    }
    fnv1a_mix_word(digest, package.export_payload_overrides.size());
    for (const std::optional<std::vector<std::uint8_t>>& override :
         package.export_payload_overrides) {
        if (!override.has_value()) {
            fnv1a_mix_word(digest, 0U);
            continue;
        }
        fnv1a_mix_word(digest, 1U);
        mix_bytes(digest, *override);
    }
    fnv1a_mix_word(digest, package.original_export_offsets.size());
    for (const std::int64_t offset : package.original_export_offsets) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(offset));
    }
    fnv1a_mix_word(digest, package.original_export_sizes.size());
    for (const std::int64_t size : package.original_export_sizes) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(size));
    }
    fnv1a_mix_word(digest, package.depends_map.present ? 1U : 0U);
    fnv1a_mix_word(digest, package.depends_map.export_dependencies.size());
    for (const std::vector<std::int32_t>& row : package.depends_map.export_dependencies) {
        fnv1a_mix_word(digest, row.size());
        for (const std::int32_t dependency : row) {
            fnv1a_mix_word(digest,
                           static_cast<std::uint64_t>(static_cast<std::uint32_t>(dependency)));
        }
    }
    fnv1a_mix_word(digest, package.soft_object_paths.entries.size());
    for (const SoftObjectPath& entry : package.soft_object_paths.entries) {
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.variant));
        mix_name_ref(digest, entry.package_name);
        mix_name_ref(digest, entry.asset_name);
        mix_name_ref(digest, entry.legacy_asset_path);
        fnv1a_mix_text(digest, entry.sub_path.bytes);
        mix_bytes(digest, entry.legacy_raw_sub_path_wire);
        fnv1a_mix_text(digest, entry.legacy_sub_path.to_utf8());
        fnv1a_mix_text(digest, entry.legacy_full_path.to_utf8());
    }
    fnv1a_mix_word(digest, package.soft_package_references.references.size());
    for (const NameRef& reference : package.soft_package_references.references) {
        mix_name_ref(digest, reference);
    }
    fnv1a_mix_word(digest, package.reconstruction.present ? 1U : 0U);
    fnv1a_mix_word(digest, package.reconstruction.rebuilt_sections_mask);
    fnv1a_mix_word(digest, package.reconstruction.structural_changes ? 1U : 0U);
    fnv1a_mix_word(digest, package.reconstruction.export_rows.size());
    for (const ExportRowProvenance& row : package.reconstruction.export_rows) {
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(row.origin));
        fnv1a_mix_word(digest, row.original_index);
    }
    fnv1a_mix_word(digest, package.loaded_export_append_proofs.size());
    for (const LoadedExportAppendProof proof : package.loaded_export_append_proofs) {
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(proof));
    }
    fnv1a_mix_word(digest, package.preload_dependencies.size());
    for (const std::int32_t dependency : package.preload_dependencies) {
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(static_cast<std::uint32_t>(dependency)));
    }
    fnv1a_mix_word(digest, package.write_primary_spot ? 1U : 0U);
    fnv1a_mix_word(digest, package.loaded_from_source ? 1U : 0U);
    fnv1a_mix_word(digest, package.offset_table.offset);
    fnv1a_mix_word(digest, package.offset_table.version);
    fnv1a_mix_word(digest, package.offset_table.entry_size);
    fnv1a_mix_word(digest, package.offset_table.overflow_offset);
    fnv1a_mix_word(digest, package.offset_table.end_offset);
    for (const OffsetTableRow& row : package.offset_table.rows) {
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(row.fourcc[0]));
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(row.fourcc[1]));
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(row.fourcc[2]));
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(row.fourcc[3]));
        fnv1a_mix_word(digest, row.reserved);
        fnv1a_mix_word(digest, row.offset);
        fnv1a_mix_word(digest, row.size);
        fnv1a_mix_word(digest, row.wire_offset);
    }
    fnv1a_mix_word(digest, package.offset_table.table_offsets.size());
    for (const std::uint64_t offset : package.offset_table.table_offsets) {
        fnv1a_mix_word(digest, offset);
    }
    fnv1a_mix_word(digest, package.offset_table.table_ranges.size());
    for (const OffsetTableRange& range : package.offset_table.table_ranges) {
        fnv1a_mix_word(digest, range.offset);
        fnv1a_mix_word(digest, range.end);
    }
    fnv1a_mix_word(digest, package.trailer_override ? 1U : 0U);
    fnv1a_mix_word(digest, package.authored_trailer_present ? 1U : 0U);
    fnv1a_mix_word(digest, package.authored_trailer_version);
    fnv1a_mix_word(digest, package.authored_trailer_payloads.size());
    for (const TrailerPayloadStage& stage : package.authored_trailer_payloads) {
        fnv1a_mix_word(digest, stage.access_mode);
        fnv1a_mix_word(digest, stage.flags);
        fnv1a_mix_word(digest, stage.filter_flags);
        if (stage.access_mode != 0U) {
            fnv1a_mix_bytes(digest, stage.identifier.data(), stage.identifier.size());
        }
        fnv1a_mix_word(digest, static_cast<std::uint64_t>(stage.offset_in_file));
        fnv1a_mix_word(digest, stage.compressed_size);
        fnv1a_mix_word(digest, stage.raw_size);
        mix_bytes(digest, stage.encoded_payload);
    }
    fnv1a_mix_word(digest, package.bulk_region_override ? 1U : 0U);
    mix_bytes(digest, package.staged_bulk_region);
    fnv1a_mix_word(digest, package.has_trailer ? 1U : 0U);
    fnv1a_mix_word(digest, package.world_tile_modified ? 1U : 0U);
    fnv1a_mix_word(digest, package.offset_table.present ? 1U : 0U);
    fnv1a_mix_word(digest, package.offset_table.rows.size());
    fnv1a_mix_word(digest, package.saved_hash_verified ? 1U : 0U);
    mix_diagnostics(digest, package.diagnostics);
    mix_diagnostics(digest, package.suppressed_diagnostics);
    fnv1a_mix_word(digest, package.summary.versions.ue4);
    fnv1a_mix_word(digest, package.summary.versions.ue5);
    fnv1a_mix_word(digest, package.summary.versions.licensee);
    fnv1a_mix_word(digest, package.summary.custom_versions.entries().size());
    for (const CustomVersionEntry& entry : package.summary.custom_versions.entries()) {
        fnv1a_mix_word(digest, entry.key.a);
        fnv1a_mix_word(digest, entry.key.b);
        fnv1a_mix_word(digest, entry.key.c);
        fnv1a_mix_word(digest, entry.key.d);
        fnv1a_mix_word(digest, static_cast<std::uint32_t>(entry.version));
    }
    return digest;
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
edit_tagged_stream_with_path(const Package& package, std::span<const std::uint8_t> stream,
                             const PropertyPath& path, const PropertyMutation& mutation) {
    if (path.empty()) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Mutation path must not be empty"));
    }
    if (path.size() > property_mutation_detail::GMaxMutationPathDepth) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Mutation path exceeds the depth limit"));
    }
    const property_mutation_detail::MutationContext context(mutation);
    return property_mutation_detail::edit_stream_impl(package, context, stream, path, 0U, mutation);
}

Status mutate_object_property(Package& package, const ObjectPropertySnapshot& snapshot,
                              const PropertyMutation& mutation) {
    const ValueResult<ObjectSnapshotBinding> retained = retain_object_snapshot(package, snapshot);
    if (!retained) {
        return std::unexpected(retained.error());
    }
    if (snapshot.mutation_context_digest !=
        property_mutation_detail::mutation_context_digest(mutation)) {
        return std::unexpected(mutation_error(
            ErrorCategory::preservation,
            "Mutation enum resolver or immutable schema context does not match the snapshot"));
    }
    if (mutation.path.empty() ||
        mutation.path.size() > property_mutation_detail::GMaxMutationPathDepth ||
        mutation.path[GPathFieldIndex].kind != PropertyPathSegment::Kind::field ||
        mutation.path[GPathFieldIndex].name.empty()) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Mutation path must start with a property name"));
    }
    const PropertyPathSegment& root = mutation.path[GPathFieldIndex];
    std::uint32_t matched = GNoOrdinal;
    std::size_t match_count = 0U;
    for (const ObjectPropertyEntry& entry : snapshot.entries) {
        const TaggedPropertyTag& tag =
            snapshot.frame.parsed.properties[static_cast<std::size_t>(entry.ordinal)];
        if (entry.name_text == root.name && tag.name.number == root.name_number &&
            entry.array_index == root.array_index &&
            (!root.property_guid.has_value() ||
             (tag.has_property_guid && tag.property_guid == *root.property_guid))) {
            matched = entry.ordinal;
            ++match_count;
        }
    }
    if (match_count > 1U) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Root property target is ambiguous"));
    }
    const bool insert_root =
        match_count == 0U && mutation.operation == PropertyEditOperation::insert;
    if (match_count == 0U && !insert_root) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Root property target is absent"));
    }
    if (insert_root && (mutation.path.size() != 1U || !mutation.field_descriptor.has_value())) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument,
                           "Top-level insert requires a single field path and a tag descriptor"));
    }
    ValueResult<ObjectPropertyFrameRead> current = read_matching_object_stream(package, *retained);
    if (!current) {
        return std::unexpected(current.error());
    }
    if (!insert_root) {
        const Status target_matches = verify_selected_object_entry(*retained, *current, matched);
        if (!target_matches) {
            return target_matches;
        }
    }
    const PropertyPath& path = mutation.path;
    if (insert_root) {
        const PropertyTagDescriptor& descriptor = *mutation.field_descriptor;
        const ValueResult<NameRef> name = descriptor_name_ref(package, descriptor);
        if (!name) {
            return std::unexpected(name.error());
        }
        const std::int32_t descriptor_index =
            descriptor.has_array_index ? descriptor.array_index : 0;
        if (root.property_guid.has_value() &&
            (!descriptor.has_property_guid || descriptor.property_guid != *root.property_guid)) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Insert descriptor GUID does not match the root path selector"));
        }
        if (!root.property_guid.has_value() && descriptor.has_property_guid) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Insert descriptor GUID is not selected by the root path"));
        }
        if (descriptor.name.number != root.name_number || descriptor_index != root.array_index ||
            *name != descriptor.name) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Insert descriptor identity does not match the path"));
        }
    }
    std::string root_type;
    if (insert_root) {
        root_type = descriptor_root_type_name(package, *mutation.field_descriptor);
    } else {
        root_type = current->parsed.properties[matched].root_type_name;
    }
    const std::span<const std::uint8_t> full_stream(current->parsed.raw);
    const std::size_t control_prefix = current->parsed.has_root_class_control ? 1U : 0U;
    if (full_stream.size() < control_prefix) {
        return std::unexpected(
            mutation_error(ErrorCategory::malformed_property, "Missing root class-control prefix"));
    }
    const std::span<const std::uint8_t> old_stream = full_stream.subspan(control_prefix);
    const bool may_run_callback =
        mutation.enum_resolver.present() || mutation.immutable_fields != nullptr;
    const std::uint64_t state_before_callback =
        may_run_callback ? package_mutation_digest(package) : 0U;
    const property_mutation_detail::MutationContext context(mutation);
    ValueResult<std::vector<std::uint8_t>> inner_edited =
        property_mutation_detail::edit_stream_impl(package, context, old_stream, path, 0U,
                                                   mutation);
    if (!inner_edited) {
        return std::unexpected(inner_edited.error());
    }
    if (may_run_callback && package_mutation_digest(package) != state_before_callback) {
        return std::unexpected(
            mutation_error(ErrorCategory::preservation,
                           "Package changed during a mutation callback; outer mutation abandoned"));
    }
    std::vector<std::uint8_t> edited;
    edited.reserve(control_prefix + inner_edited->size());
    edited.insert(edited.end(), full_stream.begin(),
                  full_stream.begin() + static_cast<std::ptrdiff_t>(control_prefix));
    edited.insert(edited.end(), inner_edited->begin(), inner_edited->end());
    if (std::ranges::equal(edited, full_stream)) {
        return {};
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(snapshot.frame.export_index, payload)) {
        return std::unexpected(
            mutation_error(ErrorCategory::malformed_property, "Export payload is unavailable"));
    }
    if (current->stream_offset > payload.size() ||
        current->stream_length > payload.size() - current->stream_offset) {
        return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                              "Stream lies outside the export payload"));
    }
    std::vector<std::uint8_t> replacement;
    replacement.reserve(payload.size() - full_stream.size() + edited.size());
    replacement.insert(replacement.end(), payload.begin(),
                       payload.begin() + static_cast<std::ptrdiff_t>(current->stream_offset));
    replacement.insert(replacement.end(), edited.begin(), edited.end());
    replacement.insert(replacement.end(),
                       payload.begin() + static_cast<std::ptrdiff_t>(current->stream_offset +
                                                                     current->stream_length),
                       payload.end());
    const std::uint32_t export_index = snapshot.frame.export_index;
    const ExportEntry original_entry = package.exports[export_index];
    const bool same_size = edited.size() == full_stream.size();
    std::int64_t script_start = original_entry.script_serialization_start_offset;
    std::int64_t script_end = original_entry.script_serialization_end_offset;
    ExportPreflightLayout layout = ExportPreflightLayout::stationary;
    if (!same_size) {
        if (package.loaded_from_source) {
            for (std::size_t index = 0U; index < package.export_payload_overrides.size(); ++index) {
                if (index != export_index && package.export_payload_overrides[index]) {
                    return std::unexpected(mutation_error(
                        ErrorCategory::preservation,
                        "Another export has a pending replacement; save and reopen before "
                        "resizing"));
                }
            }
        }
        if (current->stream_offset > GMaximumScriptEnd ||
            edited.size() > GMaximumScriptEnd - current->stream_offset) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Resized script is too large"));
        }
        script_start = static_cast<std::int64_t>(current->stream_offset);
        script_end = script_start + static_cast<std::int64_t>(edited.size());
        if (!prove_offset_independent_uobject(package, original_entry, payload)) {
            return std::unexpected(mutation_error(
                ErrorCategory::preservation,
                "Variable-length mutation requires a proved offset-independent ordinary UObject"));
        }
        ExportEntry proposed = original_entry;
        proposed.script_serialization_start_offset = script_start;
        proposed.script_serialization_end_offset = script_end;
        const Status new_proof = prove_offset_independent_uobject(package, proposed, replacement);
        if (!new_proof) {
            return new_proof;
        }
        layout = ExportPreflightLayout::ordinary;
    }
    // Stage the payload and dependency row on a private clone so any failure
    // (dependency decode, writer preflight or exception) leaves the live
    // package, its overrides, DependsMap and modification state untouched.
    Package candidate = package;
    const Status applied =
        candidate.set_export_payload(export_index, replacement, script_start, script_end);
    if (!applied) {
        return applied;
    }
    bool dependency_row_size_changed = false;
    if (candidate.depends_map.present) {
        std::optional<std::size_t> previous_length;
        if (export_index < candidate.depends_map.export_dependencies.size()) {
            previous_length = candidate.depends_map.export_dependencies[export_index].size();
        }
        const Status refreshed = refresh_export_dependency_row(candidate, export_index);
        if (!refreshed) {
            if (!mutation_proven_reference_free(mutation, root_type)) {
                return refreshed;
            }
            // A proven reference-free edit cannot change the dependency row;
            // preserve the existing row when a package cannot be fully decoded
            // (for example schema-backed or legacy opaque content).
        } else {
            const std::size_t new_length =
                candidate.depends_map.export_dependencies[export_index].size();
            dependency_row_size_changed =
                !previous_length.has_value() || *previous_length != new_length;
        }
    }
    if (dependency_row_size_changed) {
        // A changed DependsMap section size cannot keep the original header
        // offsets; let the ordinary writer prove the relocated layout.
        layout = ExportPreflightLayout::ordinary;
    }
    const ValueResult<WriteResult> proof = layout == ExportPreflightLayout::stationary
                                               ? serialize_stationary_package(candidate)
                                               : serialize_package(candidate);
    if (!proof) {
        return std::unexpected(proof.error());
    }
    package = std::move(candidate);
    return {};
}

} // namespace libuasset
