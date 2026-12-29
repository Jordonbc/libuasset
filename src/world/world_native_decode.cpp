// SPDX-License-Identifier: MPL-2.0

#include "world/world_native_decode.h"

#include <cstring>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "world/world_package_reference.h"
#include "world/world_prefix_layout.h"

namespace libuasset {

namespace {

using world_prefix_layout::GMaxEntries;
using world_prefix_layout::GNameRefBytes;

constexpr const char* GSection = world_prefix_layout::GWorldLevelsSection;
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr std::size_t GTransformRotationCount = world_prefix_layout::GTransformRotationCount;
constexpr std::size_t GTransformTranslationCount = world_prefix_layout::GTransformTranslationCount;
constexpr std::size_t GTransformScaleCount = world_prefix_layout::GTransformScaleCount;

} // namespace

Status require_world_export(const Package& package, std::uint32_t export_index) {
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    if (*class_path != GWorldClassPath) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not /Script/Engine.World", GSection));
    }
    return {};
}

Status validate_world_prefix_offsets(const Package& package, std::uint32_t export_index) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
        !entry.has_script_offsets) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Loading/saving UWorld prefix requires UE5 script offsets", GSection));
    }
    if (entry.script_serialization_start_offset != world_prefix_layout::GWorldPrefixBytes ||
        entry.script_serialization_end_offset <= entry.script_serialization_start_offset) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "UWorld loading/saving prefix is not four bytes",
                                          GSection));
    }
    return {};
}

ValueResult<WorldPrefixDecode> decode_world_prefix(const Package& package,
                                                   std::uint32_t export_index) {
    const Status world = require_world_export(package, export_index);
    if (!world) {
        return std::unexpected(world.error());
    }
    const ExportEntry& entry = package.exports[export_index];
    if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
        !entry.has_script_offsets) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "UWorld prefix requires authoritative UE5 script offsets",
                                          GSection));
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start != world_prefix_layout::GWorldPrefixBytes || end <= start) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "UWorld prefix is not the four-byte loading/saving PersistentLevel form", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    if (end < 0 || static_cast<std::uint64_t>(end) > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export script offsets exceed the payload", GSection));
    }
    BinaryReader reader(payload, package.byte_swapped);
    SerializationContext context = world_prefix_layout::make_context(package.limits);
    LoadArchive archive(reader, context);
    std::int32_t persistent_level = 0;
    if (!archive.i32(persistent_level)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UWorld PersistentLevel reference is truncated",
                                          GSection));
    }
    const PackageIndexClassification classified =
        classify_package_index_for(package, persistent_level);
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UWorld PersistentLevel package index is out of range",
                                          GSection));
    }
    WorldPrefixDecode decoded;
    decoded.persistent_level = persistent_level;
    decoded.script_end_offset = static_cast<std::uint64_t>(end);
    return decoded;
}

ValueResult<WorldNativePrefixDecoded> decode_world_native_prefix(const Package& package,
                                                                 std::uint32_t export_index,
                                                                 std::uint32_t archive_mode) {
    const Status world = require_world_export(package, export_index);
    if (!world) {
        return std::unexpected(world.error());
    }
    const ExportEntry& entry = package.exports[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", GSection));
    }
    const std::int64_t script_start =
        entry.has_script_offsets ? entry.script_serialization_start_offset : 0;
    const std::int64_t script_end =
        entry.has_script_offsets ? entry.script_serialization_end_offset : 0;
    if (world_prefix_layout::world_mode_is_loading(archive_mode)) {
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
            !entry.has_script_offsets) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Loading/saving UWorld prefix requires UE5 script offsets", GSection));
        }
        if (script_start != world_prefix_layout::GWorldPrefixBytes || script_end <= script_start) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "UWorld loading/saving prefix is not four bytes",
                                              GSection));
        }
    }
    BinaryReader reader(payload, package.byte_swapped);
    SerializationContext context = world_prefix_layout::make_context(package.limits);
    LoadArchive archive(reader, context);
    world_prefix_layout::WorldNativePrefixWire wire;
    const auto validate_ref = [&package](std::int32_t reference) -> Status {
        return validate_world_package_reference(package, reference, "World/level", GSection);
    };
    const Status transferred = world_prefix_layout::transfer_world_native_prefix(
        archive, wire, archive_mode, validate_ref);
    if (!transferred) {
        return std::unexpected(transferred.error());
    }
    WorldNativePrefixDecoded decoded;
    decoded.persistent_level = wire.persistent_level;
    decoded.current_level = wire.current_level;
    decoded.levels = std::move(wire.levels);
    decoded.url = std::move(wire.url_text);
    if (world_prefix_layout::world_mode_is_non_loading(archive_mode)) {
        if (entry.has_script_offsets && script_start > 0 &&
            script_start != static_cast<std::int64_t>(reader.position())) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "UWorld script start disagrees with non-loading prefix end", GSection));
        }
    }
    if (entry.has_script_offsets && static_cast<std::uint64_t>(script_end) > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "UWorld script bounds exceed the export payload",
                                          GSection));
    }
    decoded.native_end_offset = reader.position();
    return decoded;
}

