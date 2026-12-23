#include "world_partition_actor_descriptor.h"

#include <limits>

#include "binary_io.h"
#include "package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "wp-actor-descriptor";
constexpr std::uint32_t GMaxEntries = 1U << 20;
constexpr std::int32_t GNegative = -1;

/** True when a gate stream is present and at least threshold. */
bool gate_active(bool present, std::int32_t value, std::int32_t threshold) noexcept {
    return present && value >= threshold;
}

/** Reads a validated FName reference. */
Status read_name(BinaryReader& reader, const Package& package, NameRef& out) {
    Status status = reader.read_name_ref(out);
    if (!status) {
        return status;
    }
    return package.names.validate_reference(out, package.limits);
}

/** Reads a validated FName reference into a public name struct. */
Status read_name(BinaryReader& reader, const Package& package, lu_name_ref& out) {
    NameRef internal;
    Status status = read_name(reader, package, internal);
    if (!status) {
        return status;
    }
    out.index = internal.index;
    out.number = internal.number;
    return {};
}

/** Reads a validated FGuid as four words. */
Status read_guid_words(BinaryReader& reader, std::array<std::uint32_t, 4>& out) {
    Guid guid;
    Status status = reader.read_guid(guid);
    if (!status) {
        return status;
    }
    out = {guid.a, guid.b, guid.c, guid.d};
    return {};
}

/** Reads 2/3/4 doubles or floats according to the LWC gate. */
Status read_scalar_vector(BinaryReader& reader, double* out, std::size_t count, bool wide) {
    for (std::size_t index = 0U; index < count; ++index) {
        if (wide) {
            Status status = reader.read_f64(out[index]);
            if (!status) {
                return status;
            }
        } else {
            float value = 0.0F;
            Status status = reader.read_f32(value);
            if (!status) {
                return status;
            }
            out[index] = static_cast<double>(value);
        }
    }
    return {};
}

/** Reads FVector (3 scalars) with LWC gate. */
Status read_vector(BinaryReader& reader, double out[3], bool wide) {
    return read_scalar_vector(reader, out, 3U, wide);
}

/** Reads FQuat (4 scalars) with LWC gate. */
Status read_quat(BinaryReader& reader, double out[4], bool wide) {
    return read_scalar_vector(reader, out, 4U, wide);
}

/** Reads FTransform (Rotation, Translation, Scale3D). */
Status read_transform(BinaryReader& reader, lu_wp_transform& out, bool wide) {
    Status status = read_quat(reader, out.rotation, wide);
    status = status ? read_vector(reader, out.translation, wide) : status;
    status = status ? read_vector(reader, out.scale, wide) : status;
    return status;
}

/** Reads FBox (Min, Max, uint8 IsValid). */
Status read_box(BinaryReader& reader, double min_out[3], double max_out[3], bool wide) {
    Status status = read_vector(reader, min_out, wide);
    status = status ? read_vector(reader, max_out, wide) : status;
    std::uint8_t valid = 0U;
    status = status ? reader.read_u8(valid) : status;
    return status;
}

