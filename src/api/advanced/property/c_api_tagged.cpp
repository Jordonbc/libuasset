// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_tagged_internal.h"
#include "property/typed_property_access.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace libuasset;
using namespace libuasset::c_api_detail;

struct uasset_tagged_property_list {
    std::vector<uasset_tagged_property_info> entries;
    std::vector<std::vector<uasset_tagged_type_node_info>> type_trees;
    std::vector<libuasset::Diagnostic> diagnostics;
    bool has_root_class_control = false;
    std::uint8_t root_control_mask = 0U;
    bool root_has_overridden_operation = false;
    std::uint8_t root_overridden_property_operation = 0U;
    std::uint64_t root_control_offset = 0U;
    std::uint64_t root_control_size = 0U;
};

ValueResult<ParsedTaggedExport>
libuasset::c_api_detail::parse_tagged_export(const Package& package,
                                             const uasset_tagged_stream_range& range) {
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, translate_tagged_range(range));
    if (!parsed)
        return std::unexpected(parsed.error());
    return ParsedTaggedExport{parsed->payload, std::move(parsed->stream)};
}

uasset_status libuasset::c_api_detail::tagged_error(uasset_error* error, uasset_status code,
                                                    const char* description,
                                                    const char* section) noexcept {
    const std::string_view message =
        description == nullptr ? std::string_view{} : std::string_view(description);
    const std::string_view section_name =
        section == nullptr ? std::string_view{} : std::string_view(section);
    return set_bounded_error(error, code, message, section_name);
}

namespace {
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GGuidWordBytes = 4U;

void copy_guid_bytes(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[GGuidWordCount] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
        for (std::size_t byte = 0U; byte < GGuidWordBytes; ++byte) {
            out[word * GGuidWordBytes + byte] =
                static_cast<std::uint8_t>(words[word] >> (8U * byte));
        }
    }
}

uasset_tagged_property_info metadata(const TaggedPropertyTag& tag, uint64_t base) {
    uasset_tagged_property_info info{};
    info.struct_size = sizeof(info);
    info.name = {tag.name.index, tag.name.number};
    const NameRef& type = tag.modern ? tag.type_tree.front().name : tag.legacy_type;
    info.root_type = {type.index, type.number};
    info.tag_offset = base + tag.tag_offset;
    info.tag_size = tag.tag_size;
    if (tag.has_value_bytes) {
        info.value_offset = base + tag.value_offset;
        info.value_size = tag.value_size;
    }
    info.declared_size = tag.size;
    info.has_array_index = tag.has_array_index;
    info.array_index = tag.has_array_index ? tag.array_index : 0;
    info.has_value_bytes = tag.has_value_bytes;
    info.modern = tag.modern;
    info.flags = tag.flags;
    info.skipped_serialize = tag.skipped_serialize;
    info.binary_or_native_serialize = tag.has_binary_or_native_serialize;
    info.has_unknown_flags = tag.has_unknown_flags;
    info.bool_true = tag.bool_true;
    info.has_property_guid = tag.has_property_guid ? 1U : 0U;
    if (tag.has_property_guid) {
        copy_guid_bytes(tag.property_guid, info.property_guid);
    }
    info.has_legacy_inner_type = tag.has_legacy_inner_type ? 1U : 0U;
    if (tag.has_legacy_inner_type) {
        info.legacy_inner_type = {tag.legacy_inner_type.index, tag.legacy_inner_type.number};
    }
    info.has_legacy_value_type = tag.has_legacy_value_type ? 1U : 0U;
    if (tag.has_legacy_value_type) {
        info.legacy_value_type = {tag.legacy_value_type.index, tag.legacy_value_type.number};
    }
    info.has_legacy_struct_name = tag.has_legacy_struct_name ? 1U : 0U;
    if (tag.has_legacy_struct_name) {
        info.legacy_struct_name = {tag.legacy_struct_name.index, tag.legacy_struct_name.number};
    }
    info.has_legacy_struct_guid = tag.has_legacy_struct_guid ? 1U : 0U;
    if (tag.has_legacy_struct_guid) {
        copy_guid_bytes(tag.legacy_struct_guid, info.legacy_struct_guid);
    }
    info.has_legacy_enum_name = tag.has_legacy_enum_name ? 1U : 0U;
    if (tag.has_legacy_enum_name) {
        info.legacy_enum_name = {tag.legacy_enum_name.index, tag.legacy_enum_name.number};
    }
    info.has_legacy_bool_value = tag.has_legacy_bool_value ? 1U : 0U;
    info.legacy_bool_value = tag.legacy_bool_value ? 1U : 0U;
    info.has_tag_extensions = tag.has_extensions ? 1U : 0U;
    info.extension_mask = tag.extension_mask;
    info.has_overridable_information = tag.has_overridable_information ? 1U : 0U;
    info.overridden_property_operation = tag.overridden_property_operation;
    info.experimental_overridable_logic = tag.experimental_overridable_logic ? 1U : 0U;
    info.has_external_objects = tag.has_external_objects ? 1U : 0U;
    info.experimental_external_objects = tag.experimental_external_objects ? 1U : 0U;
    if (tag.has_extensions) {
        constexpr std::uint64_t GExtensionMaskBytes = 1U;
        constexpr std::uint64_t GExtensionOverridableBytes = 5U;
        constexpr std::uint64_t GExtensionExternalObjectsBytes = 4U;
        constexpr std::uint8_t GExtensionOverridableBit = 0x02U;
        constexpr std::uint8_t GExtensionExternalObjectsBit = 0x04U;
        std::uint64_t extension_size = GExtensionMaskBytes;
        if ((tag.extension_mask & GExtensionOverridableBit) != 0U) {
            extension_size += GExtensionOverridableBytes;
        }
        if ((tag.extension_mask & GExtensionExternalObjectsBit) != 0U) {
            extension_size += GExtensionExternalObjectsBytes;
        }
        const std::uint64_t tag_end = tag.tag_offset + tag.tag_size;
        const std::uint64_t extension_start =
            tag_end >= extension_size ? tag_end - extension_size : tag_end;
        info.extension_offset = base + extension_start;
        info.extension_size = extension_size;
        info.extension_payload_offset = info.extension_offset + GExtensionMaskBytes;
        info.extension_payload_size = extension_size - GExtensionMaskBytes;
    }
    return info;
}

