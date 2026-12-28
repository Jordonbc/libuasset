// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/property_stream_write.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stream_writer.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "property-stream-write";
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GMaxDescriptorNodes = 1U << 16;
constexpr std::size_t GMaxDescriptorDepth = 64U;
constexpr std::uint8_t GFlagUnknown = 0xC0U;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

NameRef to_name_ref(const uasset_name_ref& ref) noexcept {
    return {ref.index, ref.number};
}

/** Converts native A, B, C, D word bytes to a Guid. */
Guid to_guid(const std::uint8_t bytes[16]) noexcept {
    std::uint32_t words[GGuidWordCount] = {0U, 0U, 0U, 0U};
    for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[word * 4U + byte])
                     << static_cast<std::uint32_t>(8U * byte);
        }
        words[word] = value;
    }
    return Guid{words[0], words[1], words[2], words[3]};
}

bool name_ref_zero(const uasset_name_ref& ref) noexcept {
    return ref.index == 0 && ref.number == 0;
}

/** Builds a recursive type-name tree from a preorder node array. */
Status build_type_node(const uasset_property_type_node* nodes, std::size_t count,
                       std::size_t& cursor, std::size_t depth, std::size_t& total,
                       TypeNameNode& out) {
    if (depth > GMaxDescriptorDepth || cursor >= count || total >= count ||
        total >= GMaxDescriptorNodes) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid preorder property type-name nodes", GSection));
    }
    const uasset_property_type_node& input = nodes[cursor];
    if (input.inner_count < 0) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Negative type-name InnerCount", GSection));
    }
    out.name = to_name_ref(input.name);
    out.inner_count = input.inner_count;
    ++cursor;
    ++total;
    if (static_cast<std::size_t>(input.inner_count) > count - cursor) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node InnerCount exceeds node array",
                                          GSection));
    }
    out.children.reserve(static_cast<std::size_t>(input.inner_count));
    for (std::int32_t index = 0; index < input.inner_count; ++index) {
        TypeNameNode child;
        const Status status = build_type_node(nodes, count, cursor, depth + 1U, total, child);
        if (!status) {
            return status;
        }
        out.children.push_back(std::move(child));
    }
    return {};
}

Status build_type_tree(const uasset_property_type_node* nodes, std::size_t count,
                       TypeNameNode& out) {
    if (nodes == nullptr || count == 0U || count > GMaxDescriptorNodes) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property type-name nodes are required", GSection));
    }
    std::size_t cursor = 0U;
    std::size_t total = 0U;
    const Status status = build_type_node(nodes, count, cursor, 0U, total, out);
    if (!status) {
        return status;
    }
    if (cursor != count) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node array has trailing nodes", GSection));
    }
    return {};
}

