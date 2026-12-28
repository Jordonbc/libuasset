// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/material_asset_readers.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"
#include "assets/asset_wire_codecs.h"
#include "assets/material_record_codec.h"
#include "core/parse_limits.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "material-record-write";
constexpr std::size_t GMaxListEntries = 1U << 20;
constexpr std::size_t GMaxExpressionInputTailBytes = 16U << 20;

uasset_status invalid(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

/** Validates expression-input descriptor flags and converts them to private form. */
uasset_status expression_input_desc(const uasset_expression_input_write_desc& desc,
                                    asset_wire::ExpressionInputWriteDesc& out,
                                    uasset_error* error) {
    if (desc.struct_size != sizeof(uasset_expression_input_write_desc) ||
        desc.pins_store_fname > 1U || desc.material_input > 1U || desc.use_constant > 1U ||
        desc.reserved != 0U) {
        return invalid(error, "Invalid expression input descriptor size or flags");
    }
    if (desc.material_input == 0U) {
        if (desc.use_constant != 0U || desc.opaque_tail != nullptr || desc.opaque_tail_size != 0U) {
            return invalid(error, "Non-material expression input forbids UseConstant and tail");
        }
    } else if (desc.opaque_tail_size > GMaxExpressionInputTailBytes ||
               (desc.opaque_tail_size != 0U && desc.opaque_tail == nullptr)) {
        return invalid(error, "Expression input opaque tail is missing or oversized");
    }
    out.expression_ref = desc.expression_ref;
    out.output_index = desc.output_index;
    out.input_name = NameRef{desc.input_name.index, desc.input_name.number};
    out.masks = {desc.mask, desc.mask_r, desc.mask_g, desc.mask_b, desc.mask_a};
    out.pins_store_fname = desc.pins_store_fname != 0U;
    out.material_input = desc.material_input != 0U;
    out.use_constant = desc.use_constant != 0U;
    if (desc.material_input != 0U && desc.opaque_tail_size != 0U) {
        out.opaque_tail = std::span<const std::uint8_t>(desc.opaque_tail, desc.opaque_tail_size);
    }
    return UASSET_OK;
}

/** Validates a four-byte output buffer for a word encoder. */
uasset_status validate_word32_output(const std::uint8_t* out, size_t size, const char* message,
                                     uasset_error* error) {
    if (out == nullptr || size != 4U) {
        return invalid(error, message);
    }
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
            std::vector<std::span<const std::uint8_t>> spans;
            spans.reserve(block_count);
            for (std::uint32_t index = 0U; index < block_count; ++index) {
                const std::size_t size = block_sizes[index];
                if (size != 0U && blocks[index] == nullptr) {
                    return invalid(error, "Shader map resource block is missing or oversized");
                }
                spans.emplace_back(size != 0U ? blocks[index] : nullptr, size);
            }
            const ValueResult<std::vector<std::uint8_t>> bytes =
                asset_wire::encode_material_shader_maps(swapped != 0U, spans, ParseLimits{},
                                                        GSection);
            if (!bytes) {
                return set_error(error, bytes.error());
            }
            return publish_uasset_bytes(*bytes, out_data, out_size,
                                        "Material record output allocation failed", GSection,
                                        error);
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
            asset_wire::ExpressionInputWriteDesc translated;
            const uasset_status desc_status = expression_input_desc(*desc, translated, error);
            if (desc_status != UASSET_OK) {
                return desc_status;
            }
            const ValueResult<std::vector<std::uint8_t>> bytes =
                asset_wire::encode_expression_input_prefix(swapped != 0U, translated, GSection);
            if (!bytes) {
                return set_error(error, bytes.error());
            }
            return publish_uasset_bytes(*bytes, out_data, out_size,
                                        "Material record output allocation failed", GSection,
                                        error);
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
            asset_write_detail::MaterialCachedStreamInput input;
            input.has_saved_cached_data_gate = has_saved_cached_data_gate != 0U;
            input.saved_cached_data = saved_cached_data != 0U;
            input.cached_struct_stream = cached_struct_stream;
            input.cached_struct_stream_size = cached_struct_stream_size;
            const ValueResult<std::vector<std::uint8_t>> bytes =
                asset_write_detail::encode_material_cached_stream(package->package, input,
                                                                  GSection);
            if (!bytes) {
                return set_error(error, bytes.error());
            }
            return publish_uasset_bytes(*bytes, out_data, out_size,
                                        "Material record output allocation failed", GSection,
                                        error);
        },
        GSection, "Unexpected material cached-stream encode failure");
}

uasset_status uasset_material_force_nanite_usage_encode(uint8_t swapped, uint8_t force_nanite_usage,
                                                        uint8_t* out, size_t size,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            constexpr const char* kMessage =
                "Invalid byte order, bool value or four-byte output buffer";
            if (swapped > 1U || force_nanite_usage > 1U) {
                return invalid(error, kMessage);
            }
            const uasset_status output_status = validate_word32_output(out, size, kMessage, error);
            if (output_status != UASSET_OK) {
                return output_status;
            }
            const std::array<std::uint8_t, 4> bytes =
                asset_wire::encode_word32(swapped != 0U, force_nanite_usage != 0U ? 1U : 0U);
            std::memcpy(out, bytes.data(), bytes.size());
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
            constexpr const char* kMessage = "Invalid byte order or four-byte output buffer";
            if (swapped > 1U) {
                return invalid(error, kMessage);
            }
            const uasset_status output_status = validate_word32_output(out, size, kMessage, error);
            if (output_status != UASSET_OK) {
                return output_status;
            }
            const std::array<std::uint8_t, 4> bytes =
                asset_wire::encode_word32(swapped != 0U, color_word);
            std::memcpy(out, bytes.data(), bytes.size());
            return UASSET_OK;
        },
        GSection, "Unexpected legacy expression color encode failure");
}
