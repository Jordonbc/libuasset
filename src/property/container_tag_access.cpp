#include "property/container_tag_access.h"

#include <algorithm>
#include <array>
#include <utility>

#include <libuasset/advanced/property/bool.h>

#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "numeric-container";
constexpr std::size_t GMaxStreamBytes = 16U << 20;
constexpr std::size_t GMaxEditExportBytes = 64U << 20;
constexpr std::size_t GMaxNumericWidth = sizeof(std::uint64_t);

/** Maps the private leaf discriminator back to the snapshot node's stored kind. */
bool leaf_kind_matches(const uasset_fixed_container_leaf& leaf, ContainerLeafKind kind) {
    switch (kind) {
    case ContainerLeafKind::numeric:
        return leaf.kind == UASSET_FIXED_CONTAINER_NUMERIC;
    case ContainerLeafKind::boolean:
        return leaf.kind == UASSET_FIXED_CONTAINER_BOOL;
    case ContainerLeafKind::name:
        return leaf.kind == UASSET_FIXED_CONTAINER_NAME;
    default:
        return false;
    }
}

/** Encodes one validated-width replacement without numerical coercion. */
Status encode_container_leaf(const Package& package, const ContainerLeafValue& value,
                             std::span<std::uint8_t> output) {
    switch (value.kind) {
    case ContainerLeafKind::numeric: {
        const c_api_detail::NumericType* type = c_api_detail::numeric_type(value.numeric.kind);
        if (type == nullptr) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Unknown numeric kind", "numeric-property"));
        }
        return encode_numeric_scalar(*type, package.byte_swapped, value.numeric, output);
    }
    case ContainerLeafKind::boolean: {
        uasset_error error{};
        if (uasset_bool_value_encode(value.boolean, output.data(), output.size(), &error) !=
            UASSET_OK) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, error.message, error.section));
        }
        return {};
    }
    case ContainerLeafKind::name:
        if (output.size() != c_api_detail::GNamePropertyWireBytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Nested NameProperty width does not match an FName",
                                              GSection));
        }
        if (!c_api_detail::name_property_index_exists(package, value.name.index)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Replacement name index is outside the package table",
                                              GSection));
        }
        c_api_detail::write_validated_bare_name_property(package, value.name, output);
        return {};
    default:
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid fixed leaf kind", GSection));
    }
}

} // namespace

ValueResult<ContainerField> find_tagged_container(const Package& package, PropertyStreamRange range,
                                                  std::uint32_t ordinal, ContainerLeafMode mode) {
    
    if (range.length > GMaxStreamBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tagged stream exceeds the byte budget", GSection));
    }
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Container property ordinal is out of range", GSection));
    }

    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.modern || tag.type_tree.size() != 1U || !tag.has_value_bytes ||
        tag.skipped_serialize || tag.has_unknown_flags || tag.has_binary_or_native_serialize ||
        tag.bool_true ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag does not identify a standard modern value",
                                          GSection));
    }
    if (tag.value_offset > range.length || tag.value_size > range.length - tag.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Container tag value exceeds its stream", GSection));
    }

    const std::size_t offset = static_cast<std::size_t>(range.offset + tag.value_offset);
    const std::size_t size = static_cast<std::size_t>(tag.value_size);
    ValueResult<ContainerLayout> layout =
        read_container_layout(tag.type_tree.front(), parsed->payload.subspan(offset, size),
                              package.byte_swapped, &package,
                              mode == ContainerLeafMode::string, &package.limits);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    return ContainerField{parsed->payload, offset, std::move(*layout)};
}

std::span<const std::uint8_t>
container_leaf_wire(const ContainerField& field,
                    const uasset_fixed_container_node_info& node) noexcept {
    if (field.offset > field.payload.size() ||
        node.value_offset > field.payload.size() - field.offset) {
        return {};
    }
    const std::size_t offset = field.offset + static_cast<std::size_t>(node.value_offset);
    if (node.value_size == 0U || node.value_size > field.payload.size() - offset) {
        return {};
    }
    return field.payload.subspan(offset, static_cast<std::size_t>(node.value_size));
}

Status commit_container_leaf(Package& package, const PropertyStreamRange& range,
                             const ContainerField& field,
                             const uasset_fixed_container_node_info& node,
                             std::span<const std::uint8_t> encoded) {
    if (field.payload.size() > GMaxEditExportBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export exceeds the bounded edit size", GSection));
    }
    const std::span<const std::uint8_t> previous = container_leaf_wire(field, node);
    if (previous.empty() || previous.size() != encoded.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Leaf range exceeds its export or changed width",
                                          GSection));
    }
    if (std::equal(previous.begin(), previous.end(), encoded.begin())) {
        return {};
    }
    std::vector<std::uint8_t> updated(field.payload.begin(), field.payload.end());
    const std::size_t offset = field.offset + static_cast<std::size_t>(node.value_offset);
    std::copy(encoded.begin(), encoded.end(), updated.data() + offset);
    const ExportEntry& entry = package.exports.entries()[range.export_index];
    return package.set_export_payload(range.export_index, updated,
                                      entry.script_serialization_start_offset,
                                      entry.script_serialization_end_offset);
}

Status replace_fixed_container_leaf(Package& package, const PropertyStreamRange& range,
                                    std::uint32_t ordinal, std::uint32_t node_index,
                                    const ContainerLeafValue& replacement, ContainerLeafMode mode) {
    const ValueResult<ContainerField> field = find_tagged_container(package, range, ordinal, mode);
    if (!field) {
        return std::unexpected(field.error());
    }
    if (node_index >= field->layout.nodes.size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Container node index is out of range", GSection));
    }
    const uasset_fixed_container_node_info& node = field->layout.nodes[node_index];
    if ((node.flags & UASSET_FIXED_CONTAINER_LEAF_EDITABLE) == 0U) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Only non-identity fixed leaves can be edited",
                                          GSection));
    }
    if (!leaf_kind_matches(node.leaf, replacement.kind) ||
        (replacement.kind == ContainerLeafKind::numeric &&
         node.leaf.value.numeric.kind != replacement.numeric.kind)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Replacement must preserve the exact leaf kind",
                                          GSection));
    }
    std::array<std::uint8_t, GMaxNumericWidth> bytes{};
    const std::size_t width = static_cast<std::size_t>(node.value_size);
    if (width == 0U || width > bytes.size()) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property, "Invalid fixed leaf width", GSection));
    }
    const std::span<std::uint8_t> encoded_bytes = std::span<std::uint8_t>(bytes).first(width);
    const Status encoded = encode_container_leaf(package, replacement, encoded_bytes);
    if (!encoded) {
        return encoded;
    }
    return commit_container_leaf(package, range, *field, node, encoded_bytes);
}

} // namespace libuasset
