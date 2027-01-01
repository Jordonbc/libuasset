// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "world/world_partition_runtime_mapping.h"

namespace libuasset::world_prefix_layout {

/** Shared diagnostics sections for world prefix codecs. */
inline constexpr const char* GWorldLevelsSection = "world-levels";
inline constexpr const char* GWorldPartitionNativeSection = "wp-native";
inline constexpr const char* GWorldSerializationSection = "world-serialization";

/** UWorld archive layout modes (wire-layout choice, not I/O direction). */
inline constexpr std::uint32_t GWorldArchiveModeLoadingSaving = 0U;
inline constexpr std::uint32_t GWorldArchiveModeNonLoading = 1U;
inline constexpr std::uint32_t GWorldArchiveModeLegacyEditors = 2U;

/** Explicit UWorld native gate flags for gates without listed numeric ordinals.
 * shortcut: caller supplies legacy gate selection because the specifications name these
 * UE4 ordinals without numeric values; upgrade when gate ordinals are verified.
 */
inline constexpr std::uint32_t GWorldNativeFlagLegacyEditorViews = 0x1U;
inline constexpr std::uint32_t GWorldNativeFlagLegacySavegameSummary = 0x2U;
inline constexpr std::uint32_t GWorldNativeFlagPieDuplicate = 0x4U;
inline constexpr std::uint32_t GWorldNativeFlagPersistentSaveEditor = 0x8U;
inline constexpr std::uint32_t GWorldNativeFlagKnownFlags = 0xFU;

/** Explicit ULevel native gate flags for gate-directed branches. */
inline constexpr std::uint32_t GLevelNativeFlagLegacyTransArray = 0x1U;
inline constexpr std::uint32_t GLevelNativeFlagTransacting = 0x2U;
inline constexpr std::uint32_t GLevelNativeFlagPieDuplicate = 0x4U;
inline constexpr std::uint32_t GLevelNativeFlagLegacyLoadBlocks = 0x8U;
inline constexpr std::uint32_t GLevelNativeFlagFilterEditorOnly = 0x10U;
inline constexpr std::uint32_t GLevelNativeFlagKnownFlags = 0x1FU;

/** UWorldPartition archive layout modes (wire-layout choice, not I/O direction). */
inline constexpr std::uint32_t GWorldPartitionArchiveModeNormal = 0U;
inline constexpr std::uint32_t GWorldPartitionArchiveModePie = 1U;

/** Shared world prefix framing constants. */
inline constexpr std::int64_t GWorldPrefixBytes = 4;
inline constexpr std::int32_t GMaxLevelRefs = 1 << 20;
inline constexpr std::uint64_t GLevelRefBytes = 4U;
inline constexpr std::size_t GMaxEntries = 1U << 20;
inline constexpr std::size_t GNameRefBytes = 8U;
inline constexpr std::uint32_t GMaxGeneratedNames = 1U << 20;
inline constexpr std::uint64_t GFStringMinimumWireBytes = 4U;
inline constexpr std::size_t GMaxCellDebugNameCharacters = 1U << 20;
inline constexpr std::size_t GTransformRotationCount = 4U;
inline constexpr std::size_t GTransformTranslationCount = 3U;
inline constexpr std::size_t GTransformScaleCount = 3U;

inline bool world_mode_is_loading(std::uint32_t archive_mode) noexcept {
    return archive_mode == GWorldArchiveModeLoadingSaving;
}

inline bool world_mode_is_non_loading(std::uint32_t archive_mode) noexcept {
    return archive_mode == GWorldArchiveModeNonLoading;
}

inline bool world_mode_is_legacy_editors(std::uint32_t archive_mode) noexcept {
    return archive_mode == GWorldArchiveModeLegacyEditors;
}

inline bool world_partition_mode_is_normal(std::uint32_t archive_mode) noexcept {
    return archive_mode == GWorldPartitionArchiveModeNormal;
}

inline bool world_partition_mode_is_pie(std::uint32_t archive_mode) noexcept {
    return archive_mode == GWorldPartitionArchiveModePie;
}

/** Shared UWorld native prefix field state. */
template <typename LevelEntries, typename UrlText> struct WorldNativePrefixRecord {
    std::int32_t persistent_level = 0;
    LevelEntries levels{};
    std::int32_t current_level = 0;
    FString url;
    UrlText url_text{};
};

/** Decoded UWorld native prefix wire record. */
using WorldNativePrefixWire = WorldNativePrefixRecord<std::vector<std::int32_t>, std::string>;

/** Shared UWorldPartition native prefix field state. */
template <typename NameEntries, typename NameText> struct WorldPartitionPrefixRecord {
    std::uint32_t archive_mode = GWorldPartitionArchiveModeNormal;
    bool is_cooked = false;
    std::int32_t streaming_policy_ref = 0;
    bool include_streaming_policy_on_cook_gate = false;
    std::int32_t external_data_layer_manager_ref = 0;
    NameEntries generated_names{};
    NameText generated_names_text{};
    bool is_pie = false;
};

/** Decoded UWorldPartition native prefix wire record. */
using WorldPartitionPrefixWire =
    WorldPartitionPrefixRecord<std::vector<FString>, std::vector<std::string>>;

/** Shared runtime cell data prefix field state. */
struct RuntimeCellDataPrefixWire {
    FString debug_name;
    std::string debug_name_text;
    std::int32_t debug_name_length = 0;
    std::uint64_t opaque_tail_offset = 0U;
    std::size_t consumed = 0U;
};

/** One FWorldPartitionRuntimeCellPropertyOverride record. */
struct RuntimeCellPropertyOverrideWire {
    std::array<std::uint32_t, 4> owner_container_id_words{};
    FString asset_path;
    std::string asset_path_text;
    NameRef package_name{};
    std::vector<std::array<std::uint32_t, 4>> container_path;
};

/** Shared runtime cell object mapping field state. */
struct RuntimeCellMappingWire {
    NameRef package_name{};
    NameRef path{};
    NameRef base_class_package_name{};
    NameRef base_class_name{};
    NameRef native_class_package_name{};
    NameRef native_class_name{};
    std::array<std::uint32_t, 4> container_id_words{};
    double container_rotation[GTransformRotationCount] = {0.0, 0.0, 0.0, 0.0};
    double container_translation[GTransformTranslationCount] = {0.0, 0.0, 0.0};
    double container_scale[GTransformScaleCount] = {0.0, 0.0, 0.0};
    double editor_parent_rotation[GTransformRotationCount] = {0.0, 0.0, 0.0, 0.0};
    double editor_parent_translation[GTransformTranslationCount] = {0.0, 0.0, 0.0};
    double editor_parent_scale[GTransformScaleCount] = {0.0, 0.0, 0.0};
    NameRef container_package{};
    NameRef world_package{};
    std::array<std::uint32_t, 4> actor_instance_guid_words{};
    NameRef loaded_path{};
    bool is_editor_only = false;
    std::uint32_t property_override_count = 0U;
    std::vector<RuntimeCellPropertyOverrideWire> property_overrides;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::span<const std::uint8_t> opaque_override_bytes;
};

/** Package name resolver context for runtime cell mapping loads. */
struct WorldNameResolverState {
    const Package* package = nullptr;
};

inline Status validate_world_name_callback(void* context, const NameRef& reference,
                                           std::string_view field, const char* section,
                                           std::uint64_t offset) {
    (void)field;
    (void)section;
    (void)offset;
    const Package& package = *static_cast<const WorldNameResolverState*>(context)->package;
    return package.names.validate_reference(reference, package.limits);
}

/** Owns the resolver and archive context for runtime cell mapping loads. */
class CellMappingContext {
  public:
    explicit CellMappingContext(const Package& package) : state_{&package} {
        resolver_.context = &state_;
        resolver_.validate_name_ref = &validate_world_name_callback;
        context_.set_limits(package.limits).set_references(&resolver_);
    }
    CellMappingContext(const CellMappingContext&) = delete;
    CellMappingContext& operator=(const CellMappingContext&) = delete;

