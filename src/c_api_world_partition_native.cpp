#include <libuasset/libuasset_world_partition.h>

#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "package_tables.h"

struct lu_wp_native_state {
    lu_wp_native_info info{};
    std::vector<std::string> generated_names;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-native";
constexpr std::uint32_t GMaxGeneratedNames = 1U << 20;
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

lu_status lu_package_decode_world_partition_native(
    const lu_package* package, const uint8_t* data, size_t size, uint32_t archive_mode,
    uint8_t include_streaming_policy_on_cook_gate, lu_wp_native_state** out_state,
    size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_state == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, inputs and outputs are required", GSection);
            }
            if (archive_mode != GModeNormal && archive_mode != GModePieDuplicate) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "WorldPartition archive mode is invalid", GSection);
            }
            const libuasset::Package& source = package->package;
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           source.byte_swapped);
            lu_wp_native_state decoded;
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
                if (!status || count < 0 || static_cast<std::uint32_t>(count) > GMaxGeneratedNames) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "GeneratedLevelStreamingPackageNames count is invalid",
                                        GSection);
                }
                decoded.info.has_generated_package_names = 1U;
                decoded.info.generated_package_name_count = static_cast<std::uint32_t>(count);
                decoded.generated_names.reserve(static_cast<std::size_t>(count));
                for (std::int32_t index = 0; index < count; ++index) {
                    ValueResult<libuasset::FString> name =
                        reader.read_fstring(libuasset::ParseLimits{});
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
            *out_consumed = static_cast<size_t>(reader.position());
            *out_state = new lu_wp_native_state(std::move(decoded));
            return LU_OK;
        },
        GSection, "Unexpected UWorldPartition native decode failure");
}

lu_status lu_wp_native_state_get_info(const lu_wp_native_state* state, lu_wp_native_info* out,
                                      lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (state == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "State and output are required", GSection);
            }
            *out = state->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected UWorldPartition native info read failure");
}

lu_status lu_wp_native_state_get_generated_package_name(const lu_wp_native_state* state,
                                                        uint32_t index, lu_string* out_name,
                                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (state == nullptr || out_name == nullptr ||
                index >= state->generated_names.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "State, index and output are required", GSection);
            }
            return make_lu_string(state->generated_names[index], out_name, error);
        },
        GSection, "Unexpected generated package name read failure");
}

void lu_wp_native_state_release(lu_wp_native_state* state) {
    delete state;
}
