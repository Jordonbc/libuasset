#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/material_asset_readers.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/properties.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "material-record-write";
constexpr std::size_t GMaxListEntries = 1U << 20;
constexpr std::size_t GMaxExpressionInputTailBytes = 16U << 20;
constexpr std::size_t GMaskFieldCount = 5U;

uasset_status invalid(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

/** Copies writer bytes into malloc-compatible public storage. */
uasset_status publish(BinaryWriter& writer, std::uint8_t** out_data, std::size_t* out_size,
                      uasset_error* error) {
    std::vector<std::uint8_t> bytes = writer.take_bytes();
    std::uint8_t* data = static_cast<std::uint8_t*>(std::malloc(bytes.empty() ? 1U : bytes.size()));
    if (data == nullptr) {
        return tagged_error(error, UASSET_ERROR_INTERNAL,
                            "Material record output allocation failed", GSection);
    }
    if (!bytes.empty())
        std::memcpy(data, bytes.data(), bytes.size());
    *out_data = data;
    *out_size = bytes.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_material_shader_maps_encode(uint8_t swapped, const uint8_t* const* blocks,
                                                 const std::size_t* block_sizes,
                                                 std::uint32_t block_count, std::uint8_t** out_data,
                                                 std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Byte order and output pointers are required");
            }
            const std::size_t max_entries =
                std::min(GMaxListEntries, effective_max_entries(ParseLimits{}));
            if (static_cast<std::size_t>(block_count) > max_entries) {
                return invalid(error, "Shader map resource count exceeds configured limits");
            }
            if (block_count != 0U && (blocks == nullptr || block_sizes == nullptr)) {
                return invalid(error, "Shader map resource arrays are required");
            }
            for (std::uint32_t index = 0U; index < block_count; ++index) {
                if (block_sizes[index] >
                        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
                    (block_sizes[index] != 0U && blocks[index] == nullptr)) {
                    return invalid(error, "Shader map resource block is missing or oversized");
                }
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_i32(static_cast<std::int32_t>(block_count));
            for (std::uint32_t index = 0U; index < block_count; ++index) {
                writer.write_i32(static_cast<std::int32_t>(block_sizes[index]));
                if (block_sizes[index] != 0U) {
                    writer.write_bytes(
                        std::span<const std::uint8_t>(blocks[index], block_sizes[index]));
                }
            }
            return publish(writer, out_data, out_size, error);
        },
        GSection, "Unexpected shader-map encode failure");
}

uasset_status uasset_expression_input_prefix_encode(uint8_t swapped,
                                                    const uasset_expression_input_write_desc* desc,
                                                    std::uint8_t** out_data, std::size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || desc == nullptr || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Byte order, expression input description and outputs are "
                                      "required");
            }
            if (desc->struct_size != sizeof(uasset_expression_input_write_desc) ||
                desc->pins_store_fname > 1U || desc->material_input > 1U ||
                desc->use_constant > 1U || desc->reserved != 0U) {
                return invalid(error, "Invalid expression input descriptor size or flags");
            }
            if (desc->material_input == 0U) {
                if (desc->use_constant != 0U || desc->opaque_tail != nullptr ||
                    desc->opaque_tail_size != 0U) {
                    return invalid(error,
                                   "Non-material expression input forbids UseConstant and tail");
                }
            } else if (desc->opaque_tail_size > GMaxExpressionInputTailBytes ||
                       (desc->opaque_tail_size != 0U && desc->opaque_tail == nullptr)) {
                return invalid(error, "Expression input opaque tail is missing or oversized");
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_i32(desc->expression_ref);
            writer.write_i32(desc->output_index);
            if (desc->pins_store_fname != 0U) {
                writer.write_name_ref(NameRef{desc->input_name.index, desc->input_name.number});
            }
            const std::int32_t masks[GMaskFieldCount] = {desc->mask, desc->mask_r, desc->mask_g,
                                                         desc->mask_b, desc->mask_a};
            for (std::int32_t mask : masks)
                writer.write_i32(mask);
            if (desc->material_input != 0U) {
                writer.write_bool32(desc->use_constant != 0U);
                if (desc->opaque_tail_size != 0U) {
                    writer.write_bytes(
                        std::span<const std::uint8_t>(desc->opaque_tail, desc->opaque_tail_size));
                }
            }
            return publish(writer, out_data, out_size, error);
        },
        GSection, "Unexpected expression-input encode failure");
}

uasset_status uasset_package_encode_material_cached_stream(
    const uasset_package* package, uint8_t has_saved_cached_data_gate, uint8_t saved_cached_data,
    const uint8_t* cached_struct_stream, size_t cached_struct_stream_size, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Package and cached-stream outputs are required");
            }
            if (has_saved_cached_data_gate > 1U || saved_cached_data > 1U) {
                return invalid(error, "Material cached-stream flags must be 0 or 1");
            }
            const Status package_status =
                asset_write_detail::require_versioned_editor_package(package->package);
            if (!package_status)
                return set_error(error, package_status.error());
            if (has_saved_cached_data_gate == 0U) {
                if (saved_cached_data != 0U || cached_struct_stream != nullptr ||
                    cached_struct_stream_size != 0U) {
                    return invalid(error,
                                   "Cached-data bool or stream supplied while gate is clear");
                }
                BinaryWriter empty(package->package.byte_swapped);
                return publish(empty, out_data, out_size, error);
            }
            BinaryWriter writer(package->package.byte_swapped);
            writer.write_bool32(saved_cached_data != 0U);
            if (saved_cached_data != 0U) {
                if (cached_struct_stream == nullptr || cached_struct_stream_size == 0U) {
                    return invalid(error, "Saved cached-data bool requires a tagged struct stream");
                }
                const Package& source = package->package;
                const VersionView versions(source.summary.versions, source.summary.custom_versions);
                Diagnostics diagnostics;
                const std::span<const uint8_t> bytes(cached_struct_stream,
                                                     cached_struct_stream_size);
                const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
                    bytes, false, versions, source.names, source.limits, diagnostics,
                    source.byte_swapped, false);
                if (!parsed)
                    return set_error(error, parsed.error());
                if (parsed->consumed_size != bytes.size()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Cached material stream has trailing bytes", GSection);
                }
                writer.write_bytes(bytes);
            } else if (cached_struct_stream != nullptr || cached_struct_stream_size != 0U) {
                return invalid(error,
                               "Cached stream supplied while saved-cached-data bool is zero");
            }
            return publish(writer, out_data, out_size, error);
        },
        GSection, "Unexpected material cached-stream encode failure");
}

uasset_status uasset_material_force_nanite_usage_encode(uint8_t swapped, uint8_t force_nanite_usage,
                                                        uint8_t* out, size_t size,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || out == nullptr || size != 4U || force_nanite_usage > 1U) {
                return invalid(error, "Invalid byte order, bool value or four-byte output buffer");
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_bool32(force_nanite_usage != 0U);
            std::memcpy(out, writer.bytes().data(), 4U);
            return UASSET_OK;
        },
        GSection, "Unexpected bForceNaniteUsage encode failure");
}

uasset_status uasset_material_expression_legacy_color_encode(uint8_t swapped, uint32_t color_word,
                                                             uint8_t* out, size_t size,
                                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1U || out == nullptr || size != 4U) {
                return invalid(error, "Invalid byte order or four-byte output buffer");
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_u32(color_word);
            std::memcpy(out, writer.bytes().data(), 4U);
            return UASSET_OK;
        },
        GSection, "Unexpected legacy expression color encode failure");
}
