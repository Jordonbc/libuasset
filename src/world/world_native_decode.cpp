// SPDX-License-Identifier: MPL-2.0

#include "world/world_native_decode.h"

#include <cstring>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "world-levels";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr std::int64_t GPrefixBytes = 4;
constexpr std::int32_t GMaxLevelRefs = 1 << 20;
constexpr std::uint64_t GLevelRefBytes = 4U;
constexpr std::uint32_t GModeLoadingSaving = 0U;
constexpr std::uint32_t GModeNonLoading = 1U;
constexpr std::size_t GMaxEntries = 1U << 20;
constexpr std::size_t GNameRefBytes = 8U;
constexpr std::size_t GTransformRotationCount = 4U;
constexpr std::size_t GTransformTranslationCount = 3U;
constexpr std::size_t GTransformScaleCount = 3U;

Status validate_reference(const Package& package, std::int32_t index) {
    const PackageIndexClassification classified =
        classify_package_index(index, static_cast<std::int32_t>(package.exports.entries().size()),
                               static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "World/level package index is out of range", GSection));
    }
    return {};
}

} // namespace

Status require_world_export(const Package& package, std::uint32_t export_index) {
    const auto& exports = package.exports.entries();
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
    if (export_index >= package.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
        !entry.has_script_offsets) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Loading/saving UWorld prefix requires UE5 script offsets", GSection));
    }
    if (entry.script_serialization_start_offset != GPrefixBytes ||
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
    const ExportEntry& entry = package.exports.entries()[export_index];
    if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
        !entry.has_script_offsets) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "UWorld prefix requires authoritative UE5 script offsets",
                                          GSection));
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start != GPrefixBytes || end <= start) {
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
    std::int32_t persistent_level = 0;
    if (!reader.read_i32(persistent_level)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "UWorld PersistentLevel reference is truncated",
                                          GSection));
    }
    const PackageIndexClassification classified = classify_package_index(
        persistent_level, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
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
    const ExportEntry& entry = package.exports.entries()[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", GSection));
    }
    const std::int64_t script_start =
        entry.has_script_offsets ? entry.script_serialization_start_offset : 0;
    const std::int64_t script_end =
        entry.has_script_offsets ? entry.script_serialization_end_offset : 0;
    if (archive_mode == GModeLoadingSaving) {
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ||
            !entry.has_script_offsets) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Loading/saving UWorld prefix requires UE5 script offsets", GSection));
        }
        if (script_start != GPrefixBytes || script_end <= script_start) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "UWorld loading/saving prefix is not four bytes",
                                              GSection));
        }
    }
    BinaryReader reader(payload, package.byte_swapped);
    WorldNativePrefixDecoded decoded;
    std::int32_t persistent_level = 0;
    Status read = reader.read_i32(persistent_level);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "UWorld PersistentLevel is truncated", GSection));
    }
    const Status persistent_status = validate_reference(package, persistent_level);
    if (!persistent_status) {
        return std::unexpected(persistent_status.error());
    }
    decoded.persistent_level = persistent_level;
    if (archive_mode == GModeNonLoading) {
        std::int32_t level_count = 0;
        read = reader.read_i32(level_count);
        const std::size_t max_level_refs = bounded_limit(effective_max_entries(package.limits),
                                                         static_cast<std::size_t>(GMaxLevelRefs));
        if (!read || level_count < 0 || static_cast<std::uint64_t>(level_count) > max_level_refs) {
            return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                       "UWorld Levels array count is invalid",
                                                       GSection, "world.levels", max_level_refs));
        }
        const std::uint64_t level_bytes = static_cast<std::uint64_t>(level_count) * GLevelRefBytes;
        if (level_bytes > reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "UWorld Levels array entries are truncated",
                                              GSection));
        }
        decoded.levels.reserve(static_cast<std::size_t>(level_count));
        for (std::int32_t index = 0; index < level_count; ++index) {
            std::int32_t level_ref = 0;
            read = reader.read_i32(level_ref);
            if (!read) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "UWorld Levels array is truncated", GSection));
            }
            const Status level_status = validate_reference(package, level_ref);
            if (!level_status) {
                return std::unexpected(level_status.error());
            }
            decoded.levels.push_back(level_ref);
        }
        std::int32_t current_level = 0;
        read = reader.read_i32(current_level);
        if (!read) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "UWorld CurrentLevel is truncated", GSection));
        }
        const Status current_status = validate_reference(package, current_level);
        if (!current_status) {
            return std::unexpected(current_status.error());
        }
        decoded.current_level = current_level;
        ParseLimits limits = package.limits;
        ValueResult<FString> url = reader.read_fstring(limits);
        if (!url) {
            return std::unexpected(url.error());
        }
        decoded.url = url->to_utf8();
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
    const std::size_t max_level_refs = bounded_limit(effective_max_entries(ParseLimits{}),
                                                     static_cast<std::size_t>(GMaxLevelRefs));
    if (count < 0 || static_cast<std::uint64_t>(count) > max_level_refs) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   "ULevel Actors count is invalid", GSection,
                                                   "level.actors", max_level_refs));
    }
    const std::uint64_t needed = static_cast<std::uint64_t>(count) * GLevelRefBytes;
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
    Status seek = reader.seek(offset);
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