/** Reads FWorldPartitionRelativeBounds. */
Status read_relative_bounds(BinaryReader& reader, lu_wp_relative_bounds& out) {
    Status status = read_vector(reader, out.center, true);
    status = status ? read_quat(reader, out.rotation, true) : status;
    status = status ? read_vector(reader, out.extents, true) : status;
    bool valid = false;
    status = status ? reader.read_bool32(valid) : status;
    out.is_valid = valid ? 1U : 0U;
    return status;
}
/** Reads a bounded count and verifies remaining bytes for fixed entries. */
Status read_count(BinaryReader& reader, const Package& package, std::int32_t& count,
                  std::size_t entry_bytes) {
    Status status = reader.read_i32(count);
    if (!status) {
        return status;
    }
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), static_cast<std::size_t>(GMaxEntries));
    if (count < 0 || static_cast<std::uint32_t>(count) > max_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Actor descriptor array count is invalid", GSection));
    }
    const std::uint64_t needed = static_cast<std::uint64_t>(count) * entry_bytes;
    if (needed > reader.remaining()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Actor descriptor array is truncated", GSection));
    }
    return {};
}
/** Reads TArray<FName>. */
Status read_name_array(BinaryReader& reader, const Package& package, std::vector<NameRef>& out) {
    std::int32_t count = 0;
    Status status = read_count(reader, package, count, 8U);
    if (!status) {
        return status;
    }
    out.clear();
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        NameRef name;
        status = read_name(reader, package, name);
        if (!status) {
            return status;
        }
        out.push_back(name);
    }
    return {};
}
/** Reads TArray<FGuid>. */
Status read_guid_array(BinaryReader& reader, const Package& package,
                       std::vector<std::array<std::uint32_t, 4>>& out) {
    std::int32_t count = 0;
    Status status = read_count(reader, package, count, 16U);
    if (!status) {
        return status;
    }
    out.clear();
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::array<std::uint32_t, 4> words{};
        status = read_guid_words(reader, words);
        if (!status) {
            return status;
        }
        out.push_back(words);
    }
    return {};
}
/** Reads FTopLevelAssetPath (two FNames). */
Status read_top_level_path(BinaryReader& reader, const Package& package,
                           lu_wp_asset_path_ref& out) {
    Status status = read_name(reader, package, out.package_name);
    status = status ? read_name(reader, package, out.asset_name) : status;
    out.has_package_name = 1U;
    return status;
}

/** Reads FName or FTopLevelAssetPath according to the gate. */
Status read_class_path(BinaryReader& reader, const Package& package, bool top_level,
                       lu_wp_asset_path_ref& out) {
    if (top_level) {
        return read_top_level_path(reader, package, out);
    }
    Status status = read_name(reader, package, out.asset_name);
    out.has_package_name = 0U;
    return status;
}

/** Reads the current direct FSoftObjectPath form (FName+FName+FUtf8String). */
Status read_soft_path(BinaryReader& reader, const Package& package, lu_wp_soft_path_ref& out,
                      std::string& subpath) {
    Status status = read_name(reader, package, out.package_name);
    status = status ? read_name(reader, package, out.asset_name) : status;
    if (!status) {
        return status;
    }
    ValueResult<FUtf8String> utf8 = reader.read_utf8_string(package.limits);
    if (!utf8) {
        return std::unexpected(utf8.error());
    }
    out.present = 1U;
    out.has_package_name = 1U;
    out.has_asset_name = 1U;
    subpath = utf8->bytes;
    return {};
}

/** Reads a delta bool32, or directly when the delta gate is inactive. */
Status read_delta_bool(BinaryReader& reader, bool delta_gate, std::uint8_t& has,
                       std::uint8_t& value) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            value = 0U;
            return {};
        }
    }
    bool decoded = false;
    Status status = reader.read_bool32(decoded);
    if (!status) {
        return status;
    }
    has = 1U;
    value = decoded ? 1U : 0U;
    return {};
}

/** Reads a delta FName or direct FName. */
Status read_delta_name(BinaryReader& reader, const Package& package, bool delta_gate,
                       std::uint8_t& has, NameRef& out) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            return {};
        }
    }
    Status status = read_name(reader, package, out);
    if (!status) {
        return status;
    }
    has = 1U;
    return {};
}

/** Reads a delta FName or direct FName into a public name struct. */
Status read_delta_name(BinaryReader& reader, const Package& package, bool delta_gate,
                       std::uint8_t& has, lu_name_ref& out) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            return {};
        }
    }
    Status status = read_name(reader, package, out);
    if (!status) {
        return status;
    }
    has = 1U;
    return {};
}

/** Reads a delta FGuid or direct FGuid. */
Status read_delta_guid(BinaryReader& reader, bool delta_gate, std::uint8_t& has,
                       std::array<std::uint32_t, 4>& out) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            return {};
        }
    }
    Status status = read_guid_words(reader, out);
    if (!status) {
        return status;
    }
    has = 1U;
    return {};
}

/** Reads a delta array of FNames. */
Status read_delta_name_array(BinaryReader& reader, const Package& package, bool delta_gate,
                             std::uint8_t& has, std::vector<NameRef>& out) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            return {};
        }
    }
    Status status = read_name_array(reader, package, out);
    if (!status) {
        return status;
    }
    has = 1U;
    return {};
}

