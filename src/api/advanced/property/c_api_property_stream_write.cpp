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

#include "api/advanced/property/c_api_property_adapter_internal.h"
#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stream_writer.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "property-stream-write";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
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
            const Status tree = build_type_tree(nodes, node_count, GSection, root);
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
            const Status converted = convert_tag_descriptor(descriptor, GSection, tag);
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
                const Status tag_status =
                    convert_tag_descriptor(entry.tag, GSection, converted.tag);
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
                const Status converted = convert_tag_descriptor(descriptor, GSection, tag);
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
