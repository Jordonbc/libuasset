// SPDX-License-Identifier: MPL-2.0

#include "assets/mesh_native_conformance.h"

#include <limits>

#include "format/binary_types.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "mesh-conformance";
constexpr std::size_t GPackedMipHeaderBytes = 28U;
constexpr std::uint8_t GEditorOnlyBit = 0x01U;
constexpr std::uint8_t GAudioVisualBit = 0x02U;
constexpr std::uint8_t GNeededForCookingBit = 0x04U;
constexpr std::int32_t GReleaseWeightFMeshToMeshVertData = 33;
constexpr std::int32_t GReleaseAddSkeletalMeshSectionDisable = 12;
constexpr std::int32_t GReleaseMeshDescriptionNewFormat = 31;
constexpr std::int32_t GReleaseUPropertryForMeshSectionSerialize = 5;

std::unexpected<Error> malformed(const char* message) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, GSection));
}

} // namespace

MeshNativeGates mesh_native_gates_from_versions(const VersionView& versions) noexcept {
    MeshNativeGates gates;
    gates.lwc = versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    gates.editor_static_mesh_deprecated_raw_mesh =
        versions.editor_at_least(custom_version::kEditorStaticMeshDeprecatedRawMesh);
    gates.legacy_mesh_description_pre_base = !versions.custom_at_least(
        kUe5MainStreamObjectVersionKey, custom_version::kUe5MainSerializeMeshDescriptionBase);
    gates.editor_legacy_section_map =
        !versions.editor_at_least(custom_version::kEditorUPropertryForMeshSectionSerialize);
    gates.release_legacy_section_map =
        !versions.release_at_least(GReleaseUPropertryForMeshSectionSerialize);
    gates.legacy_virtualized_bulk_guid_branch = !versions.custom_at_least(
        kUe5MainStreamObjectVersionKey, custom_version::kUe5MainVirtualizedBulkDataHaveUniqueGuids);
    gates.mesh_description_bulk_data_guid = versions.editor_at_least(29);
    gates.mesh_description_guid_is_hash = versions.custom_at_least(kEnterpriseObjectVersionKey, 8);
    gates.section_force_opaque_field = versions.custom_at_least(
        kRenderingObjectVersionKey, custom_version::kRenderingStaticMeshSectionForceOpaqueField);
    gates.editor_morph_target_section_indices = versions.editor_at_least(23);
    gates.ue5special_strip_morph_target_source =
        versions.custom_at_least(kUe5SpecialProjectStreamObjectVersionKey, 8);
    gates.anim_store_marker_names = versions.custom_at_least(
        kAnimObjectVersionKey, custom_version::kAnimStoreMarkerNamesOnSkeleton);
    gates.anim_unlimited_bone_influences = versions.custom_at_least(
        kAnimObjectVersionKey, custom_version::kAnimUnlimitedBoneInfluences);
    gates.ue5main_increased_skin_weight_precision = versions.custom_at_least(
        kUe5MainStreamObjectVersionKey, custom_version::kUe5MainIncreasedSkinWeightPrecision);
    gates.ue5release_removed_smart_name_payload =
        versions.custom_at_least(kUe5ReleaseStreamObjectVersionKey,
                                 custom_version::kUe5ReleaseRemovedSmartNameContainerPayload);
    gates.release_weight_cloth_vert_data =
        versions.release_at_least(GReleaseWeightFMeshToMeshVertData);
    gates.release_skeletal_section_disable =
        versions.release_at_least(GReleaseAddSkeletalMeshSectionDisable);
    gates.release_mesh_description_new_format =
        versions.release_at_least(GReleaseMeshDescriptionNewFormat);
    return gates;
}

Status read_mesh_vector3f(BinaryReader& reader, MeshVector3f& out) {
    MeshVector3f value;
    if (!reader.read_f32(value.x) || !reader.read_f32(value.y) || !reader.read_f32(value.z)) {
        return malformed("FVector3f is truncated");
    }
    out = value;
    return {};
}

void write_mesh_vector3f(BinaryWriter& writer, const MeshVector3f& value) {
    writer.write_f32(value.x);
    writer.write_f32(value.y);
    writer.write_f32(value.z);
}