    SerializationContext& context() noexcept {
        return context_;
    }

  private:
    WorldNameResolverState state_;
    ArchiveReferenceResolver resolver_{};
    SerializationContext context_{};
};

inline SerializationContext make_context(const ParseLimits& limits) {
    SerializationContext context;
    context.set_limits(limits);
    return context;
}

template <SerializationArchive Archive>
Status transfer_fstring_field(Archive& archive, FString& value, std::size_t load_limit) {
    if constexpr (Archive::is_loading) {
        return archive.fstring(value, load_limit);
    } else {
        (void)load_limit;
        return archive.fstring(value);
    }
}

template <SerializationArchive Archive>
Status transfer_name_ref_field(Archive& archive, NameRef& reference) {
    const Status status = archive.name_ref(reference);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        return archive.validate_name_ref(reference, "", GWorldSerializationSection);
    } else {
        return status;
    }
}

template <SerializationArchive Archive>
Status transfer_guid_words_field(Archive& archive, std::array<std::uint32_t, 4>& words) {
    if constexpr (Archive::is_loading) {
        Guid guid;
        const Status status = archive.guid(guid);
        if (!status) {
            return status;
        }
        words = {guid.a, guid.b, guid.c, guid.d};
        return {};
    } else {
        const Guid guid{words[0], words[1], words[2], words[3]};
        return archive.guid(guid);
    }
}