/** Reads a delta FSoftObjectPath or FName. */
Status read_delta_path_or_name(BinaryReader& reader, const Package& package, bool delta_gate,
                               bool soft_path_support, std::uint8_t& has_soft,
                               lu_wp_soft_path_ref& soft, lu_name_ref& name, std::uint8_t& has_name,
                               std::string& subpath) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has_soft = 0U;
            has_name = 0U;
            return {};
        }
    }
    if (soft_path_support) {
        Status status = read_soft_path(reader, package, soft, subpath);
        if (!status) {
            return status;
        }
        has_soft = 1U;
        return {};
    }
    Status status = read_name(reader, package, name);
    if (!status) {
        return status;
    }
    has_name = 1U;
    return {};
}

/** Reads a delta FSoftObjectPath only. */
Status read_delta_soft_path(BinaryReader& reader, const Package& package, bool delta_gate,
                            std::uint8_t& has, lu_wp_soft_path_ref& out, std::string& subpath) {
    if (delta_gate) {
        std::uint8_t present = 0U;
        Status status = reader.read_u8(present);
        if (!status) {
            return status;
        }
        if (present == 0U) {
            has = 0U;
            return {};
        }
    }
    Status status = read_soft_path(reader, package, out, subpath);
    if (!status) {
        return status;
    }
    has = 1U;
    return {};
}

} // namespace

