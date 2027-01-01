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
constexpr const char* GLevelClassPath = "/Script/Engine.Level";
constexpr std::size_t GTransformRotationCount = world_prefix_layout::GTransformRotationCount;
constexpr std::size_t GTransformTranslationCount = world_prefix_layout::GTransformTranslationCount;
constexpr std::size_t GTransformScaleCount = world_prefix_layout::GTransformScaleCount;

/** Builds a section-tagged error with a path (no offset). */
Error path_error(ErrorCategory category, std::string message, const char* path,
                 const char* limit = nullptr) {
    Error error = make_error(category, std::move(message), GSection);
    error.path = path != nullptr ? path : "";
    if (limit != nullptr) {
        error.limit = limit;
    }
    return error;
}

/** Locates the native section after Super's script span and lazy-GUID marker. */
Status locate_native_start(const Package& package, const ExportEntry& entry,
                           std::span<const std::uint8_t> payload, bool require_offsets,
                           std::uint64_t& out_offset) {
    out_offset = 0U;
    const bool has_offsets =
        package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) &&
        entry.has_script_offsets;
    if (!has_offsets) {
        return require_offsets
                   ? Status(std::unexpected(make_error(
                         ErrorCategory::unsupported_operation,
                         "Native layout requires authoritative UE5 script offsets", GSection)))
                   : Status{};
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start < 0 || end < start || static_cast<std::uint64_t>(end) > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export script offsets exceed the payload", GSection));
    }
    BinaryReader reader(payload, package.byte_swapped);
    const Status seek = reader.seek(static_cast<std::uint64_t>(end));
    if (!seek) {
        return std::unexpected(seek.error());
    }
    bool has_guid = false;
    if (!reader.read_bool32(has_guid)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Object lazy-GUID marker is truncated", GSection));
    }
    if (!has_guid) {
        out_offset = reader.position();
        return {};
    }
    Guid guid{};
    if (!reader.read_guid(guid)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Object lazy-GUID annotation is truncated", GSection));
    }
    out_offset = reader.position();
    return {};
}

/** Reads and validates one package reference with a field path. */
Status read_validated_ref(BinaryReader& reader, const Package& package, const char* label,
                          const char* path, std::int32_t& out) {
    if (!reader.read_i32(out)) {
        Error error = make_error(ErrorCategory::malformed_structure,
                                 std::string(label) + " reference is truncated", GSection);
        error.path = path;
        return std::unexpected(error);
    }
    return validate_world_package_reference(package, out, label, GSection, path,
                                            "valid-package-index");
}

/** Reads and validates one reference array, rejecting count/truncation anomalies. */
Status read_validated_ref_array(BinaryReader& reader, const Package& package, const char* label,
                                const char* path, std::vector<std::int32_t>& out) {
    out.clear();
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        Error error = make_error(ErrorCategory::malformed_structure,
                                 std::string(label) + " count is truncated", GSection);
        error.path = path;
        return std::unexpected(error);
    }
    const std::size_t max_refs =
        bounded_limit(effective_max_entries(package.limits), world_prefix_layout::GMaxLevelRefs);
    if (count < 0 || static_cast<std::uint64_t>(count) > max_refs) {
        Error error =
            bounded_limit_error(ErrorCategory::malformed_structure,
                                std::string(label) + " count is invalid", GSection, path, max_refs);
        return std::unexpected(error);
    }
    if (static_cast<std::uint64_t>(count) * world_prefix_layout::GLevelRefBytes >
        reader.remaining()) {
        Error error = make_error(ErrorCategory::malformed_structure,
                                 std::string(label) + " array is truncated", GSection);
        error.path = path;
        return std::unexpected(error);
    }
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t ref = 0;
        const Status status = read_validated_ref(reader, package, label, path, ref);
        if (!status) {
            return status;
        }
        out.push_back(ref);
    }
    return {};
}

/** Reads an FIntVector (three int32 values) for PIE-duplicate fields. */
Status read_int_vector(BinaryReader& reader, const char* label, std::int32_t out[3]) {
    for (std::size_t index = 0U; index < 3U; ++index) {
        if (!reader.read_i32(out[index])) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              std::string(label) + " is truncated", GSection));
        }
    }
    return {};
}

} // namespace