template <SerializationArchive Archive>
Status transfer_lwc_floats_field(Archive& archive, double* values, std::size_t count, bool wide) {
    for (std::size_t index = 0U; index < count; ++index) {
        Status status;
        if constexpr (Archive::is_loading) {
            if (wide) {
                status = archive.f64(values[index]);
            } else {
                float value = 0.0F;
                status = archive.f32(value);
                if (status) {
                    values[index] = static_cast<double>(value);
                }
            }
        } else {
            if (wide) {
                status = archive.f64(values[index]);
            } else {
                status = archive.f32(static_cast<float>(values[index]));
            }
        }
        if (!status) {
            return status;
        }
    }
    return {};
}

template <SerializationArchive Archive>
Status transfer_transform_field(Archive& archive, double rotation[GTransformRotationCount],
                                double translation[GTransformTranslationCount],
                                double scale[GTransformScaleCount], bool wide) {
    Status status = transfer_lwc_floats_field(archive, rotation, GTransformRotationCount, wide);
    if (!status) {
        return status;
    }
    status = transfer_lwc_floats_field(archive, translation, GTransformTranslationCount, wide);
    if (!status) {
        return status;
    }
    return transfer_lwc_floats_field(archive, scale, GTransformScaleCount, wide);
}

template <SerializationArchive Archive, typename Wire, typename ValidateRef>
Status transfer_world_native_prefix(Archive& archive, Wire& wire, std::uint32_t archive_mode,
                                    ValidateRef&& validate_ref) {
    Status status = archive.i32(wire.persistent_level);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "UWorld PersistentLevel is truncated",
                                              GWorldLevelsSection));
        } else {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        status = validate_ref(wire.persistent_level);
        if (!status) {
            return status;
        }
    }
    if (!world_mode_is_non_loading(archive_mode)) {
        return {};
    }
    std::int32_t level_count = 0;
    if constexpr (Archive::is_loading) {
        status = archive.i32(level_count);
        const std::size_t max_level_refs = bounded_limit(effective_max_entries(archive.limits()),
                                                         static_cast<std::size_t>(GMaxLevelRefs));
        if (!status || level_count < 0 ||
            static_cast<std::uint64_t>(level_count) > max_level_refs) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::malformed_structure, "UWorld Levels array count is invalid",
                GWorldLevelsSection, "world.levels", max_level_refs));
        }
        const std::uint64_t level_bytes = static_cast<std::uint64_t>(level_count) * GLevelRefBytes;
        if (level_bytes > archive.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "UWorld Levels array entries are truncated",
                                              GWorldLevelsSection));
        }
        wire.levels.reserve(static_cast<std::size_t>(level_count));
    } else {
        level_count = static_cast<std::int32_t>(wire.levels.size());
        status = archive.i32(level_count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < level_count; ++index) {
        if constexpr (Archive::is_loading) {
            std::int32_t level_ref = 0;
            status = archive.i32(level_ref);
            if (!status) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "UWorld Levels array is truncated",
                                                  GWorldLevelsSection));
            }
            status = validate_ref(level_ref);
            if (!status) {
                return status;
            }
            wire.levels.push_back(level_ref);
        } else {
            status = archive.i32(wire.levels[static_cast<std::size_t>(index)]);
            if (!status) {
                return status;
            }
        }
    }
    status = archive.i32(wire.current_level);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "UWorld CurrentLevel is truncated",
                                              GWorldLevelsSection));
        } else {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        status = validate_ref(wire.current_level);
        if (!status) {
            return status;
        }
    }
    status = transfer_fstring_field(archive, wire.url, 0U);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        wire.url_text = wire.url.to_utf8();
    } else {
        (void)validate_ref;
    }
    return {};
}