ValueResult<WpActorDescriptorState>
decode_wp_actor_descriptor(const Package& package, std::span<const std::uint8_t> data,
                           const lu_world_partition_versions& versions) {
    const std::int32_t fmb = versions.has_fortnite_main ? versions.fortnite_main : GNegative;
    const std::int32_t season = versions.has_fortnite_season ? versions.fortnite_season : GNegative;
    const std::int32_t release = versions.has_ue5_release ? versions.ue5_release : GNegative;
    const std::int32_t ue5main = versions.has_ue5_main ? versions.ue5_main : GNegative;
    const bool has_fmb = versions.has_fortnite_main != 0U;
    const bool has_season = versions.has_fortnite_season != 0U;
    const bool has_release = versions.has_ue5_release != 0U;
    const bool has_ue5main = versions.has_ue5_main != 0U;
    const bool delta = gate_active(has_fmb, fmb, 88);
    const bool lwc = gate_active(has_release, release, 28);
    const bool top_level_class = gate_active(has_ue5main, ue5main, GUe5MainActorAndClassPathsGate);
    const bool soft_path_support = gate_active(has_fmb, fmb, 99);

    BinaryReader reader(data, package.byte_swapped);
    WpActorDescriptorState state;
    lu_wp_actor_descriptor_info& info = state.info;
    info.struct_size = sizeof(info);
    Status status;

    // 1. bIsDefaultActorDesc
    if (gate_active(has_fmb, fmb, 88)) {
        bool value = false;
        status = reader.read_bool32(value);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_default_actor_desc = 1U;
        info.is_default_actor_desc = value ? 1U : 0U;
    }
    const bool default_desc = info.has_default_actor_desc != 0U && info.is_default_actor_desc != 0U;
    // 2-3. BaseClass / NativeClass
    if (gate_active(has_season, season, 5)) {
        status = read_class_path(reader, package, top_level_class, info.base_class);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_base_class = 1U;
        info.base_class_is_top_level_asset_path = top_level_class ? 1U : 0U;
        status = read_class_path(reader, package, top_level_class, info.native_class);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_native_class = 1U;
        info.native_class_is_top_level_asset_path = top_level_class ? 1U : 0U;
    }
    // 4. Guid (with discarded pre-transient Guid)
    if (!gate_active(has_fmb, fmb, 100)) {
        std::array<std::uint32_t, 4> discarded{};
        status = read_guid_words(reader, discarded);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_discarded_guid = 1U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            info.discarded_guid_words[index] = discarded[index];
        }
    }
    {
        std::array<std::uint32_t, 4> guid{};
        status = read_guid_words(reader, guid);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_guid = 1U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            info.guid_words[index] = guid[index];
        }
    }
    // 5. ActorTransformRelative / ActorTransform
    if (gate_active(has_season, season, 11)) {
        status = read_transform(reader, info.transform, lwc);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_transform = 1U;
        info.transform_is_relative = gate_active(has_fmb, fmb, 177) ? 1U : 0U;
    }
    // 6. Bounds
    if (!lwc) {
        info.bounds_form = LU_WP_BOUNDS_VECTOR3F_LOCATION_EXTENT;
        status = read_scalar_vector(reader, info.bounds_runtime_location, 3U, false);
        status =
            status ? read_scalar_vector(reader, info.bounds_runtime_extent, 3U, false) : status;
        if (!status) {
            return std::unexpected(status.error());
        }
    } else if (!default_desc) {
        if (gate_active(has_fmb, fmb, 177) && gate_active(has_fmb, fmb, 156)) {
            info.bounds_form = LU_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR;
            status = read_relative_bounds(reader, info.bounds_runtime_relative);
            status = status ? read_relative_bounds(reader, info.bounds_editor_relative) : status;
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (gate_active(has_fmb, fmb, 156)) {
            info.bounds_form = LU_WP_BOUNDS_FBOX_RUNTIME_EDITOR;
            status =
                read_box(reader, info.bounds_runtime_location, info.bounds_runtime_extent, true);
            status = status ? read_box(reader, info.bounds_editor_min, info.bounds_editor_max, true)
                            : status;
            if (!status) {
                return std::unexpected(status.error());
            }
        } else if (gate_active(has_fmb, fmb, 96)) {
            info.bounds_form = LU_WP_BOUNDS_VALIDITY_PLUS_VECTORS;
            bool valid = false;
            status = reader.read_bool32(valid);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_editor_bounds_valid_flag = 1U;
            info.editor_bounds_valid = valid ? 1U : 0U;
            status = read_vector(reader, info.bounds_runtime_location, true);
            status = status ? read_vector(reader, info.bounds_runtime_extent, true) : status;
            if (!status) {
                return std::unexpected(status.error());
            }
        } else {
            info.bounds_form = LU_WP_BOUNDS_FBOX_RUNTIME_EDITOR;
            status =
                read_box(reader, info.bounds_runtime_location, info.bounds_runtime_extent, true);
            status = status ? read_box(reader, info.bounds_editor_min, info.bounds_editor_max, true)
                            : status;
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }
    // 7. bIsSpatiallyLoaded
    if (gate_active(has_release, release, 18)) {
        status = read_delta_bool(reader, delta, info.has_spatially_loaded, info.spatially_loaded);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.spatially_loaded_is_enum = 0U;
    } else {
        std::uint8_t raw = 0U;
        status = reader.read_u8(raw);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_spatially_loaded = 1U;
        info.spatially_loaded_is_enum = 1U;
        info.spatially_loaded_enum_raw = raw;
        info.spatially_loaded = raw != 0U ? 1U : 0U;
    }
    // 8. RuntimeGrid, editor/runtime-only, discarded fields
    status = read_delta_name(reader, package, delta, info.has_runtime_grid, info.runtime_grid);
    if (!status) {
        return std::unexpected(status.error());
    }
    status =
        read_delta_bool(reader, delta, info.has_actor_is_editor_only, info.actor_is_editor_only);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (gate_active(has_fmb, fmb, 78)) {
        status = read_delta_bool(reader, delta, info.has_actor_is_runtime_only,
                                 info.actor_is_runtime_only);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (!gate_active(has_ue5main, ue5main, GUe5MainRemoveBoundsRelevantGate)) {
        bool bounds_relevant = false;
        status = reader.read_bool32(bounds_relevant);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_discarded_level_bounds_relevant = 1U;
        info.discarded_level_bounds_relevant = bounds_relevant ? 1U : 0U;
    }
    if (!gate_active(has_ue5main, ue5main, GUe5MainDataLayersGate)) {
        status = read_name_array(reader, package, state.deprecated_layers);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.deprecated_layer_count = static_cast<std::uint32_t>(state.deprecated_layers.size());
    }
    // 9. References, EditorOnlyReferences, delta Tags
    status = read_guid_array(reader, package, state.references);
    if (!status) {
        return std::unexpected(status.error());
    }
    info.reference_count = static_cast<std::uint32_t>(state.references.size());
    if (gate_active(has_fmb, fmb, 98)) {
        status = read_guid_array(reader, package, state.editor_only_references);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.editor_only_reference_count =
            static_cast<std::uint32_t>(state.editor_only_references.size());
    }
    if (gate_active(has_season, season, 6)) {
        std::uint8_t has_tags = 0U;
        status = read_delta_name_array(reader, package, delta, has_tags, state.tags);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.tag_count = static_cast<std::uint32_t>(state.tags.size());
    }
    // 10. ActorPackage/ActorPath before ArchivePersistent gate
    if (!gate_active(has_ue5main, ue5main, GUe5MainArchivePersistentGate)) {
        status = read_name(reader, package, info.actor_package);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.has_actor_package = 1U;
        if (top_level_class) {
            status =
                read_soft_path(reader, package, info.actor_path_soft, state.soft_path_subpaths[0]);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_actor_path = 1U;
            info.actor_path_is_soft_path = 1U;
        } else {
            status = read_name(reader, package, info.actor_path_name);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_actor_path = 1U;
            info.actor_path_is_soft_path = 0U;
        }
    }
    // 11. DataLayers / bIsUsingDataLayerAsset
    if (gate_active(has_ue5main, ue5main, GUe5MainDataLayersGate)) {
        std::uint8_t has_layers = 0U;
        status = read_delta_name_array(reader, package, delta, has_layers, state.data_layers);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.data_layer_count = static_cast<std::uint32_t>(state.data_layers.size());
    }
    if (gate_active(has_season, season, 3)) {
        status = read_delta_bool(reader, delta, info.has_uses_data_layer_asset,
                                 info.uses_data_layer_asset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    // 12. ActorLabel
    if (gate_active(has_ue5main, ue5main, GUe5MainActorLabelGate)) {
        status = read_delta_name(reader, package, delta, info.has_actor_label, info.actor_label);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    // 13. HLOD
    if (gate_active(has_ue5main, ue5main, GUe5MainHlodInfoGate) ||
        gate_active(has_release, release, 2)) {
        status = read_delta_bool(reader, delta, info.has_hlod_relevant, info.hlod_relevant);
        if (!status) {
            return std::unexpected(status.error());
        }
        std::uint8_t has_name = 0U;
        std::uint8_t has_soft = info.has_hlod_layer;
        status = read_delta_path_or_name(reader, package, delta, soft_path_support, has_soft,
                                         info.hlod_layer_soft, info.hlod_layer_name, has_name,
                                         state.soft_path_subpaths[1]);
        if (!status) {
            return std::unexpected(status.error());
        }
        const bool soft = has_soft != 0U;
        const bool present = soft || has_name != 0U;
        info.has_hlod_layer = present ? 1U : 0U;
        info.hlod_layer_is_soft_path = soft ? 1U : 0U;
    }
    // 14. Non-default descriptor fields
    if (!default_desc) {
        if (gate_active(has_release, release, 6)) {
            status = read_name(reader, package, info.folder_path);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_folder_path = 1U;
        }
        if (gate_active(has_release, release, 17)) {
            std::array<std::uint32_t, 4> parent{};
            status = read_guid_words(reader, parent);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_parent_actor = 1U;
            for (std::size_t index = 0U; index < 4U; ++index) {
                info.parent_actor_words[index] = parent[index];
            }
        }
        if (gate_active(has_fmb, fmb, 271)) {
            bool abs_loc = false;
            bool abs_rot = false;
            bool abs_scale = false;
            status = reader.read_bool32(abs_loc);
            status = status ? reader.read_bool32(abs_rot) : status;
            status = status ? reader.read_bool32(abs_scale) : status;
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_absolute_flags = 1U;
            info.absolute_location = abs_loc ? 1U : 0U;
            info.absolute_rotation = abs_rot ? 1U : 0U;
            info.absolute_scale = abs_scale ? 1U : 0U;
        }
        if (gate_active(has_release, release, 21)) {
            std::array<std::uint32_t, 4> folder_guid{};
            status = read_guid_words(reader, folder_guid);
            if (!status) {
                return std::unexpected(status.error());
            }
            info.has_folder_guid = 1U;
            for (std::size_t index = 0U; index < 4U; ++index) {
                info.folder_guid_words[index] = folder_guid[index];
            }
        }
        if (gate_active(has_season, season, 7)) {
            info.stopped_at = LU_WP_STOP_PROPERTY_PAIRS_MAP;
            info.consumed_offset = reader.position();
            info.opaque_tail_offset = reader.position();
            info.opaque_tail_size = reader.remaining();
            state.tail_reason =
                "FPropertyPairsMap (Properties) layout is not specified in the format documents";
            state.opaque_tail.assign(data.begin() + static_cast<std::ptrdiff_t>(reader.position()),
                                     data.end());
            return state;
        }
    }
    // 15. ContentBundleGuid
    if (gate_active(has_fmb, fmb, 77)) {
        std::array<std::uint32_t, 4> content_guid{};
        status = read_delta_guid(reader, delta, info.has_content_bundle_guid, content_guid);
        if (!status) {
            return std::unexpected(status.error());
        }
        for (std::size_t index = 0U; index < 4U; ++index) {
            info.content_bundle_guid_words[index] = content_guid[index];
        }
    } else {
        info.content_bundle_guid_derived = 1U;
    }
    // 16. MainWorldOnly / SceneOutliner / ExternalDataLayerAsset
    if (gate_active(has_fmb, fmb, 101)) {
        status = read_delta_bool(reader, delta, info.has_main_world_only, info.main_world_only);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (gate_active(has_release, release, 46)) {
        status = read_delta_bool(reader, delta, info.has_listed_in_scene_outliner,
                                 info.listed_in_scene_outliner);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (gate_active(has_release, release, 48)) {
        status = read_delta_soft_path(reader, package, delta, info.has_external_data_layer_asset,
                                      info.external_data_layer_asset, state.soft_path_subpaths[2]);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    // 17. Component descriptor init data + opaque payload tail
    if (gate_active(has_fmb, fmb, 222)) {
        std::int32_t component_count = 0;
        status = read_count(reader, package, component_count, 24U);
        if (!status) {
            return std::unexpected(status.error());
        }
        info.component_init_count = static_cast<std::uint32_t>(component_count);
        state.components.reserve(static_cast<std::size_t>(component_count));
        for (std::int32_t index = 0; index < component_count; ++index) {
            WpComponentInit entry;
            lu_wp_asset_path_ref type_path;
            status = read_top_level_path(reader, package, type_path);
            if (!status) {
                return std::unexpected(status.error());
            }
            entry.type_package = {type_path.package_name.index, type_path.package_name.number};
            entry.type_asset = {type_path.asset_name.index, type_path.asset_name.number};
            status = read_name(reader, package, entry.name);
            if (!status) {
                return std::unexpected(status.error());
            }
            state.components.push_back(entry);
        }
        if (component_count > 0) {
            info.has_component_payload_tail = 1U;
            info.stopped_at = LU_WP_STOP_COMPONENT_PAYLOADS;
            info.consumed_offset = reader.position();
            info.opaque_tail_offset = reader.position();
            info.opaque_tail_size = reader.remaining();
            state.tail_reason =
                "Per-component descriptor payloads have no specified per-entry length framing";
            state.opaque_tail.assign(data.begin() + static_cast<std::ptrdiff_t>(reader.position()),
                                     data.end());
            return state;
        }
    }

    info.consumed_offset = reader.position();
    if (reader.remaining() != 0U) {
        info.stopped_at = LU_WP_STOP_UNKNOWN_TAIL;
        info.opaque_tail_offset = reader.position();
        info.opaque_tail_size = reader.remaining();
        state.tail_reason = "Unrecognized trailing bytes after documented descriptor fields";
        state.opaque_tail.assign(data.begin() + static_cast<std::ptrdiff_t>(reader.position()),
                                 data.end());
    }
    return state;
}

} // namespace libuasset
