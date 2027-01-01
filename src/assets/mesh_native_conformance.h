// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace libuasset {

/** Version-derived and caller-supplied mesh native gates from specification 21.2. */
struct MeshNativeGates {
    /** Large-world-coordinate core struct gate (UE5 >= 1004). */
    bool lwc = true;
    /** Nonzero when the editor-only strip flag is set for the current archive. */
    bool editor_only_data_stripped = false;
    /** Nonzero when the audio-visual strip flag is set for the current archive. */
    bool audio_visual_data_stripped = false;
    /** Nonzero when the archive is cooking or filtering editor-only data. */
    bool cooking_or_filtered = false;
    /** Nonzero when the archive is a cooking save. */
    bool cooking = false;
    /** FEditorObjectVersion >= StaticMeshDeprecatedRawMesh (28). */
    bool editor_static_mesh_deprecated_raw_mesh = false;
    /** UE5Main < SerializeMeshDescriptionBase (25). */
    bool legacy_mesh_description_pre_base = false;
    /** FEditorObjectVersion < UPropertryForMeshSectionSerialize (15). */
    bool editor_legacy_section_map = false;
    /** FReleaseObjectVersion < UPropertryForMeshSectionSerialize (5). */
    bool release_legacy_section_map = false;
    /** UE5Main < VirtualizedBulkDataHaveUniqueGuids (51). */
    bool legacy_virtualized_bulk_guid_branch = false;
    /** Caller-supplied UE5Main < MeshDescriptionVirtualization gate. */
    bool mesh_description_legacy_virtualization = false;
    /** FEditorObjectVersion >= MeshDescriptionBulkDataGuid (29). */
    bool mesh_description_bulk_data_guid = true;
    /** FEnterpriseObjectVersion >= MeshDescriptionBulkDataGuidIsHash (8). */
    bool mesh_description_guid_is_hash = true;
    /** FRenderingObjectVersion >= StaticMeshSectionForceOpaqueField (37). */
    bool section_force_opaque_field = true;
    /** FEditorObjectVersion >= AddedMorphTargetSectionIndices (23). */
    bool editor_morph_target_section_indices = true;
    /** UE5SpecialProject >= StripMorphTargetSourceDataForCookedBuilds (8). */
    bool ue5special_strip_morph_target_source = true;
    /** FAnimObjectVersion >= StoreMarkerNamesOnSkeleton (2). */
    bool anim_store_marker_names = true;
    /** FAnimObjectVersion >= UnlimitedBoneInfluences (5). */
    bool anim_unlimited_bone_influences = true;
    /** UE5Main >= IncreasedSkinWeightPrecision (90). */
    bool ue5main_increased_skin_weight_precision = true;
    /** UE5Release >= RemovedSmartNameContainerPayload (64). */
    bool ue5release_removed_smart_name_payload = true;
    /** FReleaseObjectVersion >= WeightFMeshToMeshVertData (33). */
    bool release_weight_cloth_vert_data = true;
    /** FReleaseObjectVersion >= AddSkeletalMeshSectionDisable (12). */
    bool release_skeletal_section_disable = true;
    /** FReleaseObjectVersion >= MeshDescriptionNewFormat (31). */
    bool release_mesh_description_new_format = true;
    /** Caller-supplied UE4 >= STATIC_MESH_STORE_NAV_COLLISION gate. */
    bool ue4_static_mesh_store_nav_collision = true;
    /** Caller-supplied UE4 >= SPEEDTREE_STATICMESH gate. */
    bool ue4_speedtree_static_mesh = true;
    /** Caller-supplied UE4 >= REFERENCE_SKELETON_REFACTOR gate. */
    bool ue4_reference_skeleton_refactor = true;
    /** Caller-supplied UE4 >= FIX_ANIMATIONBASEPOSE_SERIALIZATION gate. */
    bool ue4_fix_animation_base_pose = true;
    /** Caller-supplied UE4 >= SKELETON_GUID_SERIALIZATION gate. */
    bool ue4_skeleton_guid = true;
    /** Caller-supplied UE4 >= SKELETON_ADD_SMARTNAMES gate. */
    bool ue4_skeleton_add_smartnames = true;
    /** Caller-supplied UE4 >= STORE_BONE_EXPORT_NAMES gate. */
    bool ue4_store_bone_export_names = true;
    /** Caller-supplied UE5Release < RemovingTessellation gate. */
    bool legacy_removing_tessellation = false;
    /** Caller-supplied UE4 < MORPHTARGET_CPU_TANGENTZDELTA_FORMATCHANGE gate. */
    bool legacy_morph_target_tangent_format = false;
};