template <SerializationArchive Archive, typename Wire, typename ValidateRef>
Status transfer_world_partition_prefix(Archive& archive, Wire& wire, ValidateRef&& validate_ref) {
    if (!world_partition_mode_is_normal(wire.archive_mode) &&
        !world_partition_mode_is_pie(wire.archive_mode)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "WorldPartition archive mode is invalid",
                                          GWorldPartitionNativeSection));
    }
    if (world_partition_mode_is_normal(wire.archive_mode)) {
        Status status = archive.bool32(wire.is_cooked);
        if (!status) {
            return status;
        }
        if (wire.is_cooked && wire.include_streaming_policy_on_cook_gate) {
            status = archive.i32(wire.streaming_policy_ref);
            if (!status) {
                return status;
            }
            if constexpr (Archive::is_loading) {
                status = validate_ref(wire.streaming_policy_ref);
                if (!status) {
                    return status;
                }
            }
        }
        return {};
    }
    Status status = archive.i32(wire.external_data_layer_manager_ref);
    status = status ? archive.i32(wire.streaming_policy_ref) : status;
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        status = validate_ref(wire.external_data_layer_manager_ref);
        status = status ? validate_ref(wire.streaming_policy_ref) : status;
        if (!status) {
            return status;
        }
    }
    std::int32_t count = 0;
    if constexpr (Archive::is_loading) {
        status = archive.i32(count);
        const std::size_t max_names = bounded_limit(effective_max_entries(archive.limits()),
                                                    static_cast<std::size_t>(GMaxGeneratedNames));
        if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_names) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::malformed_structure,
                "GeneratedLevelStreamingPackageNames count is invalid",
                GWorldPartitionNativeSection, "generated_package_names", max_names));
        }
        const std::uint64_t name_bytes =
            static_cast<std::uint64_t>(count) * GFStringMinimumWireBytes;
        if (name_bytes > archive.remaining()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "GeneratedLevelStreamingPackageNames array is truncated",
                           GWorldPartitionNativeSection));
        }
        wire.generated_names_text.reserve(static_cast<std::size_t>(count));
    } else {
        count = static_cast<std::int32_t>(wire.generated_names.size());
        status = archive.i32(count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < count; ++index) {
        if constexpr (Archive::is_loading) {
            FString name;
            status = archive.fstring(name);
            if (!status) {
                return status;
            }
            wire.generated_names_text.push_back(name.to_utf8());
        } else {
            status = archive.fstring(wire.generated_names[static_cast<std::size_t>(index)]);
            if (!status) {
                return status;
            }
        }
    }
    if constexpr (!Archive::is_loading) {
        (void)validate_ref;
    }
    return archive.bool32(wire.is_pie);
}

template <SerializationArchive Archive>
Status transfer_runtime_cell_data_prefix(Archive& archive, RuntimeCellDataPrefixWire& wire) {
    const Status status =
        transfer_fstring_field(archive, wire.debug_name, GMaxCellDebugNameCharacters);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        wire.debug_name_length = wire.debug_name.stored_character_units();
        wire.opaque_tail_offset = archive.position();
        wire.consumed = static_cast<std::size_t>(archive.position());
        wire.debug_name_text = wire.debug_name.to_utf8();
    }
    return {};
}

