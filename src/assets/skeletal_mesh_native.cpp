// SPDX-License-Identifier: MPL-2.0

#include "assets/skeletal_mesh_native.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace libuasset {
namespace {

constexpr const char* GSection = "skeletal-mesh";

std::unexpected<Error> malformed(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, section));
}

std::unexpected<Error> invalid(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
}

std::unexpected<Error> unsupported(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::unsupported_operation, message, section));
}

ValueResult<bool> read_bool32(BinaryReader& reader, const char* message, const char* section) {
    bool value = false;
    if (!reader.read_bool32(value)) {
        return malformed(message, section);
    }
    return value;
}

ValueResult<std::int32_t> read_count32(BinaryReader& reader, const ParseLimits& limits,
                                       const char* message, const char* section) {
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return malformed(message, section);
    }
    if (count < 0 || static_cast<std::size_t>(count) > effective_max_entries(limits)) {
        return malformed("Array count is negative or exceeds configured limit", section);
    }
    return count;
}

ValueResult<NameRef> read_name_ref(BinaryReader& reader, const char* message, const char* section) {
    NameRef name;
    if (!reader.read_name_ref(name)) {
        return malformed(message, section);
    }
    return name;
}

/** Decodes one FMorphTargetDelta at bytes start and reports consumption. */
ValueResult<MorphTargetDelta> decode_delta_at(bool swapped, std::span<const std::uint8_t> bytes,
                                              const MeshNativeGates& gates, const char* section,
                                              std::size_t& out_consumed);

} // namespace

ValueResult<ReferenceSkeleton>
decode_reference_skeleton(bool swapped, std::span<const std::uint8_t> bytes,
                          const MeshNativeGates& gates, bool exporting_bone_names,
                          const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    ReferenceSkeleton skeleton;
    ValueResult<std::int32_t> bone_count =
        read_count32(reader, limits, "FReferenceSkeleton bone count is truncated", section);
    if (!bone_count) {
        return std::unexpected(bone_count.error());
    }
    skeleton.raw_ref_bone_info.reserve(static_cast<std::size_t>(*bone_count));
    for (std::int32_t index = 0; index < *bone_count; ++index) {
        SkeletalMeshBoneInfo info;
        ValueResult<NameRef> name =
            read_name_ref(reader, "FMeshBoneInfo Name is truncated", section);
        if (!name || !reader.read_i32(info.parent_index)) {
            return malformed("FMeshBoneInfo is truncated", section);
        }
        info.name = *name;
        if (gates.ue4_store_bone_export_names && exporting_bone_names &&
            !gates.cooking_or_filtered) {
            ValueResult<FString> export_name = reader.read_fstring(limits);
            if (!export_name) {
                return malformed("FMeshBoneInfo ExportName is truncated", section);
            }
            info.has_export_name = true;
            info.export_name = *export_name;
        }
        skeleton.raw_ref_bone_info.push_back(std::move(info));
    }
    ValueResult<std::int32_t> pose_count =
        read_count32(reader, limits, "FReferenceSkeleton pose count is truncated", section);
    if (!pose_count) {
        return std::unexpected(pose_count.error());
    }
    skeleton.raw_ref_bone_pose.resize(static_cast<std::size_t>(*pose_count));
    for (MeshTransform& pose : skeleton.raw_ref_bone_pose) {
        const Status status = read_mesh_transform(reader, pose, gates.lwc);
        if (!status) {
            return malformed("FReferenceSkeleton pose FTransform is truncated", section);
        }
    }
    if (gates.ue4_reference_skeleton_refactor) {
        skeleton.has_name_to_index_map = true;
        ValueResult<std::int32_t> map_count = read_count32(
            reader, limits, "FReferenceSkeleton name-to-index map count is truncated", section);
        if (!map_count) {
            return std::unexpected(map_count.error());
        }
        skeleton.raw_name_to_index_map.reserve(static_cast<std::size_t>(*map_count));
        for (std::int32_t index = 0; index < *map_count; ++index) {
            ValueResult<NameRef> name =
                read_name_ref(reader, "FReferenceSkeleton map key is truncated", section);
            std::int32_t value = 0;
            if (!name || !reader.read_i32(value)) {
                return malformed("FReferenceSkeleton name-to-index entry is truncated", section);
            }
            skeleton.raw_name_to_index_map.emplace_back(*name, value);
        }
    }
    skeleton.consumed = static_cast<std::size_t>(reader.position());
    return skeleton;
}