Status read_class_path_wire(BinaryReader& reader, const Package& package, bool top_level,
                            NameRef& package_name, NameRef& asset_name) {
    if (!top_level) {
        return read_validated_name(reader, package, asset_name);
    }
    Status status = read_validated_name(reader, package, package_name);
    if (status) {
        status = read_validated_name(reader, package, asset_name);
    }
    return status;
}

ValueResult<RuntimeCellDataPrefixDecoded>
decode_runtime_cell_data_prefix(bool swapped, std::span<const std::uint8_t> bytes) {
    BinaryReader reader(bytes, swapped);
    ValueResult<FString> debug_name = reader.read_fstring(ParseLimits{});
    if (!debug_name) {
        return std::unexpected(debug_name.error());
    }
    RuntimeCellDataPrefixDecoded decoded;
    decoded.debug_name_length = debug_name->stored_character_units();
    decoded.opaque_tail_offset = reader.position();
    decoded.consumed = static_cast<std::size_t>(reader.position());
    ValueResult<std::string> text = debug_name->to_utf8();
    if (!text) {
        return std::unexpected(text.error());
    }
    decoded.debug_name = std::move(*text);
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
    const bool lwc = package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    RuntimeCellMappingDecoded decoded;
    Status status = read_validated_name(reader, package, decoded.package_name);
    if (status) {
        status = read_validated_name(reader, package, decoded.path);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_class_path_wire(reader, package, true, decoded.base_class_package_name,
                                  decoded.base_class_name);
    if (status) {
        status = read_class_path_wire(reader, package, true, decoded.native_class_package_name,
                                      decoded.native_class_name);
    }
    if (status) {
        status = read_guid_words(reader, decoded.container_id_words.data());
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_transform_wire(reader, decoded.container_rotation, decoded.container_translation,
                                 decoded.container_scale, lwc);
    if (!status) {
        return std::unexpected(status.error());
    }
    status =
        read_transform_wire(reader, decoded.editor_parent_rotation,
                            decoded.editor_parent_translation, decoded.editor_parent_scale, lwc);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_validated_name(reader, package, decoded.container_package);
    if (status) {
        status = read_validated_name(reader, package, decoded.world_package);
    }
    if (status) {
        status = read_guid_words(reader, decoded.actor_instance_guid_words.data());
    }
    if (status) {
        status = read_validated_name(reader, package, decoded.loaded_path);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_bool32(decoded.is_editor_only);
    if (!status) {
        return std::unexpected(status.error());
    }
    std::int32_t override_count = 0;
    status = reader.read_i32(override_count);
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), GMaxEntries);
    if (!status || override_count < 0 || static_cast<std::uint32_t>(override_count) > max_entries) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   "PropertyOverrides array count is invalid",
                                                   section, "property_overrides", max_entries));
    }
    decoded.property_override_count = static_cast<std::uint32_t>(override_count);
    decoded.opaque_tail_offset = reader.position();
    decoded.opaque_tail_size = reader.remaining();
    return decoded;
}

} // namespace libuasset
