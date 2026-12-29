// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_native_decode.h"

#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "world/world_package_reference.h"
#include "world/world_prefix_layout.h"

namespace libuasset {

namespace {

constexpr const char* GSection = world_prefix_layout::GWorldPartitionNativeSection;

} // namespace

Status require_world_partition_export(const Package& package, std::uint32_t export_index) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "WorldPartition export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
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
    SerializationContext context = world_prefix_layout::make_context(package.limits);
    LoadArchive archive(reader, context);
    world_prefix_layout::WorldPartitionPrefixWire wire;
    wire.archive_mode = archive_mode;
    wire.include_streaming_policy_on_cook_gate = include_streaming_policy_on_cook_gate;
    const auto validate_ref = [&package](std::int32_t reference) -> Status {
        return validate_world_package_reference(package, reference, "UWorldPartition reference",
                                                GSection);
    };
    const Status status =
        world_prefix_layout::transfer_world_partition_prefix(archive, wire, validate_ref);
    if (!status) {
        return std::unexpected(status.error());
    }
    WorldPartitionNativeDecode decoded;
    decoded.archive_mode = archive_mode;
    if (world_prefix_layout::world_partition_mode_is_normal(archive_mode)) {
        decoded.has_cooked = true;
        decoded.is_cooked = wire.is_cooked;
        if (wire.is_cooked && include_streaming_policy_on_cook_gate) {
            decoded.has_streaming_policy = true;
            decoded.has_cooked_streaming_policy = true;
            decoded.streaming_policy_ref = wire.streaming_policy_ref;
        }
    } else {
        decoded.has_external_data_layer_manager = true;
        decoded.external_data_layer_manager_ref = wire.external_data_layer_manager_ref;
        decoded.has_streaming_policy = true;
        decoded.streaming_policy_ref = wire.streaming_policy_ref;
        decoded.has_generated_package_names = true;
        decoded.generated_names = std::move(wire.generated_names_text);
        decoded.has_is_pie = true;
        decoded.is_pie = wire.is_pie;
    }
    decoded.native_end_offset = reader.position();
    return decoded;
}

} // namespace libuasset
