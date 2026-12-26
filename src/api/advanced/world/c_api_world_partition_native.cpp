#include <libuasset/advanced/world/world_partition.h>

#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

struct uasset_wp_native_state {
    uasset_wp_native_info info{};
    std::vector<std::string> generated_names;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-native";
constexpr std::uint32_t GMaxGeneratedNames = 1U << 20;
constexpr std::uint64_t GFStringMinimumWireBytes = 4U;
constexpr std::uint32_t GModeNormal = 0U;
constexpr std::uint32_t GModePieDuplicate = 1U;

/** Validates one package index against the package tables. */
libuasset::Status validate_ref(const libuasset::Package& package, std::int32_t index) {
    const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
        index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(libuasset::make_error(
            libuasset::ErrorCategory::malformed_structure,
            "UWorldPartition reference package index is out of range", GSection));
    }
    return {};
}

} // namespace

uasset_status uasset_package_decode_world_partition_native(const uasset_package* package, const uint8_t* data,
                                                   size_t size, uint32_t archive_mode,
                                                   uint8_t include_streaming_policy_on_cook_gate,
                                                   uasset_wp_native_state** out_state,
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
            const libuasset::Package& source = package->package;
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           source.byte_swapped);
            uasset_wp_native_state decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            decoded.info.archive_mode = archive_mode;
            libuasset::Status status;
            if (archive_mode == GModeNormal) {
                bool cooked = false;
                status = reader.read_bool32(cooked);
                if (!status) {
                    return set_error(error, status.error());
                }
                decoded.info.has_cooked = 1U;
                decoded.info.is_cooked = cooked ? 1U : 0U;
                if (cooked && include_streaming_policy_on_cook_gate != 0U) {
                    std::int32_t policy_ref = 0;
                    status = reader.read_i32(policy_ref);
                    if (!status) {
                        return set_error(error, status.error());
                    }
                    status = validate_ref(source, policy_ref);
                    if (!status) {
                        return set_error(error, status.error());
                    }
                    decoded.info.has_streaming_policy = 1U;
                    decoded.info.has_cooked_streaming_policy = 1U;
                    decoded.info.streaming_policy_ref = policy_ref;
                }
            } else {
                std::int32_t data_layer_manager = 0;
                std::int32_t policy_ref = 0;
                status = reader.read_i32(data_layer_manager);
                status = status ? reader.read_i32(policy_ref) : status;
                if (!status) {
                    return set_error(error, status.error());
                }
                status = validate_ref(source, data_layer_manager);
                status = status ? validate_ref(source, policy_ref) : status;
                if (!status) {
                    return set_error(error, status.error());
                }
                decoded.info.has_external_data_layer_manager = 1U;
                decoded.info.external_data_layer_manager_ref = data_layer_manager;
                decoded.info.has_streaming_policy = 1U;
                decoded.info.streaming_policy_ref = policy_ref;
                std::int32_t count = 0;
                status = reader.read_i32(count);
                const std::size_t max_names = libuasset::bounded_limit(
                    libuasset::effective_max_entries(source.limits), GMaxGeneratedNames);
                if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_names) {
                    return set_error(error,
                                     libuasset::bounded_limit_error(
                                         libuasset::ErrorCategory::malformed_structure,
                                         "GeneratedLevelStreamingPackageNames count is invalid",
                                         GSection, "generated_package_names", max_names));
                }
                const std::uint64_t name_bytes =
                    static_cast<std::uint64_t>(count) * GFStringMinimumWireBytes;
                if (name_bytes > reader.remaining()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "GeneratedLevelStreamingPackageNames array is truncated",
                                        GSection);
                }
                decoded.info.has_generated_package_names = 1U;
                decoded.info.generated_package_name_count = static_cast<std::uint32_t>(count);
                decoded.generated_names.reserve(static_cast<std::size_t>(count));
                for (std::int32_t index = 0; index < count; ++index) {
                    ValueResult<libuasset::FString> name = reader.read_fstring(source.limits);
                    if (!name) {
                        return set_error(error, name.error());
                    }
                    decoded.generated_names.push_back(name->to_utf8());
                }
                bool is_pie = false;
                status = reader.read_bool32(is_pie);
                if (!status) {
                    return set_error(error, status.error());
                }
                decoded.info.has_is_pie = 1U;
                decoded.info.is_pie = is_pie ? 1U : 0U;
            }
            decoded.info.native_end_offset = reader.position();
            const size_t consumed = static_cast<size_t>(reader.position());
            std::unique_ptr<uasset_wp_native_state> handle = std::make_unique<uasset_wp_native_state>();
            handle->info = decoded.info;
            handle->generated_names = std::move(decoded.generated_names);
            *out_consumed = consumed;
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
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "WorldPartition export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (!libuasset::package_ascii_name_equal(*class_path,
                                                     "/Script/Engine.WorldPartition")) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a documented UWorldPartition", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status frame_status = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            uasset_tagged_property_list_release(list);
            if (frame_status != UASSET_OK) {
                return frame_status;
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "WorldPartition native tail offset exceeds export payload",
                                    GSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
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
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = static_cast<uint64_t>(tail.size());
            result.consumed_size = static_cast<uint64_t>(consumed);
            result.opaque_tail_offset = frame.native_tail_offset + consumed;
            result.opaque_tail_size = static_cast<uint64_t>(tail.size() - consumed);
            *out_state = state;
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected UWorldPartition native export decode failure");
}

uasset_status uasset_wp_native_state_get_info(const uasset_wp_native_state* state, uasset_wp_native_info* out,
                                      uasset_error* error) {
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
                                                        uint32_t index, uasset_string* out_name,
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
