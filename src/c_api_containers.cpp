#include <libuasset/libuasset_containers.h>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

#include "c_api_tagged_internal.h"
#include "property_container_layout.h"

/** Immutable, owned copy of the decoded node list. */
struct lu_numeric_container {
    std::vector<lu_container_node_info> nodes;
};

namespace {

using libuasset::ErrorCategory;
using libuasset::Package;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "numeric-container";
constexpr std::size_t GMaxStreamBytes = 16U << 20;
constexpr std::size_t GMaxEditExportBytes = 64U << 20;
constexpr std::size_t GMaxNumericWidth = sizeof(std::uint64_t);

/** Owned decoded nodes and their still-borrowed input export. */
struct ContainerField {
    std::span<const std::uint8_t> payload;
    std::size_t offset;
    std::vector<lu_container_node_info> nodes;
};

/** Parses the caller's exact tag range, then selects only an unambiguous modern value. */
ValueResult<ContainerField> find_container(const Package& package,
                                           const lu_tagged_stream_range& range,
                                           std::uint32_t ordinal) {
    if (range.length > GMaxStreamBytes) {
        return std::unexpected(libuasset::make_error(ErrorCategory::unsupported_operation,
                                                      "Tagged stream exceeds the byte budget",
                                                      GSection));
    }
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                      "Container property ordinal is out of range",
                                                      GSection));
    }

    const TaggedPropertyTag& tag = tags[ordinal];
    if (!tag.modern || tag.type_tree.size() != 1U || !tag.has_value_bytes || tag.skipped_serialize ||
        tag.has_unknown_flags || tag.has_binary_or_native_serialize ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(libuasset::make_error(ErrorCategory::unsupported_operation,
                                                      "Tag does not identify a standard modern value",
                                                      GSection));
    }
    if (tag.value_offset > range.length || tag.value_size > range.length - tag.value_offset) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                      "Container tag value exceeds its stream",
                                                      GSection));
    }

    const std::size_t offset = static_cast<std::size_t>(range.offset + tag.value_offset);
    const std::size_t size = static_cast<std::size_t>(tag.value_size);
    ValueResult<std::vector<lu_container_node_info>> nodes =
        libuasset::read_numeric_container_layout(tag.type_tree.front(),
                                                  parsed->payload.subspan(offset, size),
                                                  package.byte_swapped);
    if (!nodes) {
        return std::unexpected(nodes.error());
    }
    return ContainerField{parsed->payload, offset, std::move(*nodes)};
}

} // namespace

lu_status lu_package_read_numeric_container(const lu_package* package,
                                            const lu_tagged_stream_range* range,
                                            uint32_t property_ordinal,
                                            lu_numeric_container** out_container,
                                            lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (package == nullptr || range == nullptr || out_container == nullptr) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Package, tagged range and output are required", GSection);
        }
        ValueResult<ContainerField> field = find_container(package->package, *range, property_ordinal);
        if (!field) {
            return set_error(error, field.error());
        }
        std::unique_ptr<lu_numeric_container> result = std::make_unique<lu_numeric_container>();
        result->nodes = std::move(field->nodes);
        *out_container = result.release();
        return LU_OK;
    }, GSection);
}

uint32_t lu_numeric_container_count(const lu_numeric_container* container) {
    return container != nullptr ? static_cast<uint32_t>(container->nodes.size()) : 0U;
}

lu_status lu_numeric_container_get(const lu_numeric_container* container, uint32_t node_index,
                                    lu_container_node_info* out, lu_error* error) {
    if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid container node or output",
                            GSection);
    }
    *out = container->nodes[node_index];
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

void lu_numeric_container_release(lu_numeric_container* container) {
    delete container;
}

lu_status lu_package_set_numeric_container_leaf(lu_package* package,
                                               const lu_tagged_stream_range* range,
                                               uint32_t property_ordinal,
                                               uint32_t node_index,
                                               const lu_numeric_value* replacement,
                                               lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (package == nullptr || range == nullptr || replacement == nullptr) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Package, tagged range and replacement are required", GSection);
        }
        Package& source = package->package;
        const ValueResult<ContainerField> field = find_container(source, *range, property_ordinal);
        if (!field) {
            return set_error(error, field.error());
        }
        if (node_index >= field->nodes.size()) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Container node index is out of range", GSection);
        }
        const lu_container_node_info& node = field->nodes[node_index];
        if ((node.flags & LU_CONTAINER_NUMERIC_EDITABLE) == 0U) {
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Only non-identity numeric leaves can be edited", GSection);
        }
        if (node.numeric.kind != replacement->kind) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Replacement must preserve the numeric kind", GSection);
        }
        if (field->payload.size() > GMaxEditExportBytes) {
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Export exceeds the bounded edit size", GSection);
        }

        std::array<std::uint8_t, GMaxNumericWidth> bytes{};
        const std::size_t width = static_cast<std::size_t>(node.value_size);
        const std::size_t offset = field->offset + static_cast<std::size_t>(node.value_offset);
        if (width == 0U || width > bytes.size() || offset > field->payload.size() ||
            width > field->payload.size() - offset) {
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Numeric leaf range exceeds its export", GSection);
        }
        const lu_status encoded =
            lu_numeric_encode(replacement, source.byte_swapped, bytes.data(), width, error);
        if (encoded != LU_OK) {
            return encoded;
        }

        const std::span<const std::uint8_t> previous = field->payload.subspan(offset, width);
        if (std::equal(previous.begin(), previous.end(), bytes.begin())) {
            return LU_OK;
        }

        std::vector<std::uint8_t> updated(field->payload.begin(), field->payload.end());
        std::copy_n(bytes.begin(), width, updated.data() + offset);
        const libuasset::ExportEntry& entry = source.exports.entries()[range->export_index];
        const libuasset::Status written = source.set_export_payload(
            range->export_index, updated, entry.script_serialization_start_offset,
            entry.script_serialization_end_offset);
        return written ? LU_OK : set_error(error, written.error());
    }, GSection);
}