Status locate_object_native_start(const Package& package, const ExportEntry& entry,
                                  std::span<const std::uint8_t> payload, bool require_offsets,
                                  std::uint64_t& out_offset) {
    return locate_native_start(package, entry, payload, require_offsets, out_offset);
}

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
                       "Loading/saving UWorld layout requires UE5 script offsets", GSection));
    }
    if (entry.script_serialization_start_offset < 0 ||
        entry.script_serialization_end_offset < entry.script_serialization_start_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "UWorld script offsets are out of range", GSection));
    }
    return {};
}

ValueResult<WorldPrefixDecode> decode_world_prefix(const Package& package,
                                                   std::uint32_t export_index) {
    const Status offsets = validate_world_prefix_offsets(package, export_index);
    if (!offsets) {
        return std::unexpected(offsets.error());
    }
    const ValueResult<WorldNativePrefixDecoded> decoded = decode_world_native_prefix(
        package, export_index, world_prefix_layout::GWorldArchiveModeLoadingSaving, 0U);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    WorldPrefixDecode prefix;
    prefix.persistent_level = decoded->persistent_level;
    prefix.script_end_offset =
        static_cast<std::uint64_t>(package.exports[export_index].script_serialization_end_offset);
    return prefix;
}

ValueResult<WorldNativePrefixDecoded> decode_world_native_prefix(const Package& package,
                                                                 std::uint32_t export_index,
                                                                 std::uint32_t archive_mode,
                                                                 std::uint32_t flags) {
    const Status world = require_world_export(package, export_index);
    if (!world) {
        return std::unexpected(world.error());
    }
    if ((flags & world_prefix_layout::GWorldNativeFlagKnownFlags) != flags) {
        return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                          "UWorld native flag bits are invalid", "World.Flags"));
    }
    if (world_prefix_layout::world_mode_is_legacy_editors(archive_mode)) {
        return std::unexpected(path_error(ErrorCategory::unsupported_operation,
                                          "Legacy UWorld EditorViews layout is not specified",
                                          "World.ArchiveMode"));
    }
    const bool loading_saving = world_prefix_layout::world_mode_is_loading(archive_mode);
    if (!loading_saving && !world_prefix_layout::world_mode_is_non_loading(archive_mode)) {
        return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                          "UWorld archive mode value is invalid",
                                          "World.ArchiveMode"));
    }
    const ExportEntry& entry = package.exports[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", GSection));
    }
    std::uint64_t native_start = 0U;
    const Status located =
        locate_native_start(package, entry, payload, loading_saving, native_start);
    if (!located) {
        return std::unexpected(located.error());
    }
    BinaryReader reader(payload, package.byte_swapped);
    const Status seek = reader.seek(native_start);
    if (!seek) {
        return std::unexpected(seek.error());
    }
    WorldNativePrefixDecoded decoded;
    decoded.flags = flags;
    decoded.persistent_level = 0;
    Status status = read_validated_ref(reader, package, "UWorld PersistentLevel",
                                       "World.PersistentLevel", decoded.persistent_level);
    if (!status) {
        return std::unexpected(status.error());
    }
    if ((flags & world_prefix_layout::GWorldNativeFlagLegacyEditorViews) != 0U) {
        return std::unexpected(path_error(ErrorCategory::unsupported_operation,
                                          "Legacy FLevelViewportInfo layout is not specified",
                                          "World.LegacyEditorViews"));
    }
    if ((flags & world_prefix_layout::GWorldNativeFlagLegacySavegameSummary) != 0U) {
        status =
            read_validated_ref(reader, package, "UWorld legacy savegame summary",
                               "World.LegacySavegameSummary", decoded.legacy_savegame_summary_ref);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (!loading_saving) {
        status = read_validated_ref_array(reader, package, "UWorld Levels", "World.Levels",
                                          decoded.levels);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = read_validated_ref(reader, package, "UWorld CurrentLevel", "World.CurrentLevel",
                                    decoded.current_level);
        if (!status) {
            return std::unexpected(status.error());
        }
        // FURL member widths are not specified; stop before the URL record and
        // preserve the remaining non-persistent block bytes opaque.
        decoded.native_end_offset = reader.position();
        decoded.opaque_tail_offset = reader.position();
        decoded.opaque_tail_size = reader.remaining();
        return decoded;
    }
    status =
        read_validated_ref_array(reader, package, "UWorld ExtraReferencedObjects",
                                 "World.ExtraReferencedObjects", decoded.extra_referenced_objects);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = read_validated_ref_array(reader, package, "UWorld StreamingLevels",
                                      "World.StreamingLevels", decoded.streaming_levels);
    if (!status) {
        return std::unexpected(status.error());
    }
    if ((flags & world_prefix_layout::GWorldNativeFlagPieDuplicate) != 0U) {
        status = read_int_vector(reader, "UWorld OriginLocation", decoded.pie_origin_location);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = read_int_vector(reader, "UWorld RequestedOriginLocation",
                                 decoded.pie_requested_origin_location);
        if (!status) {
            return std::unexpected(status.error());
        }
        const ValueResult<FString> original = reader.read_fstring(package.limits);
        if (!original) {
            return std::unexpected(path_error(ErrorCategory::malformed_structure,
                                              "UWorld OriginalWorldName FString is truncated",
                                              "World.OriginalWorldName"));
        }
        decoded.pie_original_world_name = original->to_utf8();
    }
    if (reader.remaining() != 0U) {
        return std::unexpected(path_error(ErrorCategory::malformed_structure,
                                          "UWorld native layout has unexpected trailing bytes",
                                          "World.Trailing"));
    }
    decoded.native_end_offset = reader.position();
    return decoded;
}