Status read_mesh_vector4f(BinaryReader& reader, MeshVector4f& out) {
    MeshVector4f value;
    if (!reader.read_f32(value.x) || !reader.read_f32(value.y) || !reader.read_f32(value.z) ||
        !reader.read_f32(value.w)) {
        return malformed("FVector4f is truncated");
    }
    out = value;
    return {};
}

void write_mesh_vector4f(BinaryWriter& writer, const MeshVector4f& value) {
    writer.write_f32(value.x);
    writer.write_f32(value.y);
    writer.write_f32(value.z);
    writer.write_f32(value.w);
}

Status read_mesh_int_vector3(BinaryReader& reader, MeshIntVector3& out) {
    MeshIntVector3 value;
    if (!reader.read_i32(value.x) || !reader.read_i32(value.y) || !reader.read_i32(value.z)) {
        return malformed("FIntVector is truncated");
    }
    out = value;
    return {};
}

void write_mesh_int_vector3(BinaryWriter& writer, const MeshIntVector3& value) {
    writer.write_i32(value.x);
    writer.write_i32(value.y);
    writer.write_i32(value.z);
}

Status read_mesh_vector3d(BinaryReader& reader, MeshVector3d& out, bool lwc) {
    MeshVector3d value;
    if (lwc) {
        if (!reader.read_f64(value.x) || !reader.read_f64(value.y) || !reader.read_f64(value.z)) {
            return malformed("FVector is truncated");
        }
    } else {
        float x = 0.0F;
        float y = 0.0F;
        float z = 0.0F;
        if (!reader.read_f32(x) || !reader.read_f32(y) || !reader.read_f32(z)) {
            return malformed("Legacy FVector is truncated");
        }
        value =
            MeshVector3d{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)};
    }
    out = value;
    return {};
}

void write_mesh_vector3d(BinaryWriter& writer, const MeshVector3d& value, bool lwc) {
    if (lwc) {
        writer.write_f64(value.x);
        writer.write_f64(value.y);
        writer.write_f64(value.z);
    } else {
        writer.write_f32(static_cast<float>(value.x));
        writer.write_f32(static_cast<float>(value.y));
        writer.write_f32(static_cast<float>(value.z));
    }
}

Status read_mesh_vector4d(BinaryReader& reader, MeshVector4d& out, bool lwc) {
    MeshVector4d value;
    if (lwc) {
        if (!reader.read_f64(value.x) || !reader.read_f64(value.y) || !reader.read_f64(value.z) ||
            !reader.read_f64(value.w)) {
            return malformed("FVector4 is truncated");
        }
    } else {
        float x = 0.0F;
        float y = 0.0F;
        float z = 0.0F;
        float w = 0.0F;
        if (!reader.read_f32(x) || !reader.read_f32(y) || !reader.read_f32(z) ||
            !reader.read_f32(w)) {
            return malformed("Legacy FVector4 is truncated");
        }
        value = MeshVector4d{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z),
                             static_cast<double>(w)};
    }
    out = value;
    return {};
}

void write_mesh_vector4d(BinaryWriter& writer, const MeshVector4d& value, bool lwc) {
    if (lwc) {
        writer.write_f64(value.x);
        writer.write_f64(value.y);
        writer.write_f64(value.z);
        writer.write_f64(value.w);
    } else {
        writer.write_f32(static_cast<float>(value.x));
        writer.write_f32(static_cast<float>(value.y));
        writer.write_f32(static_cast<float>(value.z));
        writer.write_f32(static_cast<float>(value.w));
    }
}

Status read_mesh_quat(BinaryReader& reader, MeshQuat& out, bool lwc) {
    MeshQuat value;
    if (lwc) {
        if (!reader.read_f64(value.x) || !reader.read_f64(value.y) || !reader.read_f64(value.z) ||
            !reader.read_f64(value.w)) {
            return malformed("FQuat is truncated");
        }
    } else {
        float x = 0.0F;
        float y = 0.0F;
        float z = 0.0F;
        float w = 0.0F;
        if (!reader.read_f32(x) || !reader.read_f32(y) || !reader.read_f32(z) ||
            !reader.read_f32(w)) {
            return malformed("Legacy FQuat is truncated");
        }
        value = MeshQuat{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z),
                         static_cast<double>(w)};
    }
    out = value;
    return {};
}

