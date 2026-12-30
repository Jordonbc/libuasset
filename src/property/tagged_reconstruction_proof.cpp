// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_reconstruction_proof.h"

#include <string_view>

#include "core/numeric_types.h"
#include "package/package_object_class.h"
#include "property/name_property_codec.h"
#include "property/object_flags_private.h"
#include "property/property_container_layout.h"
#include "property/property_tag_predicates.h"
#include "property/property_values.h"

namespace libuasset {

using property_detail::read_bare_name_property;

namespace {

constexpr const char* GSection = "tagged-value-edit";
constexpr std::size_t GMaximumValueBytes = GMaxNumericContainerValueBytes;

/** Existing leaf framing without native/unknown/active override/external flags. */
bool supported_tag_header(const TaggedPropertyTag& tag) {
    // Legacy UE5 >= 1011 tags always carry an unconditional zero-mask extension
    // byte; when no extension payload is present its tag bytes are fully
    // reconstructed by the version-selected tag writer. Modern extension flags
    // and nonzero masks still require raw preservation and are refused here.
    const bool inert_extension = tag.has_extensions && !tag.modern && tag.extension_mask == 0U;
    return !tag.has_unknown_flags && !tag.has_binary_or_native_serialize &&
           (inert_extension || !tag.has_extensions) &&
           !(tag.has_overridable_information && tag.experimental_overridable_logic) &&
           !(tag.has_external_objects && tag.experimental_external_objects) &&
           (tag.modern ? !tag.type_tree.empty() && tag.type_tree.front().name.number == 0
                       : tag.legacy_type.number == 0);
}

} // namespace

/** Validate a complete value using only the exact source tag's schema and package order. */
Status prove_reconstructable_tagged_value(const Package& source, const TaggedPropertyTag& tag,
                                          std::span<const std::uint8_t> bytes) {
    if (!supported_tag_header(tag) || bytes.size() > GMaximumValueBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "A tag has unproved reconstruction framing or size",
                                          GSection));
    }
    if (property_mutation_detail::tag_has_no_value_region(tag)) {
        if (tag.has_value_bytes || tag.size != 0 || !bytes.empty()) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "No-value property framing carries value bytes",
                                              GSection));
        }
        if (tag.root_type_name == "BoolProperty" && tag.modern &&
            (tag.type_tree.size() != 1U || !tag.type_tree.front().children.empty())) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "BoolProperty type tree has children", GSection));
        }
        return {};
    }
    if (!tag.has_value_bytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Property tag has no bounded value framing", GSection));
    }
    const std::string_view type = tag.root_type_name;
    if (type == "StrProperty") {
        BinaryReader reader(bytes, source.byte_swapped);
        const ValueResult<FString> value = reader.read_fstring(source.limits);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (!reader.at_end()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FString does not exactly consume the value",
                                              GSection, reader.position()));
        }
        return {};
    }
    if (type == "NameProperty") {
        const ValueResult<NameRef> value = read_bare_name_property(source, bytes);
        return value ? Status{} : Status{std::unexpected(value.error())};
    }
    const NumericType* type_info = numeric_type(type);
    if (type_info != nullptr && type_info->width == bytes.size()) {
        return {};
    }
    // The canonical bounded decoder is the single source of truth for every
    // known leaf, container and typed property schema: it rejects malformed
    // known values, refuses opaque fallbacks, and requires exact consumption.
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(source, tag, bytes, source.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (decoded->nodes.empty()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Canonical property decode requires a proved value",
                                          GSection));
    }
    for (const Diagnostic& diagnostic : decoded->diagnostics) {
        if (diagnostic.severity != Severity::info &&
            diagnostic.category != ErrorCategory::schema_unresolved) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Canonical property decode reported a semantic warning", GSection));
        }
    }
    for (const DecodedValueNode& node : decoded->nodes) {
        if (node.kind == GValueKindUnknown) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Canonical property decode preserved opaque bytes",
                                              GSection));
        }
    }
    return {};
}

/** Check every relocated sibling, not just the property being edited. */
Status prove_reconstructable_tagged_stream(const Package& source,
                                           const TaggedPropertyStream& stream,
                                           std::span<const std::uint8_t> script) {
    if (stream.root_control_mask != 0U || stream.root_has_overridden_operation) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Cannot reconstruct an overridden object stream",
                                          GSection));
    }
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            continue;
        }
        if (tag.tag_offset > script.size() || tag.tag_size > script.size() - tag.tag_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tag does not fit the proved script", GSection));
        }
        if (property_mutation_detail::tag_has_no_value_region(tag)) {
            const Status supported = prove_reconstructable_tagged_value(source, tag, {});
            if (!supported) {
                return supported;
            }
            continue;
        }
        if (tag.value_offset != tag.tag_offset + tag.tag_size || tag.value_offset > script.size() ||
            tag.value_size > script.size() - tag.value_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tag value does not fit the proved script",
                                              GSection));
        }
        const Status supported = prove_reconstructable_tagged_value(
            source, tag,
            script.subspan(static_cast<std::size_t>(tag.value_offset),
                           static_cast<std::size_t>(tag.value_size)));
        if (!supported) {
            return supported;
        }
    }
    return {};
}

Status prove_offset_independent_uobject(const Package& package, const ExportEntry& entry,
                                        std::span<const std::uint8_t> payload) {
    if (!entry.has_script_offsets || entry.script_serialization_start_offset != 0 ||
        entry.script_serialization_end_offset <= 0 ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size() ||
        (entry.object_flags & object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U ||
        !is_exact_core_uobject_class(package, entry.class_index, "Object")) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Cannot prove an ordinary exact native UObject frame",
                                          GSection));
    }
    const std::span<const std::uint8_t> script =
        payload.first(static_cast<std::size_t>(entry.script_serialization_end_offset));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != script.size()) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "The proved script must end at None", GSection));
    }
    for (const TaggedPropertyTag& tag : parsed->properties) {
        const bool inert_legacy_extension =
            tag.has_extensions && !tag.modern && tag.extension_mask == 0U &&
            !tag.has_overridable_information && !tag.has_external_objects;
        if (tag.has_extensions && !inert_legacy_extension) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Displacement does not prove extended tag values",
                                              GSection));
        }
    }
    const Status supported = prove_reconstructable_tagged_stream(package, *parsed, script);
    if (!supported) {
        return supported;
    }
    BinaryReader annotation(payload.subspan(script.size()), package.byte_swapped);
    bool has_guid = false;
    if (!annotation.read_bool32(has_guid)) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Cannot prove the UObject lazy GUID marker", GSection));
    }
    if (has_guid) {
        Guid guid;
        if (!annotation.read_guid(guid) || guid == Guid{}) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Cannot prove the UObject lazy GUID", GSection));
        }
    }
    if (!annotation.at_end()) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "The export has an unproved native tail", GSection));
    }
    return {};
}

} // namespace libuasset