/** Derives numeric Review custom-version gates; caller sets global UE4 gates. */
MeshNativeGates mesh_native_gates_from_versions(const VersionView& versions) noexcept;

/** 3-float vector (FVector3f). */
struct MeshVector3f {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    friend bool operator==(const MeshVector3f&, const MeshVector3f&) = default;
};

/** 4-float vector (FVector4f). */
struct MeshVector4f {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 0.0F;
    friend bool operator==(const MeshVector4f&, const MeshVector4f&) = default;
};

/** 3-int vector (FIntVector / FInt32Vector). */
struct MeshIntVector3 {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t z = 0;
    friend bool operator==(const MeshIntVector3&, const MeshIntVector3&) = default;
};

/** Double-precision 3-vector (FVector after LWC conversion). */
struct MeshVector3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    friend bool operator==(const MeshVector3d&, const MeshVector3d&) = default;
};

/** Double-precision 4-vector (FVector4 after LWC conversion). */
struct MeshVector4d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 0.0;
    friend bool operator==(const MeshVector4d&, const MeshVector4d&) = default;
};

/** Double-precision quaternion (FQuat after LWC conversion). */
struct MeshQuat {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;
    friend bool operator==(const MeshQuat&, const MeshQuat&) = default;
};

/** FTransform field order: Rotation, Translation, Scale3D. */
struct MeshTransform {
    MeshQuat rotation{};
    MeshVector3d translation{};
    MeshVector3d scale{1.0, 1.0, 1.0};
    friend bool operator==(const MeshTransform&, const MeshTransform&) = default;
};

/** FBox (FBox3d) field order: Min, Max, IsValid byte. */
struct MeshBox {
    MeshVector3d min{};
    MeshVector3d max{};
    bool is_valid = false;
    friend bool operator==(const MeshBox&, const MeshBox&) = default;
};

/** FBoxSphereBounds native field order: Origin, BoxExtent, SphereRadius. */
struct MeshBoxSphereBounds {
    MeshVector3d origin{};
    MeshVector3d box_extent{};
    double sphere_radius = 0.0;
    friend bool operator==(const MeshBoxSphereBounds&, const MeshBoxSphereBounds&) = default;
};

/** Classified two-byte FStripDataFlags prefix. */
struct MeshStripFlags {
    std::uint8_t global_flags = 0;
    std::uint8_t class_flags = 0;
    bool editor_only = false;
    bool audio_visual = false;
    bool needed_for_cooking = false;
    std::uint8_t unknown_global = 0;
    friend bool operator==(const MeshStripFlags&, const MeshStripFlags&) = default;
};