/** Flattens one recursive type-name node tree into preorder public records. */
std::uint32_t append_type_node(const TypeNameNode& node, std::uint32_t parent, std::uint32_t depth,
                               std::vector<uasset_tagged_type_node_info>& out) {
    const std::uint32_t index = static_cast<std::uint32_t>(out.size());
    uasset_tagged_type_node_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.name = {node.name.index, node.name.number};
    info.inner_count = node.inner_count;
    info.parent_index = parent;
    info.first_child = UASSET_TAGGED_TYPE_NO_INDEX;
    info.next_sibling = UASSET_TAGGED_TYPE_NO_INDEX;
    info.depth = depth;
    out.push_back(info);
    if (!node.children.empty()) {
        out[index].first_child = static_cast<std::uint32_t>(out.size());
        std::uint32_t previous = UASSET_TAGGED_TYPE_NO_INDEX;
        for (const TypeNameNode& child : node.children) {
            const std::uint32_t child_index = append_type_node(child, index, depth + 1U, out);
            if (previous != UASSET_TAGGED_TYPE_NO_INDEX) {
                out[previous].next_sibling = child_index;
            }
            previous = child_index;
        }
    }
    return index;
}
} // namespace

uasset_status libuasset::c_api_detail::snapshot_tagged_properties(
    const TaggedPropertyStream& stream, std::uint64_t base, uasset_tagged_property_list** out_list,
    uasset_error* error) {
    const std::vector<TaggedPropertyTag>& tags = stream.properties;
    // The parser includes a validated None tag at the end.
    if (tags.empty() || tags.size() - 1 > std::numeric_limits<std::uint32_t>::max()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Invalid number of parsed property tags");
    }
    const std::size_t count = tags.size() - 1;
    std::unique_ptr<uasset_tagged_property_list> list =
        std::make_unique<uasset_tagged_property_list>();
    list->has_root_class_control = stream.has_root_class_control;
    list->root_control_mask = stream.root_control_mask;
    list->root_has_overridden_operation = stream.root_has_overridden_operation;
    list->root_overridden_property_operation = stream.root_overridden_operation;
    if (stream.has_root_class_control) {
        list->root_control_offset = base;
        list->root_control_size = stream.root_has_overridden_operation ? 2U : 1U;
    }
    list->type_trees.resize(count);
    list->entries.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        list->entries.push_back(metadata(tags[index], base));
        if (!tags[index].type_tree.empty()) {
            (void)append_type_node(tags[index].type_tree.front(), UASSET_TAGGED_TYPE_NO_INDEX, 0U,
                                   list->type_trees[index]);
        }
    }
    collect_tagged_stream_diagnostics(stream, base, list->diagnostics);
    *out_list = list.release();
    return UASSET_OK;
}

