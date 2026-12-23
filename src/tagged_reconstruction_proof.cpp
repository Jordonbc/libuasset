#include "tagged_reconstruction_proof.h"

#include <string_view>

#include "name_property_codec.h"
#include "numeric_types.h"
#include "package_object_class.h"
#include "property_container_layout.h"

namespace libuasset {

using c_api_detail::numeric_type;
using c_api_detail::NumericType;
using c_api_detail::read_bare_name_property;

namespace {

constexpr const char* GSection = "tagged-value-edit";
constexpr std::size_t GMaximumValueBytes = GMaxNumericContainerValueBytes;
constexpr std::uint32_t GClassDefaultObject = 0x00000010U;

/** Existing leaf framing without native/unknown/active override/external flags. */
bool supported_tag_header(const TaggedPropertyTag& tag) {
    return tag.has_value_bytes && !tag.skipped_serialize && !tag.bool_true &&
           !tag.has_unknown_flags && !tag.has_binary_or_native_serialize &&
           !(tag.has_overridable_information && tag.experimental_overridable_logic) &&
           !(tag.has_external_objects && tag.experimental_external_objects) &&
           (tag.modern ? !tag.type_tree.empty() && tag.type_tree.front().name.number == 0
                       : tag.legacy_type.number == 0);
}

/** Map/Set are excluded until identity and default ownership are proved. */
bool supported_unary_schema(const TypeNameNode& type) {
    const std::string_view name = type.name_text;
    if (name == "ArrayProperty" || name == "OptionalProperty") {
        return type.children.size() == 1U && supported_unary_schema(type.children.front());
    }
    return type.children.empty() && (name == "StrProperty" || name == "NameProperty" ||
                                     name == "BoolProperty" || numeric_type(name) != nullptr);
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
    const std::string_view type = tag.root_type_name;
    if (type == "ArrayProperty" || type == "OptionalProperty") {
        if (!tag.modern || tag.has_extensions || !supported_unary_schema(tag.type_tree.front())) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Only bare modern Array/Optional trees are supported",
                                              GSection));
        }
        const ValueResult<ContainerLayout> layout =
            read_container_layout(tag.type_tree.front(), bytes, source.byte_swapped, &source, true);
        return layout ? Status{} : Status{std::unexpected(layout.error())};
    }
    if (tag.modern && !tag.type_tree.front().children.empty()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unsupported tag type-tree shape", GSection));
    }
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
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "Tag is not a proved value type with the required width",
                                      GSection));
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
        if (tag.tag_offset > script.size() || tag.tag_size > script.size() - tag.tag_offset ||
            tag.value_offset != tag.tag_offset + tag.tag_size ||
            tag.value_size > script.size() - tag.value_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tag does not fit the proved script", GSection));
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
        (entry.object_flags & GClassDefaultObject) != 0U ||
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
        if (tag.has_extensions) {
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