ValueResult<std::vector<std::uint8_t>>
encode_reference_skeleton(bool swapped, const ReferenceSkeleton& skeleton,
                          const MeshNativeGates& gates, bool exporting_bone_names,
                          const ParseLimits& limits, const char* section) {
    if (skeleton.raw_ref_bone_info.size() > effective_max_entries(limits) ||
        skeleton.raw_ref_bone_pose.size() > effective_max_entries(limits) ||
        skeleton.raw_name_to_index_map.size() > effective_max_entries(limits)) {
        return invalid("FReferenceSkeleton array count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(skeleton.raw_ref_bone_info.size()));
    for (const SkeletalMeshBoneInfo& info : skeleton.raw_ref_bone_info) {
        writer.write_name_ref(info.name);
        writer.write_i32(info.parent_index);
        if (gates.ue4_store_bone_export_names && exporting_bone_names &&
            !gates.cooking_or_filtered) {
            const Status status =
                writer.write_fstring(info.has_export_name ? info.export_name : FString::empty());
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }
    writer.write_i32(static_cast<std::int32_t>(skeleton.raw_ref_bone_pose.size()));
    for (const MeshTransform& pose : skeleton.raw_ref_bone_pose) {
        write_mesh_transform(writer, pose, gates.lwc);
    }
    if (gates.ue4_reference_skeleton_refactor) {
        writer.write_i32(static_cast<std::int32_t>(skeleton.raw_name_to_index_map.size()));
        for (const std::pair<NameRef, std::int32_t>& entry : skeleton.raw_name_to_index_map) {
            writer.write_name_ref(entry.first);
            writer.write_i32(entry.second);
        }
    }
    return writer.take_bytes();
}

ValueResult<ReferencePoseEntry>
decode_reference_pose(bool swapped, std::span<const std::uint8_t> bytes,
                      const MeshNativeGates& gates, bool has_editor_source_tail,
                      const ParseLimits& limits, const char* section) {
    (void)gates;
    (void)has_editor_source_tail;
    BinaryReader reader(bytes, swapped);
    ReferencePoseEntry entry;
    ValueResult<NameRef> name =
        read_name_ref(reader, "ReferencePose PoseName is truncated", section);
    if (!name) {
        return std::unexpected(name.error());
    }
    entry.pose_name = *name;
    ValueResult<std::int32_t> pose_count =
        read_count32(reader, limits, "ReferencePose transform count is truncated", section);
    if (!pose_count) {
        return std::unexpected(pose_count.error());
    }
    entry.reference_pose.resize(static_cast<std::size_t>(*pose_count));
    for (MeshTransform& pose : entry.reference_pose) {
        const Status status = read_mesh_transform(reader, pose, gates.lwc);
        if (!status) {
            return malformed("ReferencePose FTransform is truncated", section);
        }
    }
    entry.consumed = static_cast<std::size_t>(reader.position());
    return entry;
}

ValueResult<std::vector<std::uint8_t>>
encode_reference_pose(bool swapped, const ReferencePoseEntry& entry, const MeshNativeGates& gates,
                      bool has_editor_source_tail, std::span<const std::uint8_t> editor_source_tail,
                      const ParseLimits& limits, const char* section) {
    if (entry.reference_pose.size() > effective_max_entries(limits)) {
        return invalid("ReferencePose transform count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    writer.write_name_ref(entry.pose_name);
    writer.write_i32(static_cast<std::int32_t>(entry.reference_pose.size()));
    for (const MeshTransform& pose : entry.reference_pose) {
        write_mesh_transform(writer, pose, gates.lwc);
    }
    if (has_editor_source_tail) {
        const std::span<const std::uint8_t> tail =
            editor_source_tail.empty()
                ? std::span<const std::uint8_t>(entry.editor_source_tail.data(),
                                                entry.editor_source_tail.size())
                : editor_source_tail;
        if (!tail.empty()) {
            writer.write_bytes(tail);
        }
    }
    return writer.take_bytes();
}

ValueResult<SkeletonNativeDecode>
decode_skeleton_native(bool swapped, std::span<const std::uint8_t> bytes,
                       const MeshNativeGates& gates, bool has_editor_source_tail,
                       bool has_smart_name_payload, const ParseLimits& limits,
                       const char* section) {
    BinaryReader reader(bytes, swapped);
    SkeletonNativeDecode result;
    if (gates.ue4_reference_skeleton_refactor) {
        const std::uint64_t offset = reader.position();
        if (offset > bytes.size()) {
            return malformed("USkeleton reference skeleton offset is out of bounds", section);
        }
        ValueResult<ReferenceSkeleton> skeleton = decode_reference_skeleton(
            swapped, bytes.subspan(static_cast<std::size_t>(offset)), gates, true, limits, section);
        if (!skeleton) {
            return std::unexpected(skeleton.error());
        }
        result.has_reference_skeleton = true;
        const std::uint64_t next = offset + skeleton->consumed;
        if (!reader.seek(next)) {
            return malformed("USkeleton reference skeleton consumed out of bounds", section);
        }
        result.reference_skeleton = std::move(*skeleton);
    }
    if (gates.ue4_fix_animation_base_pose) {
        result.has_retarget_source_count = true;
        ValueResult<std::int32_t> count =
            read_count32(reader, limits, "USkeleton retarget source count is truncated", section);
        if (!count) {
            return std::unexpected(count.error());
        }
        result.retarget_source_poses.reserve(static_cast<std::size_t>(*count));
        for (std::int32_t index = 0; index < *count; ++index) {
            const std::uint64_t offset = reader.position();
            if (offset > bytes.size()) {
                return malformed("USkeleton retarget source pose offset out of bounds", section);
            }
            ValueResult<ReferencePoseEntry> pose =
                decode_reference_pose(swapped, bytes.subspan(static_cast<std::size_t>(offset)),
                                      gates, has_editor_source_tail, limits, section);
            if (!pose) {
                return std::unexpected(pose.error());
            }
            const std::uint64_t source_offset = offset + pose->consumed;
            if (source_offset > bytes.size()) {
                return malformed("USkeleton retarget pose consumed out of bounds", section);
            }
            if (has_editor_source_tail) {
                const std::uint64_t tail_size =
                    static_cast<std::uint64_t>(bytes.size()) - source_offset;
                pose->editor_source_tail.assign(
                    bytes.begin() + static_cast<std::ptrdiff_t>(source_offset), bytes.end());
                (void)tail_size;
                const std::uint64_t next = static_cast<std::uint64_t>(bytes.size());
                if (!reader.seek(next)) {
                    return malformed("USkeleton retarget tail out of bounds", section);
                }
            } else {
                if (!reader.seek(source_offset)) {
                    return malformed("USkeleton retarget pose seek out of bounds", section);
                }
            }
            result.retarget_source_poses.push_back(std::move(*pose));
            if (has_editor_source_tail) {
                break;
            }
        }
    } else {
        result.has_legacy_retarget_poses_without_count = true;
        while (reader.remaining() > 0U) {
            const std::uint64_t offset = reader.position();
            if (offset > bytes.size()) {
                return malformed("USkeleton legacy retarget pose offset out of bounds", section);
            }
            ValueResult<ReferencePoseEntry> pose =
                decode_reference_pose(swapped, bytes.subspan(static_cast<std::size_t>(offset)),
                                      gates, has_editor_source_tail, limits, section);
            if (!pose) {
                return std::unexpected(pose.error());
            }
            const std::uint64_t next = offset + pose->consumed;
            if (!reader.seek(next)) {
                return malformed("USkeleton legacy retarget pose seek out of bounds", section);
            }
            result.retarget_source_poses.push_back(std::move(*pose));
        }
    }
    if (gates.ue4_skeleton_guid) {
        if (!reader.read_guid(result.guid)) {
            return malformed("USkeleton Guid is truncated", section);
        }
        result.has_guid = true;
    }
    if (gates.ue4_skeleton_add_smartnames && !gates.ue5release_removed_smart_name_payload) {
        if (!has_smart_name_payload) {
            return unsupported("USkeleton legacy SmartName payload layout is not specified",
                               section);
        }
        result.has_smart_name_payload = true;
        result.smart_name_payload_offset = reader.position();
    }
    if (gates.anim_store_marker_names) {
        result.has_strip_flags = true;
        const Status strip_status = read_mesh_strip_flags(reader, result.strip);
        if (!strip_status) {
            return malformed("USkeleton marker strip flags are truncated", section);
        }
        if (!result.strip.editor_only) {
            ValueResult<std::int32_t> count =
                read_count32(reader, limits, "USkeleton marker name count is truncated", section);
            if (!count) {
                return std::unexpected(count.error());
            }
            result.has_marker_names = true;
            result.marker_names.reserve(static_cast<std::size_t>(*count));
            for (std::int32_t index = 0; index < *count; ++index) {
                ValueResult<NameRef> name =
                    read_name_ref(reader, "USkeleton marker name is truncated", section);
                if (!name) {
                    return std::unexpected(name.error());
                }
                result.marker_names.push_back(*name);
            }
        }
    }
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size =
        result.opaque_tail_offset <= bytes.size()
            ? static_cast<std::uint64_t>(bytes.size()) - result.opaque_tail_offset
            : 0U;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_skeleton_native(
    bool swapped, const SkeletonNativeDecode& skeleton, const MeshNativeGates& gates,
    bool has_editor_source_tail, std::span<const std::uint8_t> smart_name_payload,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits, const char* section) {
    BinaryWriter writer(swapped);
    if (gates.ue4_reference_skeleton_refactor) {
        if (!skeleton.has_reference_skeleton) {
            return invalid("USkeleton reference skeleton is required by gate", section);
        }
        ValueResult<std::vector<std::uint8_t>> encoded = encode_reference_skeleton(
            swapped, skeleton.reference_skeleton, gates, true, limits, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    if (gates.ue4_fix_animation_base_pose) {
        if (skeleton.retarget_source_poses.size() > effective_max_entries(limits)) {
            return invalid("USkeleton retarget source count exceeds configured limit", section);
        }
        writer.write_i32(static_cast<std::int32_t>(skeleton.retarget_source_poses.size()));
        for (const ReferencePoseEntry& pose : skeleton.retarget_source_poses) {
            ValueResult<std::vector<std::uint8_t>> encoded = encode_reference_pose(
                swapped, pose, gates, has_editor_source_tail, {}, limits, section);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            writer.write_bytes(*encoded);
        }
    } else {
        for (const ReferencePoseEntry& pose : skeleton.retarget_source_poses) {
            ValueResult<std::vector<std::uint8_t>> encoded = encode_reference_pose(
                swapped, pose, gates, has_editor_source_tail, {}, limits, section);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            writer.write_bytes(*encoded);
        }
    }
    if (gates.ue4_skeleton_guid) {
        if (!skeleton.has_guid) {
            return invalid("USkeleton Guid is required by gate", section);
        }
        writer.write_guid(skeleton.guid);
    }
    if (gates.ue4_skeleton_add_smartnames && !gates.ue5release_removed_smart_name_payload) {
        if (smart_name_payload.empty() && !skeleton.has_smart_name_payload) {
            return invalid("USkeleton SmartName payload is required by gate", section);
        }
        if (!smart_name_payload.empty()) {
            writer.write_bytes(smart_name_payload);
        }
    }
    if (gates.anim_store_marker_names) {
        write_mesh_strip_flags(writer, skeleton.strip.global_flags, skeleton.strip.class_flags);
        const bool editor_only = (skeleton.strip.global_flags & 0x01U) != 0U;
        if (!editor_only) {
            if (skeleton.marker_names.size() > effective_max_entries(limits)) {
                return invalid("USkeleton marker name count exceeds configured limit", section);
            }
            writer.write_i32(static_cast<std::int32_t>(skeleton.marker_names.size()));
            for (const NameRef& name : skeleton.marker_names) {
                writer.write_name_ref(name);
            }
        }
    }
    if (!opaque_tail.empty()) {
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}

ValueResult<SkinWeightProfileEntry>
decode_skin_weight_profile_entry(bool swapped, std::span<const std::uint8_t> bytes,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 bool legacy_use_byte_indices, bool legacy_use_byte_weights,
                                 const ParseLimits& limits, const char* section) {
    (void)gates;
    BinaryReader reader(bytes, swapped);
    SkinWeightProfileEntry entry;
    (void)max_influences;
    (void)legacy_use_byte_weights;
    if (!gates.anim_unlimited_bone_influences && !legacy_use_byte_indices) {
        return unsupported("Legacy 1-byte skin-weight bone-id expansion is not specified", section);
    }
    const bool wide_bones = gates.anim_unlimited_bone_influences;
    const bool wide_weights = gates.ue5main_increased_skin_weight_precision;
    ValueResult<std::int32_t> bone_count =
        read_count32(reader, limits, "SkinWeight profile BoneIDs count is truncated", section);
    if (!bone_count) {
        return std::unexpected(bone_count.error());
    }
    entry.has_bone_ids = true;
    entry.bone_ids.resize(static_cast<std::size_t>(*bone_count));
    for (std::uint16_t& bone_id : entry.bone_ids) {
        if (wide_bones) {
            if (!reader.read_u16(bone_id)) {
                return malformed("SkinWeight profile BoneIDs element is truncated", section);
            }
        } else {
            std::uint8_t narrow = 0U;
            if (!reader.read_u8(narrow)) {
                return malformed("Legacy SkinWeight profile BoneIDs element is truncated", section);
            }
            bone_id = narrow;
        }
    }
    ValueResult<std::int32_t> weight_count =
        read_count32(reader, limits, "SkinWeight profile BoneWeights count is truncated", section);
    if (!weight_count) {
        return std::unexpected(weight_count.error());
    }
    entry.bone_weights.resize(static_cast<std::size_t>(*weight_count));
    for (std::uint16_t& weight : entry.bone_weights) {
        if (wide_weights) {
            if (!reader.read_u16(weight)) {
                return malformed("SkinWeight profile BoneWeights element is truncated", section);
            }
        } else {
            std::uint8_t narrow = 0U;
            if (!reader.read_u8(narrow)) {
                return malformed("Legacy SkinWeight profile BoneWeights element is truncated",
                                 section);
            }
            weight = narrow;
        }
    }
    if (!reader.read_u32(entry.num_weights_per_vertex)) {
        return malformed("SkinWeight profile NumWeightsPerVertex is truncated", section);
    }
    ValueResult<std::int32_t> offset_count =
        read_count32(reader, limits,
                     "SkinWeight profile VertexIndexToInfluenceOffset count is truncated", section);
    if (!offset_count) {
        return std::unexpected(offset_count.error());
    }
    entry.has_vertex_index_to_influence_offset = true;
    entry.vertex_index_to_influence_offset.resize(static_cast<std::size_t>(*offset_count));
    for (std::uint32_t& offset : entry.vertex_index_to_influence_offset) {
        if (!reader.read_u32(offset)) {
            return malformed("SkinWeight profile VertexIndexToInfluenceOffset is truncated",
                             section);
        }
    }
    (void)legacy_use_byte_indices;
    entry.consumed = static_cast<std::size_t>(reader.position());
    return entry;
}

ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profile_entry(bool swapped, const SkinWeightProfileEntry& entry,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 const ParseLimits& limits, const char* section) {
    (void)max_influences;
    if (!entry.has_bone_ids || entry.bone_ids.size() > effective_max_entries(limits) ||
        entry.bone_weights.size() > effective_max_entries(limits) ||
        entry.vertex_index_to_influence_offset.size() > effective_max_entries(limits)) {
        return invalid("Skin-weight profile arrays exceed configured limit", section);
    }
    const bool wide_bones = gates.anim_unlimited_bone_influences;
    const bool wide_weights = gates.ue5main_increased_skin_weight_precision;
    for (const std::uint16_t bone_id : entry.bone_ids) {
        if (!wide_bones && bone_id > 255U) {
            return invalid("Legacy skin-weight bone id exceeds 1-byte width", section);
        }
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(entry.bone_ids.size()));
    for (const std::uint16_t bone_id : entry.bone_ids) {
        if (wide_bones) {
            writer.write_u16(bone_id);
        } else {
            writer.write_u8(static_cast<std::uint8_t>(bone_id));
        }
    }
    writer.write_i32(static_cast<std::int32_t>(entry.bone_weights.size()));
    for (const std::uint16_t weight : entry.bone_weights) {
        if (wide_weights) {
            writer.write_u16(weight);
        } else {
            if (weight > 255U) {
                return invalid("Legacy skin-weight value exceeds 1-byte width", section);
            }
            writer.write_u8(static_cast<std::uint8_t>(weight));
        }
    }
    writer.write_u32(entry.num_weights_per_vertex);
    writer.write_i32(static_cast<std::int32_t>(entry.vertex_index_to_influence_offset.size()));
    for (const std::uint32_t offset : entry.vertex_index_to_influence_offset) {
        writer.write_u32(offset);
    }
    return writer.take_bytes();
}

ValueResult<SkinWeightProfilesData>
decode_skin_weight_profiles_data(bool swapped, std::span<const std::uint8_t> bytes,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 bool legacy_use_byte_indices, bool legacy_use_byte_weights,
                                 const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    SkinWeightProfilesData data;
    ValueResult<std::int32_t> count =
        read_count32(reader, limits, "FSkinWeightProfilesData map count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    data.profiles.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        ValueResult<NameRef> name =
            read_name_ref(reader, "FSkinWeightProfilesData profile name is truncated", section);
        if (!name) {
            return std::unexpected(name.error());
        }
        const std::uint64_t offset = reader.position();
        if (offset > bytes.size()) {
            return malformed("FSkinWeightProfilesData profile offset is out of bounds", section);
        }
        ValueResult<SkinWeightProfileEntry> entry = decode_skin_weight_profile_entry(
            swapped, bytes.subspan(static_cast<std::size_t>(offset)), gates, max_influences,
            legacy_use_byte_indices, legacy_use_byte_weights, limits, section);
        if (!entry) {
            return std::unexpected(entry.error());
        }
        const std::uint64_t next = offset + entry->consumed;
        if (!reader.seek(next)) {
            return malformed("FSkinWeightProfilesData profile consumed out of bounds", section);
        }
        data.profiles.emplace_back(*name, std::move(*entry));
    }
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profiles_data(bool swapped, const SkinWeightProfilesData& data,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 const ParseLimits& limits, const char* section) {
    if (data.profiles.size() > effective_max_entries(limits)) {
        return invalid("FSkinWeightProfilesData map count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(data.profiles.size()));
    for (const std::pair<NameRef, SkinWeightProfileEntry>& profile : data.profiles) {
        writer.write_name_ref(profile.first);
        ValueResult<std::vector<std::uint8_t>> encoded = encode_skin_weight_profile_entry(
            swapped, profile.second, gates, max_influences, limits, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<NameRef>>
decode_skin_weight_profile_metadata_names(bool swapped, std::span<const std::uint8_t> bytes,
                                          const ParseLimits& limits, const char* section,
                                          std::size_t* out_consumed) {
    BinaryReader reader(bytes, swapped);
    ValueResult<std::int32_t> count = read_count32(
        reader, limits, "FSkinWeightProfilesData metadata name count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    std::vector<NameRef> names;
    names.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        ValueResult<NameRef> name =
            read_name_ref(reader, "FSkinWeightProfilesData metadata name is truncated", section);
        if (!name) {
            return std::unexpected(name.error());
        }
        names.push_back(*name);
    }
    if (out_consumed != nullptr) {
        *out_consumed = static_cast<std::size_t>(reader.position());
    }
    return names;
}

ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profile_metadata_names(bool swapped, std::span<const NameRef> names,
                                          const ParseLimits& limits, const char* section) {
    if (names.size() > effective_max_entries(limits)) {
        return invalid("FSkinWeightProfilesData metadata names exceed configured limit", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(names.size()));
    for (const NameRef& name : names) {
        writer.write_name_ref(name);
    }
    return writer.take_bytes();
}

ValueResult<HalfEdgeBuffer> decode_half_edge_buffer(bool swapped,
                                                    std::span<const std::uint8_t> bytes,
                                                    const ParseLimits& limits,
                                                    const char* section) {
    BinaryReader reader(bytes, swapped);
    HalfEdgeBuffer buffer;
    for (std::vector<std::int32_t>* target :
         {&buffer.vertex_to_edge_data, &buffer.edge_to_twin_edge_data}) {
        ValueResult<std::int32_t> count =
            read_count32(reader, limits, "Half-edge buffer array count is truncated", section);
        if (!count) {
            return std::unexpected(count.error());
        }
        target->resize(static_cast<std::size_t>(*count));
        for (std::int32_t& value : *target) {
            if (!reader.read_i32(value)) {
                return malformed("Half-edge buffer array element is truncated", section);
            }
        }
    }
    buffer.consumed = static_cast<std::size_t>(reader.position());
    return buffer;
}

ValueResult<std::vector<std::uint8_t>> encode_half_edge_buffer(bool swapped,
                                                               const HalfEdgeBuffer& buffer,
                                                               const ParseLimits& limits,
                                                               const char* section) {
    if (buffer.vertex_to_edge_data.size() > effective_max_entries(limits) ||
        buffer.edge_to_twin_edge_data.size() > effective_max_entries(limits)) {
        return invalid("Half-edge buffer array count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    for (const std::vector<std::int32_t>* source :
         {&buffer.vertex_to_edge_data, &buffer.edge_to_twin_edge_data}) {
        writer.write_i32(static_cast<std::int32_t>(source->size()));
        for (const std::int32_t value : *source) {
            writer.write_i32(value);
        }
    }
    return writer.take_bytes();
}

ValueResult<MorphTargetDelta> decode_morph_target_delta(bool swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        const MeshNativeGates& gates,
                                                        const char* section) {
    std::size_t consumed = 0;
    return decode_delta_at(swapped, bytes, gates, section, consumed);
}

namespace {

ValueResult<MorphTargetDelta> decode_delta_at(bool swapped, std::span<const std::uint8_t> bytes,
                                              const MeshNativeGates& gates, const char* section,
                                              std::size_t& out_consumed) {
    if (gates.legacy_morph_target_tangent_format) {
        return unsupported(
            "Deprecated pre-MORPHTARGET_CPU_TANGENTZDELTA_FORMATCHANGE packed-normal "
            "tangent delta layout is not specified",
            section);
    }
    BinaryReader reader(bytes, swapped);
    MorphTargetDelta delta;
    Status status = read_mesh_vector3f(reader, delta.position_delta);
    status = status ? read_mesh_vector3f(reader, delta.tangent_z_delta) : status;
    if (!status || !reader.read_u32(delta.source_idx)) {
        return malformed("FMorphTargetDelta is truncated", section);
    }
    out_consumed = static_cast<std::size_t>(reader.position());
    return delta;
}

} // namespace

ValueResult<std::vector<std::uint8_t>> encode_morph_target_delta(bool swapped,
                                                                 const MorphTargetDelta& delta,
                                                                 const MeshNativeGates& gates,
                                                                 const char* section) {
    if (gates.legacy_morph_target_tangent_format) {
        return unsupported(
            "Deprecated pre-MORPHTARGET_CPU_TANGENTZDELTA_FORMATCHANGE packed-normal "
            "tangent delta layout is not specified",
            section);
    }
    BinaryWriter writer(swapped);
    write_mesh_vector3f(writer, delta.position_delta);
    write_mesh_vector3f(writer, delta.tangent_z_delta);
    writer.write_u32(delta.source_idx);
    return writer.take_bytes();
}

ValueResult<MorphTargetLODModel>
decode_morph_target_lod_model(bool swapped, std::span<const std::uint8_t> bytes,
                              const MeshNativeGates& gates, bool strip_cooked_source_data,
                              bool cooked, const ParseLimits& limits, const char* section) {
    if (gates.legacy_morph_target_tangent_format) {
        return unsupported(
            "Deprecated pre-MORPHTARGET_CPU_TANGENTZDELTA_FORMATCHANGE packed-normal "
            "tangent delta layout is not specified",
            section);
    }
    BinaryReader reader(bytes, swapped);
    MorphTargetLODModel model;
    ValueResult<std::int32_t> count =
        read_count32(reader, limits, "FMorphTargetLODModel vertex count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    model.vertices.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        const std::uint64_t offset = reader.position();
        if (offset > bytes.size()) {
            return malformed("FMorphTargetLODModel vertex offset is out of bounds", section);
        }
        std::size_t consumed = 0;
        ValueResult<MorphTargetDelta> delta = decode_delta_at(
            swapped, bytes.subspan(static_cast<std::size_t>(offset)), gates, section, consumed);
        if (!delta) {
            return std::unexpected(delta.error());
        }
        if (!reader.seek(offset + consumed)) {
            return malformed("FMorphTargetLODModel delta is truncated", section);
        }
        model.vertices.push_back(*delta);
    }
    if (strip_cooked_source_data) {
        model.has_num_vertices = true;
        if (!reader.read_u32(model.num_vertices)) {
            return malformed("FMorphTargetLODModel NumVertices is truncated", section);
        }
    }
    std::int32_t base_mesh_verts = 0;
    if (!reader.read_i32(base_mesh_verts)) {
        return malformed("FMorphTargetLODModel NumBaseMeshVerts is truncated", section);
    }
    if (base_mesh_verts < 0) {
        return malformed("FMorphTargetLODModel NumBaseMeshVerts is negative", section);
    }
    model.has_num_base_mesh_verts = true;
    model.num_base_mesh_verts = static_cast<std::uint32_t>(base_mesh_verts);
    if (gates.editor_morph_target_section_indices) {
        ValueResult<std::int32_t> sections = read_count32(
            reader, limits, "FMorphTargetLODModel section count is truncated", section);
        if (!sections) {
            return std::unexpected(sections.error());
        }
        model.has_section_indices = true;
        model.section_indices.resize(static_cast<std::size_t>(*sections));
        for (std::uint32_t& section_index : model.section_indices) {
            if (!reader.read_u32(section_index)) {
                return malformed("FMorphTargetLODModel section index is truncated", section);
            }
        }
    }
    ValueResult<bool> generated = read_bool32(
        reader, "FMorphTargetLODModel bGeneratedByEngine is truncated or invalid", section);
    if (!generated) {
        return std::unexpected(generated.error());
    }
    model.generated_by_engine = *generated;
    ValueResult<FString> filename = reader.read_fstring(limits);
    if (!filename) {
        return malformed("FMorphTargetLODModel SourceFilename is truncated", section);
    }
    model.source_filename = *filename;
    (void)cooked;
    model.consumed = static_cast<std::size_t>(reader.position());
    return model;
}

ValueResult<std::vector<std::uint8_t>>
encode_morph_target_lod_model(bool swapped, const MorphTargetLODModel& model,
                              const MeshNativeGates& gates, bool strip_cooked_source_data,
                              bool cooked, const ParseLimits& limits, const char* section) {
    if (gates.legacy_morph_target_tangent_format) {
        return unsupported(
            "Deprecated pre-MORPHTARGET_CPU_TANGENTZDELTA_FORMATCHANGE packed-normal "
            "tangent delta layout is not specified",
            section);
    }
    if (model.vertices.size() > effective_max_entries(limits) ||
        model.section_indices.size() > effective_max_entries(limits)) {
        return invalid("FMorphTargetLODModel array count exceeds configured limit", section);
    }
    if (model.num_base_mesh_verts >
        static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("FMorphTargetLODModel NumBaseMeshVerts exceeds int32", section);
    }
    (void)cooked;
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(model.vertices.size()));
    for (const MorphTargetDelta& delta : model.vertices) {
        write_mesh_vector3f(writer, delta.position_delta);
        write_mesh_vector3f(writer, delta.tangent_z_delta);
        writer.write_u32(delta.source_idx);
    }
    if (strip_cooked_source_data) {
        writer.write_u32(model.has_num_vertices ? model.num_vertices : 0U);
    }
    writer.write_i32(static_cast<std::int32_t>(model.num_base_mesh_verts));
    if (gates.editor_morph_target_section_indices) {
        writer.write_i32(static_cast<std::int32_t>(model.section_indices.size()));
        for (const std::uint32_t section_index : model.section_indices) {
            writer.write_u32(section_index);
        }
    }
    writer.write_bool32(model.generated_by_engine);
    const Status status = writer.write_fstring(model.source_filename);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<DeltaBatchHeaderRecord>
decode_delta_batch_header_record(bool swapped, std::span<const std::uint8_t> bytes,
                                 const char* section) {
    BinaryReader reader(bytes, swapped);
    DeltaBatchHeaderRecord record;
    for (std::uint32_t& dword : record.dwords) {
        if (!reader.read_u32(dword)) {
            return malformed("FDeltaBatchHeader 10-dword record is truncated", section);
        }
    }
    return record;
}

ValueResult<std::vector<std::uint8_t>>
encode_delta_batch_header_record(bool swapped, const DeltaBatchHeaderRecord& record,
                                 const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    for (const std::uint32_t dword : record.dwords) {
        writer.write_u32(dword);
    }
    return writer.take_bytes();
}

MeshIntVector3 quantize_morph_target_vector(const MeshVector3f& value, float precision) noexcept {
    constexpr float GPositionMin = -134217728.0F;
    constexpr float GPositionMax = 134217720.0F;
    constexpr float GTangentMin = -32768.0F;
    constexpr float GTangentMax = 32767.0F;
    const float reciprocal = precision != 0.0F ? 1.0F / precision : 0.0F;
    auto quantize = [&](float component, float low, float high) -> std::int32_t {
        if (component == 0.0F || reciprocal == 0.0F) {
            return 0;
        }
        const float scaled = component * reciprocal;
        if (!(scaled == scaled)) {
            return 0;
        }
        const float clamped = scaled < low ? low : (scaled > high ? high : scaled);
        return static_cast<std::int32_t>(std::lround(clamped));
    };
    (void)GTangentMin;
    (void)GTangentMax;
    MeshIntVector3 out;
    out.x = quantize(value.x, GPositionMin, GPositionMax);
    out.y = quantize(value.y, GPositionMin, GPositionMax);
    out.z = quantize(value.z, GPositionMin, GPositionMax);
    return out;
}

namespace {

std::uint8_t bits_required(std::uint32_t max_value) noexcept {
    std::uint8_t bits = 0;
    while (max_value != 0U) {
        ++bits;
        max_value >>= 1U;
    }
    return bits;
}

} // namespace

PackedMorphTargetStream pack_morph_target_delta_batches(std::span<const MorphTargetDelta> deltas,
                                                        float position_precision,
                                                        float tangent_z_precision, bool tangents) {
    constexpr float GPositionMin = -134217728.0F;
    constexpr float GPositionMax = 134217720.0F;
    constexpr float GTangentMin = -32768.0F;
    constexpr float GTangentMax = 32767.0F;
    constexpr std::size_t GBatchSize = 64;
    PackedMorphTargetStream stream;
    stream.position_precision = position_precision;
    stream.tangent_z_precision = tangent_z_precision;
    const float position_reciprocal = position_precision != 0.0F ? 1.0F / position_precision : 0.0F;
    const float tangent_reciprocal =
        tangent_z_precision != 0.0F ? 1.0F / tangent_z_precision : 0.0F;
    auto quantize = [](float component, float reciprocal, float low, float high) -> std::int32_t {
        if (component == 0.0F) {
            return 0;
        }
        const float scaled = component * reciprocal;
        const float clamped = scaled < low ? low : (scaled > high ? high : scaled);
        return static_cast<std::int32_t>(std::lround(clamped));
    };
    std::vector<MorphTargetDelta> filtered;
    for (const MorphTargetDelta& delta : deltas) {
        const MeshIntVector3 position{
            quantize(delta.position_delta.x, position_reciprocal, GPositionMin, GPositionMax),
            quantize(delta.position_delta.y, position_reciprocal, GPositionMin, GPositionMax),
            quantize(delta.position_delta.z, position_reciprocal, GPositionMin, GPositionMax)};
        const MeshIntVector3 tangent =
            tangents ? MeshIntVector3{quantize(delta.tangent_z_delta.x, tangent_reciprocal,
                                               GTangentMin, GTangentMax),
                                      quantize(delta.tangent_z_delta.y, tangent_reciprocal,
                                               GTangentMin, GTangentMax),
                                      quantize(delta.tangent_z_delta.z, tangent_reciprocal,
                                               GTangentMin, GTangentMax)}
                     : MeshIntVector3{};
        if (position == MeshIntVector3{} && tangent == MeshIntVector3{}) {
            continue;
        }
        filtered.push_back(delta);
    }
    for (std::size_t start = 0; start < filtered.size(); start += GBatchSize) {
        const std::size_t count = std::min(GBatchSize, filtered.size() - start);
        std::vector<MeshIntVector3> quantized_positions;
        std::vector<MeshIntVector3> quantized_tangents;
        quantized_positions.reserve(count);
        quantized_tangents.reserve(count);
        std::uint32_t max_adjusted_index = 0U;
        std::int32_t min_pos_x = 0, max_pos_x = 0, min_pos_y = 0, max_pos_y = 0, min_pos_z = 0,
                     max_pos_z = 0;
        std::int32_t min_tan_x = 0, max_tan_x = 0, min_tan_y = 0, max_tan_y = 0, min_tan_z = 0,
                     max_tan_z = 0;
        bool first = true;
        for (std::size_t offset = 0; offset < count; ++offset) {
            const MorphTargetDelta& delta = filtered[start + offset];
            const MeshIntVector3 position{
                quantize(delta.position_delta.x, position_reciprocal, GPositionMin, GPositionMax),
                quantize(delta.position_delta.y, position_reciprocal, GPositionMin, GPositionMax),
                quantize(delta.position_delta.z, position_reciprocal, GPositionMin, GPositionMax)};
            const MeshIntVector3 tangent =
                tangents ? MeshIntVector3{quantize(delta.tangent_z_delta.x, tangent_reciprocal,
                                                   GTangentMin, GTangentMax),
                                          quantize(delta.tangent_z_delta.y, tangent_reciprocal,
                                                   GTangentMin, GTangentMax),
                                          quantize(delta.tangent_z_delta.z, tangent_reciprocal,
                                                   GTangentMin, GTangentMax)}
                         : MeshIntVector3{};
            const std::uint32_t adjusted =
                delta.source_idx >= offset ? delta.source_idx - static_cast<std::uint32_t>(offset)
                                           : 0U;
            max_adjusted_index = std::max(max_adjusted_index, adjusted);
            if (first) {
                min_pos_x = max_pos_x = position.x;
                min_pos_y = max_pos_y = position.y;
                min_pos_z = max_pos_z = position.z;
                min_tan_x = max_tan_x = tangent.x;
                min_tan_y = max_tan_y = tangent.y;
                min_tan_z = max_tan_z = tangent.z;
                first = false;
            } else {
                min_pos_x = std::min(min_pos_x, position.x);
                max_pos_x = std::max(max_pos_x, position.x);
                min_pos_y = std::min(min_pos_y, position.y);
                max_pos_y = std::max(max_pos_y, position.y);
                min_pos_z = std::min(min_pos_z, position.z);
                max_pos_z = std::max(max_pos_z, position.z);
                min_tan_x = std::min(min_tan_x, tangent.x);
                max_tan_x = std::max(max_tan_x, tangent.x);
                min_tan_y = std::min(min_tan_y, tangent.y);
                max_tan_y = std::max(max_tan_y, tangent.y);
                min_tan_z = std::min(min_tan_z, tangent.z);
                max_tan_z = std::max(max_tan_z, tangent.z);
            }
            quantized_positions.push_back(position);
            quantized_tangents.push_back(tangent);
        }
        DeltaBatchHeader header;
        header.data_offset = static_cast<std::uint32_t>(stream.data.size() * sizeof(std::uint32_t));
        header.num_elements = static_cast<std::uint32_t>(count);
        header.tangents = tangents;
        header.index_bits = static_cast<std::int8_t>(bits_required(max_adjusted_index));
        header.position_bits = {static_cast<std::int8_t>(bits_required(
                                    static_cast<std::uint32_t>(max_pos_x - min_pos_x))),
                                static_cast<std::int8_t>(bits_required(
                                    static_cast<std::uint32_t>(max_pos_y - min_pos_y))),
                                static_cast<std::int8_t>(bits_required(
                                    static_cast<std::uint32_t>(max_pos_z - min_pos_z)))};
        header.tangent_z_bits = {static_cast<std::int8_t>(bits_required(
                                     static_cast<std::uint32_t>(max_tan_x - min_tan_x))),
                                 static_cast<std::int8_t>(bits_required(
                                     static_cast<std::uint32_t>(max_tan_y - min_tan_y))),
                                 static_cast<std::int8_t>(bits_required(
                                     static_cast<std::uint32_t>(max_tan_z - min_tan_z)))};
        header.index_min = 0U;
        header.position_min = MeshIntVector3{min_pos_x, min_pos_y, min_pos_z};
        header.tangent_z_min = MeshIntVector3{min_tan_x, min_tan_y, min_tan_z};

        std::uint64_t bit_cursor = 0U;
        std::vector<std::uint32_t> batch_words;
        auto push_bits = [&](std::uint64_t value, std::uint8_t bits) {
            if (bits == 0U) {
                return;
            }
            const std::uint64_t mask = (1ULL << bits) - 1ULL;
            for (std::uint8_t bit = 0U; bit < bits; ++bit) {
                const std::size_t word_index = static_cast<std::size_t>(bit_cursor / 32U);
                const std::uint32_t shift = static_cast<std::uint32_t>(bit_cursor % 32U);
                if (word_index >= batch_words.size()) {
                    batch_words.resize(word_index + 1U, 0U);
                }
                const bool set = ((value >> bit) & 1ULL) != 0ULL;
                batch_words[word_index] = set ? (batch_words[word_index] | (1U << shift))
                                              : (batch_words[word_index] & ~(1U << shift));
                ++bit_cursor;
            }
            (void)mask;
        };
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::uint32_t adjusted =
                filtered[start + offset].source_idx >= offset
                    ? filtered[start + offset].source_idx - static_cast<std::uint32_t>(offset)
                    : 0U;
            push_bits(adjusted - header.index_min, static_cast<std::uint8_t>(header.index_bits));
            push_bits(
                static_cast<std::uint64_t>(quantized_positions[offset].x - header.position_min.x),
                static_cast<std::uint8_t>(header.position_bits[0]));
            push_bits(
                static_cast<std::uint64_t>(quantized_positions[offset].y - header.position_min.y),
                static_cast<std::uint8_t>(header.position_bits[1]));
            push_bits(
                static_cast<std::uint64_t>(quantized_positions[offset].z - header.position_min.z),
                static_cast<std::uint8_t>(header.position_bits[2]));
            if (tangents) {
                push_bits(static_cast<std::uint64_t>(quantized_tangents[offset].x -
                                                     header.tangent_z_min.x),
                          static_cast<std::uint8_t>(header.tangent_z_bits[0]));
                push_bits(static_cast<std::uint64_t>(quantized_tangents[offset].y -
                                                     header.tangent_z_min.y),
                          static_cast<std::uint8_t>(header.tangent_z_bits[1]));
                push_bits(static_cast<std::uint64_t>(quantized_tangents[offset].z -
                                                     header.tangent_z_min.z),
                          static_cast<std::uint8_t>(header.tangent_z_bits[2]));
            }
        }
        stream.headers.push_back(header);
        stream.data.insert(stream.data.end(), batch_words.begin(), batch_words.end());
    }
    return stream;
}

ValueResult<std::vector<MorphTargetDelta>>
decode_morph_target_delta_batch(const DeltaBatchHeader& header, std::span<const std::uint32_t> data,
                                float position_precision, float tangent_z_precision,
                                std::uint32_t local_base, const char* section) {
    const std::uint32_t dword_base = header.data_offset / 4U;
    if (dword_base > data.size()) {
        return malformed("Morph delta batch DataOffset is out of bounds", section);
    }
    const std::span<const std::uint32_t> words = data.subspan(dword_base);
    std::uint64_t bit_cursor = 0U;
    auto read_bits = [&](std::uint8_t bits, std::uint64_t& value) -> bool {
        if (bits > 31U) {
            return false;
        }
        value = 0U;
        for (std::uint8_t bit = 0U; bit < bits; ++bit) {
            const std::size_t word_index = static_cast<std::size_t>(bit_cursor / 32U);
            const std::uint32_t shift = static_cast<std::uint32_t>(bit_cursor % 32U);
            if (word_index >= words.size()) {
                return false;
            }
            if (((words[word_index] >> shift) & 1U) != 0U) {
                value |= (1ULL << bit);
            }
            ++bit_cursor;
        }
        return true;
    };
    std::vector<MorphTargetDelta> deltas;
    deltas.reserve(header.num_elements);
    for (std::uint32_t index = 0U; index < header.num_elements; ++index) {
        std::uint64_t adjusted = 0U;
        std::uint64_t pos_x = 0U, pos_y = 0U, pos_z = 0U;
        std::uint64_t tan_x = 0U, tan_y = 0U, tan_z = 0U;
        if (!read_bits(static_cast<std::uint8_t>(header.index_bits), adjusted) ||
            !read_bits(static_cast<std::uint8_t>(header.position_bits[0]), pos_x) ||
            !read_bits(static_cast<std::uint8_t>(header.position_bits[1]), pos_y) ||
            !read_bits(static_cast<std::uint8_t>(header.position_bits[2]), pos_z)) {
            return malformed("Morph delta batch bitstream is truncated", section);
        }
        if (header.tangents) {
            if (!read_bits(static_cast<std::uint8_t>(header.tangent_z_bits[0]), tan_x) ||
                !read_bits(static_cast<std::uint8_t>(header.tangent_z_bits[1]), tan_y) ||
                !read_bits(static_cast<std::uint8_t>(header.tangent_z_bits[2]), tan_z)) {
                return malformed("Morph delta batch tangent bitstream is truncated", section);
            }
        }
        MorphTargetDelta delta;
        delta.source_idx = static_cast<std::uint32_t>(adjusted) + header.index_min +
                           static_cast<std::uint32_t>(index) + local_base;
        delta.position_delta.x =
            static_cast<float>(static_cast<std::int64_t>(header.position_min.x) +
                               static_cast<std::int64_t>(pos_x)) *
            position_precision;
        delta.position_delta.y =
            static_cast<float>(static_cast<std::int64_t>(header.position_min.y) +
                               static_cast<std::int64_t>(pos_y)) *
            position_precision;
        delta.position_delta.z =
            static_cast<float>(static_cast<std::int64_t>(header.position_min.z) +
                               static_cast<std::int64_t>(pos_z)) *
            position_precision;
        if (header.tangents) {
            delta.tangent_z_delta.x =
                static_cast<float>(static_cast<std::int64_t>(header.tangent_z_min.x) +
                                   static_cast<std::int64_t>(tan_x)) *
                tangent_z_precision;
            delta.tangent_z_delta.y =
                static_cast<float>(static_cast<std::int64_t>(header.tangent_z_min.y) +
                                   static_cast<std::int64_t>(tan_y)) *
                tangent_z_precision;
            delta.tangent_z_delta.z =
                static_cast<float>(static_cast<std::int64_t>(header.tangent_z_min.z) +
                                   static_cast<std::int64_t>(tan_z)) *
                tangent_z_precision;
        }
        deltas.push_back(delta);
    }
    return deltas;
}

ValueResult<MeshToMeshVertData> decode_mesh_to_mesh_vert_data(bool swapped,
                                                              std::span<const std::uint8_t> bytes,
                                                              const MeshNativeGates& gates,
                                                              const char* section) {
    BinaryReader reader(bytes, swapped);
    MeshToMeshVertData data;
    if (!gates.lwc) {
        return unsupported("Legacy FMeshToMeshVertData is gated by LWC layout", section);
    }
    const bool bary_ok = reader.read_f64(data.position_barycoords_and_dist.x) &&
                         reader.read_f64(data.position_barycoords_and_dist.y) &&
                         reader.read_f64(data.position_barycoords_and_dist.z) &&
                         reader.read_f64(data.position_barycoords_and_dist.w) &&
                         reader.read_f64(data.normal_barycoords_and_dist.x) &&
                         reader.read_f64(data.normal_barycoords_and_dist.y) &&
                         reader.read_f64(data.normal_barycoords_and_dist.z) &&
                         reader.read_f64(data.normal_barycoords_and_dist.w) &&
                         reader.read_f64(data.tangent_barycoords_and_dist.x) &&
                         reader.read_f64(data.tangent_barycoords_and_dist.y) &&
                         reader.read_f64(data.tangent_barycoords_and_dist.z) &&
                         reader.read_f64(data.tangent_barycoords_and_dist.w);
    if (!bary_ok) {
        return malformed("FMeshToMeshVertData barycentric vectors are truncated", section);
    }
    for (std::uint16_t& value : data.source_mesh_vert_indices) {
        if (!reader.read_u16(value)) {
            return malformed("FMeshToMeshVertData indices are truncated", section);
        }
    }
    if (gates.release_weight_cloth_vert_data) {
        data.has_weight = true;
        if (!reader.read_f32(data.weight) || !reader.read_u32(data.padding)) {
            return malformed("FMeshToMeshVertData Weight/Padding is truncated", section);
        }
    } else {
        std::uint32_t dummy = 0U;
        if (!reader.read_u32(dummy)) {
            return malformed("Legacy FMeshToMeshVertData dummy/padding is truncated", section);
        }
    }
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>> encode_mesh_to_mesh_vert_data(bool swapped,
                                                                     const MeshToMeshVertData& data,
                                                                     const MeshNativeGates& gates,
                                                                     const char* section) {
    if (!gates.lwc) {
        return unsupported("Legacy FMeshToMeshVertData is gated by LWC layout", section);
    }
    BinaryWriter writer(swapped);
    for (const MeshVector4d* vector :
         {&data.position_barycoords_and_dist, &data.normal_barycoords_and_dist,
          &data.tangent_barycoords_and_dist}) {
        writer.write_f64(vector->x);
        writer.write_f64(vector->y);
        writer.write_f64(vector->z);
        writer.write_f64(vector->w);
    }
    for (const std::uint16_t value : data.source_mesh_vert_indices) {
        writer.write_u16(value);
    }
    if (gates.release_weight_cloth_vert_data) {
        writer.write_f32(data.weight);
        writer.write_u32(data.padding);
    } else {
        writer.write_u32(0U);
    }
    return writer.take_bytes();
}

ValueResult<ClothingAssetDataLegacy>
decode_clothing_asset_data_legacy(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits, const char* section) {
    (void)limits;
    BinaryReader reader(bytes, swapped);
    ClothingAssetDataLegacy data;
    if (!reader.read_u32(data.asset_size)) {
        return malformed("FClothingAssetData_Legacy AssetSize is truncated", section);
    }
    if (static_cast<std::uint64_t>(data.asset_size) > reader.remaining()) {
        return malformed("FClothingAssetData_Legacy AssetSize exceeds remaining input", section);
    }
    data.skipped_offset = reader.position();
    const Status skip = reader.skip(data.asset_size);
    if (!skip) {
        return malformed("FClothingAssetData_Legacy payload is truncated", section);
    }
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>>
encode_clothing_asset_data_legacy(bool swapped, const ClothingAssetDataLegacy& data,
                                  std::span<const std::uint8_t> skipped_bytes,
                                  const ParseLimits& limits, const char* section) {
    (void)limits;
    if (skipped_bytes.size() != data.asset_size) {
        return invalid("FClothingAssetData_Legacy AssetSize must match skipped byte count",
                       section);
    }
    BinaryWriter writer(swapped);
    writer.write_u32(data.asset_size);
    if (!skipped_bytes.empty()) {
        writer.write_bytes(skipped_bytes);
    }
    return writer.take_bytes();
}

ValueResult<std::pair<std::uint32_t, std::uint32_t>>
decode_position_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section) {
    BinaryReader reader(bytes, swapped);
    std::uint32_t stride = 0U;
    std::uint32_t num_vertices = 0U;
    if (!reader.read_u32(stride) || !reader.read_u32(num_vertices)) {
        return malformed("FPositionVertexBuffer metadata is truncated", section);
    }
    return std::pair<std::uint32_t, std::uint32_t>{stride, num_vertices};
}

ValueResult<std::vector<std::uint8_t>>
encode_position_vertex_buffer_header(bool swapped, std::uint32_t stride, std::uint32_t num_vertices,
                                     const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_u32(stride);
    writer.write_u32(num_vertices);
    return writer.take_bytes();
}

ValueResult<StaticMeshVertexBufferHeader>
decode_static_mesh_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                        const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMeshVertexBufferHeader header;
    if (!reader.read_u32(header.num_tex_coords) || !reader.read_u32(header.num_vertices)) {
        return malformed("FStaticMeshVertexBuffer metadata is truncated", section);
    }
    ValueResult<bool> full_uvs = read_bool32(
        reader, "FStaticMeshVertexBuffer bUseFullPrecisionUVs is truncated or invalid", section);
    ValueResult<bool> high_tangent = read_bool32(
        reader, "FStaticMeshVertexBuffer bUseHighPrecisionTangentBasis is truncated or invalid",
        section);
    if (!full_uvs || !high_tangent) {
        return malformed("FStaticMeshVertexBuffer precision flags are truncated or invalid",
                         section);
    }
    header.use_full_precision_uvs = *full_uvs;
    header.use_high_precision_tangent_basis = *high_tangent;
    header.consumed = static_cast<std::size_t>(reader.position());
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_vertex_buffer_header(bool swapped, const StaticMeshVertexBufferHeader& header,
                                        const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_u32(header.num_tex_coords);
    writer.write_u32(header.num_vertices);
    writer.write_bool32(header.use_full_precision_uvs);
    writer.write_bool32(header.use_high_precision_tangent_basis);
    return writer.take_bytes();
}

ValueResult<ColorVertexBufferHeader>
decode_color_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section) {
    BinaryReader reader(bytes, swapped);
    ColorVertexBufferHeader header;
    const std::uint64_t offset = reader.position();
    (void)offset;
    if (!reader.read_i32(header.stride) || !reader.read_i32(header.num_vertices)) {
        return malformed("FColorVertexBuffer metadata is truncated", section);
    }
    header.zero_pair = header.stride == 0 && header.num_vertices == 0;
    header.consumed = static_cast<std::size_t>(reader.position());
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_color_vertex_buffer_header(bool swapped, const ColorVertexBufferHeader& header,
                                  const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    if (header.zero_pair) {
        writer.write_i32(0);
        writer.write_i32(0);
    } else {
        writer.write_i32(header.stride);
        writer.write_i32(header.num_vertices);
    }
    return writer.take_bytes();
}

ValueResult<RawStaticIndexBufferHeader>
decode_raw_static_index_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                      bool cooking, const char* section) {
    BinaryReader reader(bytes, swapped);
    RawStaticIndexBufferHeader header;
    ValueResult<bool> b32 =
        read_bool32(reader, "FRawStaticIndexBuffer b32Bit is truncated or invalid", section);
    if (!b32) {
        return std::unexpected(b32.error());
    }
    header.has_b32_bit = true;
    header.b32_bit = *b32;
    if (cooking) {
        ValueResult<bool> expand = read_bool32(
            reader, "FRawStaticIndexBuffer bShouldExpandTo32Bit is truncated or invalid", section);
        if (!expand) {
            return std::unexpected(expand.error());
        }
        header.has_cooking_expand_flag = true;
        header.should_expand_to_32_bit = *expand;
    }
    header.consumed = static_cast<std::size_t>(reader.position());
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_raw_static_index_buffer_header(bool swapped, const RawStaticIndexBufferHeader& header,
                                      bool cooking, const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_bool32(header.b32_bit);
    if (cooking) {
        writer.write_bool32(header.should_expand_to_32_bit);
    }
    return writer.take_bytes();
}

ValueResult<SkeletalMeshLODRenderDataPrefix>
decode_skeletal_mesh_lod_render_data_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                            const char* section) {
    BinaryReader reader(bytes, swapped);
    SkeletalMeshLODRenderDataPrefix prefix;
    ValueResult<bool> cooked_out = read_bool32(
        reader, "FSkeletalMeshLODRenderData bIsLODCookedOut is truncated or invalid", section);
    ValueResult<bool> inlined =
        read_bool32(reader, "FSkeletalMeshLODRenderData bInlined is truncated or invalid", section);
    if (!cooked_out || !inlined) {
        return malformed("FSkeletalMeshLODRenderData prefix flags are truncated", section);
    }
    prefix.is_lod_cooked_out = *cooked_out;
    prefix.inlined = *inlined;
    prefix.opaque_tail_offset = reader.position();
    prefix.opaque_tail_size =
        prefix.opaque_tail_offset <= bytes.size()
            ? static_cast<std::uint64_t>(bytes.size()) - prefix.opaque_tail_offset
            : 0U;
    prefix.consumed = static_cast<std::size_t>(reader.position());
    return prefix;
}

ValueResult<std::vector<std::uint8_t>> encode_skeletal_mesh_lod_render_data_prefix(
    bool swapped, const SkeletalMeshLODRenderDataPrefix& prefix,
    std::span<const std::uint8_t> opaque_tail, const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_bool32(prefix.is_lod_cooked_out);
    writer.write_bool32(prefix.inlined);
    if (!opaque_tail.empty()) {
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}

} // namespace libuasset