void write_mesh_quat(BinaryWriter& writer, const MeshQuat& value, bool lwc) {
    if (lwc) {
        writer.write_f64(value.x);
        writer.write_f64(value.y);
        writer.write_f64(value.z);
        writer.write_f64(value.w);
    } else {
        writer.write_f32(static_cast<float>(value.x));
        writer.write_f32(static_cast<float>(value.y));
        writer.write_f32(static_cast<float>(value.z));
        writer.write_f32(static_cast<float>(value.w));
    }
}

Status read_mesh_transform(BinaryReader& reader, MeshTransform& out, bool lwc) {
    MeshTransform value;
    Status status = read_mesh_quat(reader, value.rotation, lwc);
    status = status ? read_mesh_vector3d(reader, value.translation, lwc) : status;
    status = status ? read_mesh_vector3d(reader, value.scale, lwc) : status;
    if (!status) {
        return status;
    }
    out = value;
    return {};
}

void write_mesh_transform(BinaryWriter& writer, const MeshTransform& value, bool lwc) {
    write_mesh_quat(writer, value.rotation, lwc);
    write_mesh_vector3d(writer, value.translation, lwc);
    write_mesh_vector3d(writer, value.scale, lwc);
}

Status read_mesh_box(BinaryReader& reader, MeshBox& out, bool lwc) {
    MeshBox value;
    Status status = read_mesh_vector3d(reader, value.min, lwc);
    status = status ? read_mesh_vector3d(reader, value.max, lwc) : status;
    if (!status) {
        return status;
    }
    std::uint8_t valid = 0;
    if (!reader.read_u8(valid)) {
        return malformed("FBox IsValid byte is truncated");
    }
    value.is_valid = valid != 0U;
    out = value;
    return {};
}

void write_mesh_box(BinaryWriter& writer, const MeshBox& value, bool lwc) {
    write_mesh_vector3d(writer, value.min, lwc);
    write_mesh_vector3d(writer, value.max, lwc);
    writer.write_u8(value.is_valid ? 1U : 0U);
}

Status read_mesh_box_sphere_bounds(BinaryReader& reader, MeshBoxSphereBounds& out, bool lwc) {
    MeshBoxSphereBounds value;
    Status status = read_mesh_vector3d(reader, value.origin, lwc);
    status = status ? read_mesh_vector3d(reader, value.box_extent, lwc) : status;
    if (!status) {
        return status;
    }
    if (lwc) {
        if (!reader.read_f64(value.sphere_radius)) {
            return malformed("FBoxSphereBounds SphereRadius is truncated");
        }
    } else {
        float radius = 0.0F;
        if (!reader.read_f32(radius)) {
            return malformed("Legacy FBoxSphereBounds SphereRadius is truncated");
        }
        value.sphere_radius = static_cast<double>(radius);
    }
    out = value;
    return {};
}

void write_mesh_box_sphere_bounds(BinaryWriter& writer, const MeshBoxSphereBounds& value,
                                  bool lwc) {
    write_mesh_vector3d(writer, value.origin, lwc);
    write_mesh_vector3d(writer, value.box_extent, lwc);
    if (lwc) {
        writer.write_f64(value.sphere_radius);
    } else {
        writer.write_f32(static_cast<float>(value.sphere_radius));
    }
}

Status read_mesh_strip_flags(BinaryReader& reader, MeshStripFlags& out) {
    MeshStripFlags flags;
    if (!reader.read_u8(flags.global_flags) || !reader.read_u8(flags.class_flags)) {
        return malformed("FStripDataFlags is truncated");
    }
    flags.editor_only = (flags.global_flags & GEditorOnlyBit) != 0U;
    flags.audio_visual = (flags.global_flags & GAudioVisualBit) != 0U;
    flags.needed_for_cooking = (flags.global_flags & GNeededForCookingBit) != 0U;
    flags.unknown_global = static_cast<std::uint8_t>(flags.global_flags & ~0x07U);
    out = flags;
    return {};
}