template <SerializationArchive Archive, bool ParseOverrides>
Status transfer_runtime_cell_mapping_impl(Archive& archive, const Package& package,
                                          RuntimeCellMappingWire& wire, const char* load_section) {
    if constexpr (Archive::is_loading) {
        const std::uint64_t start = archive.position();
        const std::span<const std::uint8_t> remaining(
            archive.reader().data() + start, static_cast<std::size_t>(archive.remaining()));
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> decoded =
            decode_wp_runtime_cell_mapping_tagged(package, remaining, load_section, ParseOverrides);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        wire.package_name = decoded->mapping.package_name;
        wire.path = decoded->mapping.path;
        wire.base_class_package_name = decoded->mapping.base_class_package_name;
        wire.base_class_name = decoded->mapping.base_class_name;
        wire.native_class_package_name = decoded->mapping.native_class_package_name;
        wire.native_class_name = decoded->mapping.native_class_name;
        wire.container_id_words = decoded->mapping.container_id_words;
        for (std::size_t i = 0U; i < 4U; ++i) {
            wire.container_rotation[i] = decoded->mapping.container_rotation[i];
            wire.editor_parent_rotation[i] = decoded->mapping.editor_parent_rotation[i];
        }
        for (std::size_t i = 0U; i < 3U; ++i) {
            wire.container_translation[i] = decoded->mapping.container_translation[i];
            wire.container_scale[i] = decoded->mapping.container_scale[i];
            wire.editor_parent_translation[i] = decoded->mapping.editor_parent_translation[i];
            wire.editor_parent_scale[i] = decoded->mapping.editor_parent_scale[i];
        }
        wire.container_package = decoded->mapping.container_package;
        wire.world_package = decoded->mapping.world_package;
        wire.actor_instance_guid_words = decoded->mapping.actor_instance_guid_words;
        wire.loaded_path = decoded->mapping.loaded_path;
        wire.is_editor_only = decoded->mapping.is_editor_only;
        wire.property_override_count = decoded->property_override_count;
        wire.property_overrides.clear();
        if constexpr (ParseOverrides) {
            wire.property_overrides.reserve(decoded->mapping.property_overrides.size());
            for (const RuntimeCellTaggedOverride& entry : decoded->mapping.property_overrides) {
                RuntimeCellPropertyOverrideWire converted;
                converted.owner_container_id_words = entry.owner_container_id_words;
                converted.asset_path = entry.asset_path;
                converted.asset_path_text = entry.asset_path_text;
                converted.package_name = entry.package_name;
                converted.container_path = entry.container_path;
                wire.property_overrides.push_back(std::move(converted));
            }
        }
        wire.opaque_tail_offset = decoded->consumed;
        wire.opaque_tail_size = decoded->opaque_tail_size;
        return archive.skip(decoded->consumed);
    } else {
        if (wire.opaque_tail_size != 0U || wire.opaque_override_bytes.size() != 0U) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Runtime cell mapping opaque override bytes are not valid tagged struct data",
                load_section, 0U, "WorldPartition.CellObjectMapping.PropertyOverrides", "tagged"));
        }
        RuntimeCellTaggedMapping mapping;
        mapping.package_name = wire.package_name;
        mapping.path = wire.path;
        mapping.base_class_package_name = wire.base_class_package_name;
        mapping.base_class_name = wire.base_class_name;
        mapping.native_class_package_name = wire.native_class_package_name;
        mapping.native_class_name = wire.native_class_name;
        mapping.container_id_words = wire.container_id_words;
        for (std::size_t i = 0U; i < 4U; ++i) {
            mapping.container_rotation[i] = wire.container_rotation[i];
            mapping.editor_parent_rotation[i] = wire.editor_parent_rotation[i];
        }
        for (std::size_t i = 0U; i < 3U; ++i) {
            mapping.container_translation[i] = wire.container_translation[i];
            mapping.container_scale[i] = wire.container_scale[i];
            mapping.editor_parent_translation[i] = wire.editor_parent_translation[i];
            mapping.editor_parent_scale[i] = wire.editor_parent_scale[i];
        }
        mapping.container_package = wire.container_package;
        mapping.world_package = wire.world_package;
        mapping.actor_instance_guid_words = wire.actor_instance_guid_words;
        mapping.loaded_path = wire.loaded_path;
        mapping.is_editor_only = wire.is_editor_only;
        mapping.property_overrides.reserve(wire.property_overrides.size());
        for (const RuntimeCellPropertyOverrideWire& entry : wire.property_overrides) {
            RuntimeCellTaggedOverride converted;
            converted.owner_container_id_words = entry.owner_container_id_words;
            converted.asset_path = entry.asset_path;
            converted.asset_path_text = entry.asset_path_text;
            converted.package_name = entry.package_name;
            converted.container_path = entry.container_path;
            mapping.property_overrides.push_back(std::move(converted));
        }
        if (mapping.property_overrides.empty() && wire.property_override_count != 0U) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Runtime cell mapping PropertyOverrides count has no structured entries",
                load_section, 0U, "WorldPartition.CellObjectMapping.PropertyOverrides", "tagged"));
        }
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_runtime_cell_mapping_tagged(package, mapping, load_section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        return archive.bytes(std::span<const std::uint8_t>(encoded->data(), encoded->size()));
    }
}

/** Allocation-free opaque PropertyOverrides framing (current public API). */
template <SerializationArchive Archive>
Status transfer_runtime_cell_mapping(Archive& archive, const Package& package,
                                     RuntimeCellMappingWire& wire, const char* load_section) {
    return transfer_runtime_cell_mapping_impl<Archive, false>(archive, package, wire, load_section);
}

/** Structured PropertyOverrides decode for conformance callers. */
template <SerializationArchive Archive>
Status transfer_runtime_cell_mapping_overrides(Archive& archive, const Package& package,
                                               RuntimeCellMappingWire& wire,
                                               const char* load_section) {
    return transfer_runtime_cell_mapping_impl<Archive, true>(archive, package, wire, load_section);
}

} // namespace libuasset::world_prefix_layout