Status convert_tag_descriptor(const uasset_property_tag_desc* input, PropertyTagDescriptor& out) {
    if (input == nullptr || input->struct_size != sizeof(uasset_property_tag_desc)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid property tag descriptor", GSection));
    }
    out.name = to_name_ref(input->name);
    if (input->type_node_count > 0U) {
        const Status tree =
            build_type_tree(input->type_nodes, input->type_node_count, out.type_tree);
        if (!tree) {
            return tree;
        }
    } else if (input->type_nodes != nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node pointer without node count", GSection));
    }
    if ((input->flags & GFlagUnknown) != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown modern property tag flags", GSection));
    }
    out.flags = input->flags;
    out.legacy_type = to_name_ref(input->legacy_type);
    if (input->has_legacy_struct_name != 0U) {
        out.legacy_struct_name = to_name_ref(input->legacy_struct_name);
    } else if (!name_ref_zero(input->legacy_struct_name)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy struct name without presence flag", GSection));
    }
    if (input->has_legacy_inner_type != 0U) {
        out.legacy_inner_type = to_name_ref(input->legacy_inner_type);
    } else if (!name_ref_zero(input->legacy_inner_type)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy inner type without presence flag", GSection));
    }
    if (input->has_legacy_value_type != 0U) {
        out.legacy_value_type = to_name_ref(input->legacy_value_type);
    } else if (!name_ref_zero(input->legacy_value_type)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy value type without presence flag", GSection));
    }
    if (input->has_legacy_enum_name != 0U) {
        out.legacy_enum_name = to_name_ref(input->legacy_enum_name);
    } else if (!name_ref_zero(input->legacy_enum_name)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy enum name without presence flag", GSection));
    }
    if (input->has_legacy_struct_guid != 0U) {
        out.legacy_struct_guid = to_guid(input->legacy_struct_guid);
    } else {
        bool nonzero = false;
        for (std::size_t index = 0U; index < 16U; ++index) {
            nonzero |= input->legacy_struct_guid[index] != 0U;
        }
        if (nonzero) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Legacy struct GUID without presence flag",
                                              GSection));
        }
    }
    out.has_array_index = input->has_array_index != 0U;
    out.array_index = input->array_index;
    out.has_property_guid = input->has_property_guid != 0U;
    if (out.has_property_guid) {
        out.property_guid = to_guid(input->property_guid);
    } else {
        bool nonzero = false;
        for (std::size_t index = 0U; index < 16U; ++index) {
            nonzero |= input->property_guid[index] != 0U;
        }
        if (nonzero) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Property Guid bytes without presence flag",
                                              GSection));
        }
    }
    out.has_extensions = input->has_extensions != 0U;
    out.extension_mask = input->extension_mask;
    out.overridden_property_operation = input->overridden_property_operation;
    out.experimental_overridable_logic = input->experimental_overridable_logic != 0U;
    out.experimental_external_objects = input->experimental_external_objects != 0U;
    out.binary_or_native_serialize = input->binary_or_native_serialize != 0U;
    out.bool_true = input->bool_true != 0U;
    out.skipped_serialize = input->skipped_serialize != 0U;
    return {};
}

uasset_status copy_buffer(const std::vector<std::uint8_t>& encoded, std::uint8_t** out_data,
                          std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(encoded.size()));
    if (buffer == nullptr && !encoded.empty()) {
        return fail(error, UASSET_ERROR_INTERNAL, "Property stream output allocation failed");
    }
    if (!encoded.empty()) {
        std::memcpy(buffer, encoded.data(), encoded.size());
    }
    *out_data = buffer;
    *out_size = encoded.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_encode_property_type_tree(const uasset_package* package,
                                                       const uasset_property_type_node* nodes,
                                                       std::size_t node_count,
                                                       std::uint8_t** out_data,
                                                       std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package or property type-tree outputs");
            }
            TypeNameNode root;
            const Status tree = build_type_tree(nodes, node_count, root);
            if (!tree) {
                return set_error(error, tree.error());
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_property_type_tree(root, package->package);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_buffer(*encoded, out_data, out_size, error);
        },
        GSection);
}

uasset_status uasset_package_encode_property_tag(const uasset_package* package,
                                                 const uasset_property_tag_desc* descriptor,
                                                 std::size_t value_size, std::uint8_t** out_data,
                                                 std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || descriptor == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, tag descriptor or outputs");
            }
            PropertyTagDescriptor tag;
            const Status converted = convert_tag_descriptor(descriptor, tag);
            if (!converted) {
                return set_error(error, converted.error());
            }
            const PropertyTagEncodingContext context{&package->package, nullptr};
            std::vector<std::uint8_t> encoded;
            const ValueResult<PropertyTagLayout> layout =
                encode_property_tag(tag, value_size, context, encoded);
            if (!layout) {
                return set_error(error, layout.error());
            }
            return copy_buffer(encoded, out_data, out_size, error);
        },
        GSection);
}