void write_mesh_strip_flags(BinaryWriter& writer, std::uint8_t global_flags,
                            std::uint8_t class_flags) {
    writer.write_u8(global_flags);
    writer.write_u8(class_flags);
}

ValueResult<MeshPackedMipHeader> decode_mesh_packed_mip_header(std::uint8_t swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               std::size_t* out_consumed) {
    if (bytes.size() < GPackedMipHeaderBytes) {
        return malformed("DFPK packed mip header is truncated");
    }
    BinaryReader reader(bytes.subspan(0, GPackedMipHeaderBytes), swapped != 0U);
    std::uint32_t magic = 0U;
    MeshPackedMipHeader header;
    const bool ok = reader.read_u32(magic) && reader.read_u8(header.version) &&
                    reader.read_u8(header.mode) && reader.read_u16(header.reserved0) &&
                    reader.read_u16(header.size_x) && reader.read_u16(header.size_y) &&
                    reader.read_u16(header.size_z) && reader.read_u16(header.reserved1) &&
                    reader.read_u32(header.num_bricks) && reader.read_u32(header.face_bytes) &&
                    reader.read_u32(header.side_bytes);
    if (!ok) {
        return malformed("DFPK packed mip header is truncated");
    }
    if (magic != kMeshPackedMipMagic) {
        return malformed("DFPK packed mip magic does not match 0x4B504644");
    }
    if (out_consumed != nullptr) {
        *out_consumed = GPackedMipHeaderBytes;
    }
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_mesh_packed_mip_header(std::uint8_t swapped, const MeshPackedMipHeader& header) {
    Status status = validate_mesh_packed_mip_header(header);
    if (!status) {
        return std::unexpected(status.error());
    }
    BinaryWriter writer(swapped != 0U);
    writer.write_u32(kMeshPackedMipMagic);
    writer.write_u8(header.version);
    writer.write_u8(header.mode);
    writer.write_u16(header.reserved0);
    writer.write_u16(header.size_x);
    writer.write_u16(header.size_y);
    writer.write_u16(header.size_z);
    writer.write_u16(header.reserved1);
    writer.write_u32(header.num_bricks);
    writer.write_u32(header.face_bytes);
    writer.write_u32(header.side_bytes);
    return writer.take_bytes();
}

Status validate_mesh_packed_mip_header(const MeshPackedMipHeader& header) {
    if (header.version != kMeshPackedMipVersion) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "DFPK packed mip version must be 1", GSection));
    }
    if (header.mode > 7U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DFPK packed mip mode must be 0..7", GSection));
    }
    if (header.size_x == 0U || header.size_y == 0U || header.size_z == 0U ||
        header.size_x > kMeshPackedMipMaxDimension || header.size_y > kMeshPackedMipMaxDimension ||
        header.size_z > kMeshPackedMipMaxDimension) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DFPK packed mip dimensions must be 1..1024", GSection));
    }
    const std::uint64_t cells_x = (static_cast<std::uint64_t>(header.size_x) + 3U) / 4U;
    const std::uint64_t cells_y = (static_cast<std::uint64_t>(header.size_y) + 3U) / 4U;
    const std::uint64_t cells_z = (static_cast<std::uint64_t>(header.size_z) + 3U) / 4U;
    const std::uint64_t num_cells = cells_x * cells_y * cells_z;
    if (static_cast<std::uint64_t>(header.num_bricks) > num_cells) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DFPK packed mip NumBricks exceeds NumCells", GSection));
    }
    return {};
}

std::uint64_t mesh_packed_mip_raw_size(const MeshPackedMipHeader& header) noexcept {
    const std::uint64_t cells_x = (static_cast<std::uint64_t>(header.size_x) + 3U) / 4U;
    const std::uint64_t cells_y = (static_cast<std::uint64_t>(header.size_y) + 3U) / 4U;
    const std::uint64_t cells_z = (static_cast<std::uint64_t>(header.size_z) + 3U) / 4U;
    return cells_x * cells_y * cells_z * 4U +
           static_cast<std::uint64_t>(header.num_bricks) * kMeshPackedMipBrickBytes;
}

} // namespace libuasset