ValueResult<LevelNativeDecoded>
decode_level_native(const Package& package, std::uint32_t export_index, std::uint32_t flags) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    if (*class_path != GLevelClassPath) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not /Script/Engine.Level", GSection));
    }
    if ((flags & world_prefix_layout::GLevelNativeFlagKnownFlags) != flags) {
        return std::unexpected(path_error(ErrorCategory::invalid_argument,
                                          "ULevel native flag bits are invalid", "Level.Flags"));
    }
    if ((flags & world_prefix_layout::GLevelNativeFlagLegacyTransArray) != 0U) {
        return std::unexpected(path_error(ErrorCategory::unsupported_operation,
                                          "Legacy ULevel TTransArray actor layout is not specified",
                                          "Level.Actors"));
    }
    if ((flags & world_prefix_layout::GLevelNativeFlagLegacyLoadBlocks) != 0U) {
        return std::unexpected(
            path_error(ErrorCategory::unsupported_operation,
                       "Legacy ULevel texture-streaming/light/tile load blocks are not specified",
                       "Level.LegacyBlocks"));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", GSection));
    }
    std::uint64_t native_start = 0U;
    const Status located = locate_native_start(package, entry, payload, true, native_start);
    if (!located) {
        return std::unexpected(located.error());
    }
    BinaryReader reader(payload, package.byte_swapped);
    const Status seek = reader.seek(native_start);
    if (!seek) {
        return std::unexpected(seek.error());
    }
    LevelNativeDecoded decoded;
    Status status =
        read_validated_ref_array(reader, package, "ULevel Actors", "Level.Actors", decoded.actors);
    if (!status) {
        return std::unexpected(status.error());
    }
    // FURL member widths are not specified; stop before URL and preserve all
    // following level fields as opaque bytes rather than misparsing them.
    decoded.opaque_tail_offset = reader.position();
    decoded.opaque_tail_size = reader.remaining();
    decoded.native_end_offset = payload.size();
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

ValueResult<RuntimeCellMappingDecoded>
decode_runtime_cell_mapping_overrides(const Package& package, std::span<const std::uint8_t> bytes,
                                      const char* section) {
    const ValueResult<RuntimeCellMappingDecoded> base =
        decode_runtime_cell_mapping(package, bytes, section);
    if (!base) {
        return base;
    }
    BinaryReader reader(bytes, package.byte_swapped);
    world_prefix_layout::CellMappingContext context(package);
    LoadArchive archive(reader, context.context());
    world_prefix_layout::RuntimeCellMappingWire wire;
    const Status status = world_prefix_layout::transfer_runtime_cell_mapping_overrides(
        archive, package, wire, section);
    if (!status) {
        return std::unexpected(status.error());
    }
    RuntimeCellMappingDecoded decoded = *base;
    decoded.property_overrides.clear();
    for (const world_prefix_layout::RuntimeCellPropertyOverrideWire& entry :
         wire.property_overrides) {
        RuntimeCellPropertyOverrideDecoded converted;
        converted.owner_container_id_words = entry.owner_container_id_words;
        converted.asset_path = entry.asset_path_text;
        converted.package_name = entry.package_name;
        converted.container_path = entry.container_path;
        decoded.property_overrides.push_back(std::move(converted));
    }
    decoded.opaque_tail_offset = wire.opaque_tail_offset;
    decoded.opaque_tail_size = wire.opaque_tail_size;
    return decoded;
}

} // namespace libuasset
