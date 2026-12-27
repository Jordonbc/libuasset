// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_native_decode.h"

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "wp-native";
constexpr std::uint32_t GMaxGeneratedNames = 1U << 20;
constexpr std::uint64_t GFStringMinimumWireBytes = 4U;
constexpr std::uint32_t GModeNormal = 0U;
constexpr std::uint32_t GModePieDuplicate = 1U;

Status validate_ref(const Package& package, std::int32_t index) {
    const PackageIndexClassification classified =
        classify_package_index(index, static_cast<std::int32_t>(package.exports.entries().size()),
                               static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "UWorldPartition reference package index is out of range",
                                          GSection));
    }
    return {};
}

} // namespace

Status require_world_partition_export(const Package& package, std::uint32_t export_index) {
    if (export_index >= package.exports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "WorldPartition export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    if (!package_ascii_name_equal(*class_path, "/Script/Engine.WorldPartition")) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export is not a documented UWorldPartition", GSection));
    }
    return {};
}

ValueResult<WorldPartitionNativeDecode>
decode_world_partition_native(const Package& package, std::span<const std::uint8_t> bytes,
                              std::uint32_t archive_mode,
                              bool include_streaming_policy_on_cook_gate) {
    BinaryReader reader(bytes, package.byte_swapped);
    WorldPartitionNativeDecode decoded;
    decoded.archive_mode = archive_mode;
    Status status;
    if (archive_mode == GModeNormal) {
        bool cooked = false;
        status = reader.read_bool32(cooked);
        if (!status) {
            return std::unexpected(status.error());
        }
        decoded.has_cooked = true;
        decoded.is_cooked = cooked;
        if (cooked && include_streaming_policy_on_cook_gate) {
            std::int32_t policy_ref = 0;
            status = reader.read_i32(policy_ref);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = validate_ref(package, policy_ref);
            if (!status) {
                return std::unexpected(status.error());
            }
            decoded.has_streaming_policy = true;
            decoded.has_cooked_streaming_policy = true;
            decoded.streaming_policy_ref = policy_ref;
        }
    } else if (archive_mode == GModePieDuplicate) {
        std::int32_t data_layer_manager = 0;
        std::int32_t policy_ref = 0;
        status = reader.read_i32(data_layer_manager);
        status = status ? reader.read_i32(policy_ref) : status;
        if (!status) {
            return std::unexpected(status.error());
        }
        status = validate_ref(package, data_layer_manager);
        status = status ? validate_ref(package, policy_ref) : status;
        if (!status) {
            return std::unexpected(status.error());
        }
        decoded.has_external_data_layer_manager = true;
        decoded.external_data_layer_manager_ref = data_layer_manager;
        decoded.has_streaming_policy = true;
        decoded.streaming_policy_ref = policy_ref;
        std::int32_t count = 0;
        status = reader.read_i32(count);
        const std::size_t max_names =
            bounded_limit(effective_max_entries(package.limits), GMaxGeneratedNames);
        if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_names) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::malformed_structure,
                                    "GeneratedLevelStreamingPackageNames count is invalid",
                                    GSection, "generated_package_names", max_names));
        }
        const std::uint64_t name_bytes =
            static_cast<std::uint64_t>(count) * GFStringMinimumWireBytes;
        if (name_bytes > reader.remaining()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "GeneratedLevelStreamingPackageNames array is truncated", GSection));
        }
        decoded.has_generated_package_names = true;
        decoded.generated_names.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            ValueResult<FString> name = reader.read_fstring(package.limits);
            if (!name) {
                return std::unexpected(name.error());
            }
            decoded.generated_names.push_back(name->to_utf8());
        }
        bool is_pie = false;
        status = reader.read_bool32(is_pie);
        if (!status) {
            return std::unexpected(status.error());
        }
        decoded.has_is_pie = true;
        decoded.is_pie = is_pie;
    } else {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "WorldPartition archive mode is invalid", GSection));
    }
    decoded.native_end_offset = reader.position();
    return decoded;
}

} // namespace libuasset
