// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>

#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/object_property_frame.h"
#include "world/world_partition_native_decode.h"

struct uasset_wp_native_state {
    uasset_wp_native_info info{};
    std::vector<std::string> generated_names;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-native";
constexpr std::uint32_t GModeNormal = 0U;
constexpr std::uint32_t GModePieDuplicate = 1U;

} // namespace

uasset_status uasset_package_decode_world_partition_native(
    const uasset_package* package, const uint8_t* data, size_t size, uint32_t archive_mode,
    uint8_t include_streaming_policy_on_cook_gate, uasset_wp_native_state** out_state,
    size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_state == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs and outputs are required", GSection);
            }
            if (archive_mode != GModeNormal && archive_mode != GModePieDuplicate) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "WorldPartition archive mode is invalid", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const libuasset::ValueResult<libuasset::WorldPartitionNativeDecode> decoded =
                libuasset::decode_world_partition_native(package->package, bytes, archive_mode,
                                                         include_streaming_policy_on_cook_gate !=
                                                             0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_wp_native_state state;
            std::memset(&state.info, 0, sizeof(state.info));
            state.info.struct_size = sizeof(state.info);
            state.info.archive_mode = archive_mode;
            state.info.has_cooked = decoded->has_cooked ? 1U : 0U;
            state.info.is_cooked = decoded->is_cooked ? 1U : 0U;
            state.info.has_streaming_policy = decoded->has_streaming_policy ? 1U : 0U;
            state.info.has_cooked_streaming_policy = decoded->has_cooked_streaming_policy ? 1U : 0U;
            state.info.streaming_policy_ref = decoded->streaming_policy_ref;
            state.info.has_external_data_layer_manager =
                decoded->has_external_data_layer_manager ? 1U : 0U;
            state.info.external_data_layer_manager_ref = decoded->external_data_layer_manager_ref;
            state.info.has_generated_package_names = decoded->has_generated_package_names ? 1U : 0U;
            state.info.generated_package_name_count =
                static_cast<std::uint32_t>(decoded->generated_names.size());
            state.info.has_is_pie = decoded->has_is_pie ? 1U : 0U;
            state.info.is_pie = decoded->is_pie ? 1U : 0U;
            state.info.native_end_offset = decoded->native_end_offset;
            state.generated_names = decoded->generated_names;
            std::unique_ptr<uasset_wp_native_state> handle =
                std::make_unique<uasset_wp_native_state>(std::move(state));
            *out_consumed = static_cast<size_t>(decoded->native_end_offset);
            *out_state = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected UWorldPartition native decode failure");
}

uasset_status uasset_package_decode_world_partition_native_export(
    const uasset_package* package, uint32_t export_index, uint32_t archive_mode,
    uint8_t include_streaming_policy_on_cook_gate, uasset_wp_native_state** out_state,
    uasset_wp_native_export_info* out_info, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_state == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            const libuasset::Status partition =
                libuasset::require_world_partition_export(source, export_index);
            if (!partition) {
                return set_error(error, partition.error());
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            const libuasset::ValueResult<libuasset::ObjectPropertyFrameRead> frame =
                libuasset::read_export_property_frame(source, export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            if (frame->native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "WorldPartition native tail offset exceeds export payload",
                                    GSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame->native_tail_offset));
            uasset_wp_native_state* state = nullptr;
            size_t consumed = 0U;
            const uasset_status decode_status = uasset_package_decode_world_partition_native(
                package, tail.data(), tail.size(), archive_mode,
                include_streaming_policy_on_cook_gate, &state, &consumed, error);
            if (decode_status != UASSET_OK) {
                return decode_status;
            }
            uasset_wp_native_export_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.export_index = export_index;
            result.native_tail_offset = frame->native_tail_offset;
            result.native_tail_size = static_cast<uint64_t>(tail.size());
            result.consumed_size = static_cast<uint64_t>(consumed);
            result.opaque_tail_offset = frame->native_tail_offset + consumed;
            result.opaque_tail_size = static_cast<uint64_t>(tail.size() - consumed);
            *out_state = state;
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected UWorldPartition native export decode failure");
}

uasset_status uasset_wp_native_state_get_info(const uasset_wp_native_state* state,
                                              uasset_wp_native_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (state == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "State and output are required", GSection);
            }
            *out = state->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected UWorldPartition native info read failure");
}

uasset_status uasset_wp_native_state_get_generated_package_name(const uasset_wp_native_state* state,
                                                                uint32_t index,
                                                                uasset_string* out_name,
                                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (state == nullptr || out_name == nullptr || index >= state->generated_names.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "State, index and output are required", GSection);
            }
            return make_uasset_string(state->generated_names[index], out_name, error);
        },
        GSection, "Unexpected generated package name read failure");
}

void uasset_wp_native_state_release(uasset_wp_native_state* state) {
    delete state;
}