uasset_status uasset_package_encode_property_stream(const uasset_package* package,
                                                    const uasset_property_stream_desc* descriptor,
                                                    std::uint8_t** out_data, std::size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || descriptor == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream descriptor or outputs");
            }
            if (descriptor->struct_size != sizeof(uasset_property_stream_desc)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid property stream descriptor");
            }
            if (descriptor->entry_count > 0U && descriptor->entries == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing stream entries");
            }
            if (descriptor->root_control_mask != 0U && descriptor->root_control_mask != 0x02U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Root class-control mask has unknown bits");
            }
            TaggedStreamInput input;
            input.class_stream = descriptor->class_stream != 0U;
            input.root_control.has_overridden_operation =
                descriptor->has_overridden_operation != 0U ||
                descriptor->root_control_mask == 0x02U;
            input.root_control.overridden_property_operation =
                descriptor->overridden_property_operation;
            if ((descriptor->root_control_mask == 0x02U) !=
                    input.root_control.has_overridden_operation ||
                (descriptor->root_control_mask == 0U &&
                 descriptor->overridden_property_operation != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Root control mask and operation disagree");
            }
            input.entries.reserve(descriptor->entry_count);
            for (std::size_t index = 0U; index < descriptor->entry_count; ++index) {
                const uasset_property_stream_entry& entry = descriptor->entries[index];
                if (entry.tag == nullptr || (entry.value == nullptr && entry.value_size != 0U)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Missing stream entry tag or value bytes");
                }
                PropertyEntryInput converted;
                const Status tag_status = convert_tag_descriptor(entry.tag, converted.tag);
                if (!tag_status) {
                    return set_error(error, tag_status.error());
                }
                if (entry.value_size != 0U) {
                    converted.value.assign(entry.value, entry.value + entry.value_size);
                }
                input.entries.push_back(std::move(converted));
            }
            const PropertyTagEncodingContext context{&package->package, nullptr};
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_tagged_stream(input, context);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_buffer(*encoded, out_data, out_size, error);
        },
        GSection);
}

namespace {

uasset_status apply_edit(uasset_package* package, std::uint32_t export_index, std::uint32_t ordinal,
                         TaggedStreamEditOperation operation,
                         const uasset_property_tag_desc* descriptor, const std::uint8_t* value,
                         std::size_t value_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr ||
                (operation != TaggedStreamEditOperation::remove && descriptor == nullptr) ||
                (value == nullptr && value_size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, tag descriptor or value bytes");
            }
            PropertyTagDescriptor tag;
            if (descriptor != nullptr) {
                const Status converted = convert_tag_descriptor(descriptor, tag);
                if (!converted) {
                    return set_error(error, converted.error());
                }
            }
            const std::span<const std::uint8_t> bytes =
                value == nullptr ? std::span<const std::uint8_t>{}
                                 : std::span<const std::uint8_t>(value, value_size);
            return edit_tagged_stream_entry(*package, export_index, ordinal, operation,
                                            descriptor != nullptr ? &tag : nullptr, bytes, error);
        },
        GSection);
}

} // namespace

uasset_status uasset_package_replace_tagged_property(uasset_package* package,
                                                     std::uint32_t export_index,
                                                     std::uint32_t ordinal,
                                                     const uasset_property_tag_desc* descriptor,
                                                     const std::uint8_t* value,
                                                     std::size_t value_size, uasset_error* error) {
    return apply_edit(package, export_index, ordinal, TaggedStreamEditOperation::replace,
                      descriptor, value, value_size, error);
}

uasset_status uasset_package_insert_tagged_property(uasset_package* package,
                                                    std::uint32_t export_index,
                                                    std::uint32_t ordinal,
                                                    const uasset_property_tag_desc* descriptor,
                                                    const std::uint8_t* value,
                                                    std::size_t value_size, uasset_error* error) {
    return apply_edit(package, export_index, ordinal, TaggedStreamEditOperation::insert, descriptor,
                      value, value_size, error);
}

uasset_status uasset_package_remove_tagged_property(uasset_package* package,
                                                    std::uint32_t export_index,
                                                    std::uint32_t ordinal, uasset_error* error) {
    return apply_edit(package, export_index, ordinal, TaggedStreamEditOperation::remove, nullptr,
                      nullptr, 0U, error);
}