uasset_status uasset_package_read_tagged_properties(uasset_package* package,
                                                    const uasset_tagged_stream_range* range,
                                                    uasset_tagged_property_list** out_list,
                                                    uasset_error* error) {
    return guard_tagged_operation(error, [&]() -> uasset_status {
        if (!package || !range || !out_list)
            return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Missing package, range or output");
        const ValueResult<ParsedTaggedExport> parsed =
            parse_tagged_export(package->package, *range);
        if (!parsed)
            return set_error(error, parsed.error());
        return snapshot_tagged_properties(parsed->stream, range->offset, out_list, error);
    });
}

uint32_t uasset_tagged_property_list_count(const uasset_tagged_property_list* list) {
    return list ? static_cast<uint32_t>(list->entries.size()) : 0U;
}

uasset_status uasset_tagged_property_list_get(const uasset_tagged_property_list* list,
                                              uint32_t ordinal, uasset_tagged_property_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!list || !out || ordinal >= list->entries.size())
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid property index or output");
            *out = list->entries[ordinal];
            return UASSET_OK;
        },
        "property-tag", "Unexpected property-list entry read failure");
}

uasset_status uasset_tagged_property_list_get_root_control(const uasset_tagged_property_list* list,
                                                           uasset_tagged_root_control_info* out,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property list and root control output are required");
            }
            uasset_tagged_root_control_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_root_class_control = list->has_root_class_control ? 1U : 0U;
            result.control_mask = list->root_control_mask;
            result.has_overridden_operation = list->root_has_overridden_operation ? 1U : 0U;
            result.overridden_property_operation = list->root_overridden_property_operation;
            result.offset = list->root_control_offset;
            result.size = list->root_control_size;
            *out = result;
            return UASSET_OK;
        },
        "property-tag", "Unexpected property-list root control read failure");
}

uint32_t uasset_tagged_property_list_type_node_count(const uasset_tagged_property_list* list,
                                                     uint32_t ordinal) {
    if (list == nullptr || ordinal >= list->type_trees.size() ||
        list->type_trees[ordinal].size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(list->type_trees[ordinal].size());
}

uasset_status uasset_tagged_property_list_get_type_node(const uasset_tagged_property_list* list,
                                                        uint32_t ordinal, uint32_t node_index,
                                                        uasset_tagged_type_node_info* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out == nullptr || ordinal >= list->type_trees.size() ||
                node_index >= list->type_trees[ordinal].size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid property list, ordinal, node index or output");
            }
            *out = list->type_trees[ordinal][node_index];
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        "property-tag", "Unexpected property-list type node read failure");
}

uint32_t uasset_tagged_property_list_diagnostic_count(const uasset_tagged_property_list* list) {
    if (list == nullptr || list->diagnostics.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(list->diagnostics.size());
}

uasset_status uasset_tagged_property_list_get_diagnostic(const uasset_tagged_property_list* list,
                                                         uint32_t index,
                                                         uasset_severity* out_severity,
                                                         uasset_string* out_message,
                                                         uasset_error* error) {
    if (list == nullptr || out_severity == nullptr || out_message == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid property list diagnostic arguments");
    }
    if (index >= list->diagnostics.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property list diagnostic index is out of range");
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const libuasset::Diagnostic& diagnostic = list->diagnostics[index];
            uasset_severity severity = UASSET_SEVERITY_INFO;
            switch (diagnostic.severity) {
            case libuasset::Severity::info:
                severity = UASSET_SEVERITY_INFO;
                break;
            case libuasset::Severity::warning:
                severity = UASSET_SEVERITY_WARNING;
                break;
            case libuasset::Severity::error:
                severity = UASSET_SEVERITY_ERROR;
                break;
            }
            const uasset_status status = make_uasset_string(diagnostic.message, out_message, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_severity = severity;
            return UASSET_OK;
        },
        "property-tag", "Unexpected property-list diagnostic copy failure");
}

void uasset_tagged_property_list_release(uasset_tagged_property_list* list) {
    delete list;
}