ValueResult<LevelActorsDecode> decode_level_actors(bool swapped,
                                                   std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ULevel Actors count is truncated", GSection));
    }
    const std::size_t max_level_refs =
        bounded_limit(effective_max_entries(ParseLimits{}),
                      static_cast<std::size_t>(world_prefix_layout::GMaxLevelRefs));
    if (count < 0 || static_cast<std::uint64_t>(count) > max_level_refs) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   "ULevel Actors count is invalid", GSection,
                                                   "level.actors", max_level_refs));
    }
    const std::uint64_t needed =
        static_cast<std::uint64_t>(count) * world_prefix_layout::GLevelRefBytes;
    if (needed > reader.remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ULevel Actors array is truncated", GSection));
    }
    LevelActorsDecode decoded;
    decoded.actor_count = static_cast<std::uint32_t>(count);
    decoded.actors_offset = 4U;
    decoded.consumed = 4U + needed;
    return decoded;
}

ValueResult<std::int32_t> read_level_actor_ref(std::span<const std::uint8_t> bytes, bool swapped,
                                               std::uint32_t index) {
    BinaryReader reader(bytes, swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count) || count < 0 || index >= static_cast<std::uint32_t>(count)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Actor index is out of range or count is invalid",
                                          GSection));
    }
    const std::uint64_t offset = 4U + static_cast<std::uint64_t>(index) * 4U;
    if (offset + 4U > bytes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Actor reference is truncated", GSection));
    }
    const Status seek = reader.seek(offset);
    if (!seek) {
        return std::unexpected(seek.error());
    }
    std::int32_t ref = 0;
    if (!reader.read_i32(ref)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Actor reference is truncated", GSection));
    }
    return ref;
}

ValueResult<std::array<std::uint32_t, 8>>
decode_actor_instance_guid(bool swapped, std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, swapped);
    std::array<std::uint32_t, 8> words{};
    for (std::size_t guid_index = 0U; guid_index < 2U; ++guid_index) {
        Guid guid;
        if (!reader.read_guid(guid)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FActorInstanceGuid is truncated", GSection));
        }
        words[guid_index * 4U] = guid.a;
        words[guid_index * 4U + 1U] = guid.b;
        words[guid_index * 4U + 2U] = guid.c;
        words[guid_index * 4U + 3U] = guid.d;
    }
    return words;
}

ValueResult<std::array<std::uint32_t, 4>>
decode_level_instance_actor_guid(bool swapped, std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, swapped);
    Guid guid;
    if (!reader.read_guid(guid)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "LevelInstanceActorGuid is truncated", GSection));
    }
    return std::array<std::uint32_t, 4>{guid.a, guid.b, guid.c, guid.d};
}

Status read_validated_name(BinaryReader& reader, const Package& package, NameRef& out) {
    const Status status = reader.read_name_ref(out);
    if (!status) {
        return status;
    }
    return package.names.validate_reference(out, package.limits);
}

Status read_guid_words(BinaryReader& reader, std::uint32_t out_words[4]) {
    Guid guid;
    const Status status = reader.read_guid(guid);
    if (!status) {
        return status;
    }
    out_words[0] = guid.a;
    out_words[1] = guid.b;
    out_words[2] = guid.c;
    out_words[3] = guid.d;
    return {};
}

Status read_lwc_floats(BinaryReader& reader, double* out, std::size_t count, bool wide) {
    for (std::size_t index = 0U; index < count; ++index) {
        if (wide) {
            const Status status = reader.read_f64(out[index]);
            if (!status) {
                return status;
            }
        } else {
            float value = 0.0F;
            const Status status = reader.read_f32(value);
            if (!status) {
                return status;
            }
            out[index] = static_cast<double>(value);
        }
    }
    return {};
}