/** Reads a MeshVector3f. */
Status read_mesh_vector3f(BinaryReader& reader, MeshVector3f& out);
/** Writes a MeshVector3f. */
void write_mesh_vector3f(BinaryWriter& writer, const MeshVector3f& value);
/** Reads a MeshVector4f. */
Status read_mesh_vector4f(BinaryReader& reader, MeshVector4f& out);
/** Writes a MeshVector4f. */
void write_mesh_vector4f(BinaryWriter& writer, const MeshVector4f& value);
/** Reads a MeshIntVector3. */
Status read_mesh_int_vector3(BinaryReader& reader, MeshIntVector3& out);
/** Writes a MeshIntVector3. */
void write_mesh_int_vector3(BinaryWriter& writer, const MeshIntVector3& value);
/** Reads an LWC-gated FVector (double when LWC, float converted when legacy). */
Status read_mesh_vector3d(BinaryReader& reader, MeshVector3d& out, bool lwc);
/** Writes an LWC-gated FVector. */
void write_mesh_vector3d(BinaryWriter& writer, const MeshVector3d& value, bool lwc);
/** Reads an LWC-gated FVector4. */
Status read_mesh_vector4d(BinaryReader& reader, MeshVector4d& out, bool lwc);
/** Writes an LWC-gated FVector4. */
void write_mesh_vector4d(BinaryWriter& writer, const MeshVector4d& value, bool lwc);
/** Reads an LWC-gated FQuat. */
Status read_mesh_quat(BinaryReader& reader, MeshQuat& out, bool lwc);
/** Writes an LWC-gated FQuat. */
void write_mesh_quat(BinaryWriter& writer, const MeshQuat& value, bool lwc);
/** Reads an LWC-gated FTransform in Rotation, Translation, Scale3D order. */
Status read_mesh_transform(BinaryReader& reader, MeshTransform& out, bool lwc);
/** Writes an LWC-gated FTransform in Rotation, Translation, Scale3D order. */
void write_mesh_transform(BinaryWriter& writer, const MeshTransform& value, bool lwc);
/** Reads an LWC-gated FBox (Min, Max, IsValid byte). */
Status read_mesh_box(BinaryReader& reader, MeshBox& out, bool lwc);
/** Writes an LWC-gated FBox (Min, Max, IsValid byte). */
void write_mesh_box(BinaryWriter& writer, const MeshBox& value, bool lwc);
/** Reads an LWC-gated FBoxSphereBounds. */
Status read_mesh_box_sphere_bounds(BinaryReader& reader, MeshBoxSphereBounds& out, bool lwc);
/** Writes an LWC-gated FBoxSphereBounds. */
void write_mesh_box_sphere_bounds(BinaryWriter& writer, const MeshBoxSphereBounds& value, bool lwc);
/** Reads a two-byte FStripDataFlags prefix. */
Status read_mesh_strip_flags(BinaryReader& reader, MeshStripFlags& out);
/** Writes a two-byte FStripDataFlags prefix. */
void write_mesh_strip_flags(BinaryWriter& writer, std::uint8_t global_flags,
                            std::uint8_t class_flags);

/** Packed DFPK distance-field mip 28-byte header. */
struct MeshPackedMipHeader {
    std::uint8_t version = 1;
    std::uint8_t mode = 0;
    std::uint16_t reserved0 = 0;
    std::uint16_t size_x = 0;
    std::uint16_t size_y = 0;
    std::uint16_t size_z = 0;
    std::uint16_t reserved1 = 0;
    std::uint32_t num_bricks = 0;
    std::uint32_t face_bytes = 0;
    std::uint32_t side_bytes = 0;
    friend bool operator==(const MeshPackedMipHeader&, const MeshPackedMipHeader&) = default;
};

/** DFPK packed mip constants from specification 21.2. */
inline constexpr std::uint32_t kMeshPackedMipMagic = 0x4B504644U;
inline constexpr std::uint8_t kMeshPackedMipVersion = 1U;
inline constexpr std::uint32_t kMeshPackedMipMaxDimension = 1024U;
inline constexpr std::uint32_t kMeshPackedMipBrickBytes = 512U;
inline constexpr std::uint32_t kMeshPackedMipInteriorBytes = 343U;
inline constexpr std::uint32_t kMeshPackedMipInvalidBrick = 0xFFFFFFFFU;

/** Decodes the fixed little-endian DFPK header (28 bytes; no payload decode). */
ValueResult<MeshPackedMipHeader> decode_mesh_packed_mip_header(std::uint8_t swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               std::size_t* out_consumed = nullptr);

/** Encodes the fixed little-endian DFPK header (28 bytes; no payload encode). */
ValueResult<std::vector<std::uint8_t>>
encode_mesh_packed_mip_header(std::uint8_t swapped, const MeshPackedMipHeader& header);

/** Validates DFPK header dimensions, mode and brick bounds. */
Status validate_mesh_packed_mip_header(const MeshPackedMipHeader& header);

/** Returns the raw (unpacked) mip byte size NumCells*4 + NumBricks*512. */
std::uint64_t mesh_packed_mip_raw_size(const MeshPackedMipHeader& header) noexcept;

} // namespace libuasset