Status read_transform_wire(BinaryReader& reader, double rotation[4], double translation[3],
                           double scale[3], bool wide) {
    Status status = read_lwc_floats(reader, rotation, GTransformRotationCount, wide);
    status =
        status ? read_lwc_floats(reader, translation, GTransformTranslationCount, wide) : status;
    status = status ? read_lwc_floats(reader, scale, GTransformScaleCount, wide) : status;
    return status;
}

ValueResult<RuntimeCellDataPrefixDecoded>
decode_runtime_cell_data_prefix(bool swapped, std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, swapped);
    SerializationContext context = world_prefix_layout::make_context(ParseLimits{});
    LoadArchive archive(reader, context);
    world_prefix_layout::RuntimeCellDataPrefixWire wire;
    const Status status = world_prefix_layout::transfer_runtime_cell_data_prefix(archive, wire);
    if (!status) {
        return std::unexpected(status.error());
    }
    RuntimeCellDataPrefixDecoded decoded;
    decoded.debug_name_length = wire.debug_name_length;
    decoded.opaque_tail_offset = wire.opaque_tail_offset;
    decoded.consumed = wire.consumed;
    decoded.debug_name = std::move(wire.debug_name_text);
    return decoded;
}

ValueResult<DataLayersWire> decode_data_layers_wire(bool swapped,
                                                    std::span<const std::uint8_t> bytes,
                                                    const ParseLimits& limits, bool validate,
                                                    const NameTable* names, const char* limit_path,
                                                    const char* section,
                                                    const DataLayersWireMessages& messages) {
    BinaryReader reader(bytes, swapped);
    DataLayersWire decoded;
    Status status = reader.read_bool32(decoded.flag);
    if (!status) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure, messages.bool_invalid, section));
    }
    std::int32_t count = 0;
    status = reader.read_i32(count);
    const std::size_t max_entries = bounded_limit(effective_max_entries(limits), GMaxEntries);
    if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_entries ||
        static_cast<std::uint64_t>(count) * GNameRefBytes > reader.remaining()) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   messages.array_invalid, section, limit_path,
                                                   max_entries));
    }
    decoded.names.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        NameRef name;
        status = reader.read_name_ref(name);
        if (!status) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure, messages.entry_truncated, section));
        }
        if (validate) {
            const Status valid = names->validate_reference(name, limits);
            if (!valid) {
                return std::unexpected(valid.error());
            }
        }
        decoded.names.push_back(name);
    }
    return decoded;
}

ValueResult<RuntimeCellMappingDecoded>
decode_runtime_cell_mapping(const Package& package, std::span<const std::uint8_t> bytes,
                            const char* section) {
    BinaryReader reader(bytes, package.byte_swapped);
    world_prefix_layout::CellMappingContext context(package);
    LoadArchive archive(reader, context.context());
    world_prefix_layout::RuntimeCellMappingWire wire;
    const Status status =
        world_prefix_layout::transfer_runtime_cell_mapping(archive, package, wire, section);
    if (!status) {
        return std::unexpected(status.error());
    }
    RuntimeCellMappingDecoded decoded;
    decoded.package_name = wire.package_name;
    decoded.path = wire.path;
    decoded.base_class_package_name = wire.base_class_package_name;
    decoded.base_class_name = wire.base_class_name;
    decoded.native_class_package_name = wire.native_class_package_name;
    decoded.native_class_name = wire.native_class_name;
    decoded.container_id_words = wire.container_id_words;
    for (std::size_t index = 0U; index < 4U; ++index) {
        decoded.container_rotation[index] = wire.container_rotation[index];
        decoded.editor_parent_rotation[index] = wire.editor_parent_rotation[index];
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        decoded.container_translation[index] = wire.container_translation[index];
        decoded.container_scale[index] = wire.container_scale[index];
        decoded.editor_parent_translation[index] = wire.editor_parent_translation[index];
        decoded.editor_parent_scale[index] = wire.editor_parent_scale[index];
    }
    decoded.container_package = wire.container_package;
    decoded.world_package = wire.world_package;
    decoded.actor_instance_guid_words = wire.actor_instance_guid_words;
    decoded.loaded_path = wire.loaded_path;
    decoded.is_editor_only = wire.is_editor_only;
    decoded.property_override_count = wire.property_override_count;
    decoded.opaque_tail_offset = wire.opaque_tail_offset;
    decoded.opaque_tail_size = wire.opaque_tail_size;
    return decoded;
}

} // namespace libuasset
