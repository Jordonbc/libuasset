// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ASSETS_PLUGIN_ASSET_SERIALIZERS_PART_B_H
#define LIBUASSET_ASSETS_PLUGIN_ASSET_SERIALIZERS_PART_B_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

/**
 * Part B of the plugin asset serializer specification (sections 23-36).
 *
 * The registry is self-contained so Part A can merge by prepending its own
 * disjoint entry table or by delegating to `lookup_class` when Part A does not
 * own a class. Each entry records the owning specification section, the
 * serialization capability kind, and an optional executable wire codec.
 * Unsupported or external layouts remain classified with no codec so callers
 * fail closed instead of guessing.
 */
namespace libuasset::plugin_part_b {

/** Default section for plugin Part B codec diagnostics. */
inline constexpr const char* GSection = "plugin-assets-part-b";

/** Serialization capability kind for one class entry. */
enum class Kind : std::uint32_t {
    unknown = 0,
    /** Documented package-native payload with an executable codec. */
    native_payload = 1,
    /** Full FStructuredArchive serializer (no independent native tail). */
    structured_archive = 2,
    /** Super/version stamp plus load fixup or migration only. */
    migration_fixup = 3,
    /** No package bytes; counting-memory/registry bookkeeping only. */
    registry_only = 4,
    /** Documented only at classification/contract level. */
    classification_only = 5,
    /** Payload frames an external/third-party codec (opaque bytes). */
    external_codec = 6,
    /** Historical branch retained only as a documented rejection/class. */
    historical_only = 7,
    /** Native payload documented with an opaque nested block boundary. */
    opaque_native = 8,
};

/** Capability flags exposed by classification. */
enum Capability : std::uint32_t {
    kCapNone = 0U,
    kCapNativePayload = 1U << 0U,
    kCapTaggedProperties = 1U << 1U,
    kCapFixup = 1U << 2U,
    kCapOpaqueBlock = 1U << 3U,
    kCapExternalCodec = 1U << 4U,
    kCapStructuredArchive = 1U << 5U,
    kCapRegistryOnly = 1U << 6U,
    kCapExecutableCodec = 1U << 7U,
    kCapCookPayload = 1U << 8U,
};

/** Executable wire codec identifiers. */
enum class Codec : std::uint32_t {
    none = 0,
    rigvm_link = 1,
    geometry_cache_track = 2,
    geometry_cache_track_streamable = 3,
    groom_cache = 4,
    destructible_mesh = 5,
    destructible_fracture_settings = 6,
    control_rig_compact_transform = 7,
    control_rig_limit_enabled = 8,
    control_rig_hierarchy_settings = 9,
    control_rig_metadata_header = 10,
    hierarchy_elements_info = 11,
    preferred_euler_angles = 12,
    control_rig_metadata_value = 13,
    script_properties = 14,
    mutable_streamable_block = 15,
    mutable_bulk_data = 16,
    ftg_material_soft_path = 17,
    pose_search_index_base = 18,
    acl_database_framing = 19,
    usd_cache_version = 20,
    compute_graph_header = 21,
    deformer_legacy_kernels = 22,
};

/** Registry entry for one documented class or supporting type. */
struct ClassEntry {
    /** Bare class or struct name (without path/module prefix). */
    std::string_view name;
    /** Specification section number (23 through 36). */
    std::uint32_t section = 0;
    /** Capability kind. */
    Kind kind = Kind::unknown;
    /** Executable codec, or none. */
    Codec codec = Codec::none;
    /** Capability flag bits. */
    std::uint32_t capabilities = 0;
};

/**
 * Returns the complete Part B registry table.
 *
 * @return Static read-only registry entries in declaration order.
 */
std::span<const ClassEntry> class_entries() noexcept;

/**
 * Resolves a dotted or package class path to a registry entry.
 *
 * The final path segment after '/' or '.' is matched exactly against the
 * registry; class names are case-sensitive as in the specification.
 *
 * @param class_path Dotted, package-qualified, or bare class path.
 * @return Matching entry or nullptr when unknown.
 */
const ClassEntry* lookup_class(std::string_view class_path) noexcept;

/** Decoded URigVMLink native payload (SourcePinPath, TargetPinPath). */
struct RigVMLink {
    FString source_pin_path;
    FString target_pin_path;
    std::size_t consumed = 0;
};

/** Decodes URigVMLink's two serialized FStrings. */
ValueResult<RigVMLink> decode_rigvm_link(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                         const char* section = GSection);
/** Encodes URigVMLink's two FStrings. */
ValueResult<std::vector<std::uint8_t>> encode_rigvm_link(bool byte_swapped, const RigVMLink& link,
                                                         const char* section = GSection);

/** One 4x4 matrix sample stored row-major as sixteen floats. */
struct MatrixSample {
    std::array<float, 16> values{};
};

/** Decoded UGeometryCacheTrack new-path payload. */
struct GeometryCacheTrack {
    std::vector<MatrixSample> matrix_samples;
    std::vector<float> matrix_sample_times;
    std::uint32_t num_materials = 0;
    std::size_t consumed = 0;
};

/** Decodes UGeometryCacheTrack: matrix samples, sample times, material count. */
ValueResult<GeometryCacheTrack> decode_geometry_cache_track(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section = GSection);
/** Encodes UGeometryCacheTrack in documented field order. */
ValueResult<std::vector<std::uint8_t>> encode_geometry_cache_track(bool byte_swapped,
                                                                   const GeometryCacheTrack& track,
                                                                   const char* section = GSection);

/** One FStreamedGeometryCacheChunk header plus decoded bulk metadata. */
struct GeometryTrackChunk {
    BulkRecordInfo bulk;
    std::int32_t data_size = 0;
    float first_frame = 0.0F;
    float last_frame = 0.0F;
};

/** One FGeometryCacheTrackSample. */
struct GeometryTrackSample {
    float sample_time = 0.0F;
    std::array<float, 6> bounding_box{}; // MinX, MinY, MinZ, MaxX, MaxY, MaxZ
    std::int32_t num_vertices = 0;
    std::int32_t num_indices = 0;
};

/** One FGeometryCacheTrackVisibilitySample. */
struct GeometryTrackVisibilitySample {
    float range_min = 0.0F;
    float range_max = 0.0F;
    bool visible = false;
};

/** Decoded UGeometryCacheTrackStreamable payload. */
struct GeometryCacheTrackStreamable {
    std::vector<GeometryTrackChunk> chunks;
    std::vector<GeometryTrackSample> samples;
    std::vector<GeometryTrackVisibilitySample> visibility_samples;
    std::size_t consumed = 0;
};

/** Decodes UGeometryCacheTrackStreamable outer framing (bulk payload external). */
ValueResult<GeometryCacheTrackStreamable>
decode_geometry_cache_track_streamable(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                       const char* section = GSection);
/** Encodes UGeometryCacheTrackStreamable framing with caller-supplied bulk metadata. */
ValueResult<std::vector<std::uint8_t>>
encode_geometry_cache_track_streamable(bool byte_swapped, const GeometryCacheTrackStreamable& track,
                                       const char* section = GSection);

/** One UGroomCache chunk (DataSize, FrameIndex, forced non-inline bulk record). */
struct GroomCacheChunk {
    std::int32_t data_size = 0;
    std::int32_t frame_index = 0;
    BulkRecordInfo bulk;
};

/** Decoded UGroomCache payload. */
struct GroomCache {
    std::vector<GroomCacheChunk> chunks;
    std::size_t consumed = 0;
};

/** Decodes UGroomCache count and chunk framing. */
ValueResult<GroomCache> decode_groom_cache(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                           const char* section = GSection);
/** Encodes UGroomCache count and chunk framing. */
ValueResult<std::vector<std::uint8_t>>
encode_groom_cache(bool byte_swapped, const GroomCache& cache, const char* section = GSection);

/** One length-prefixed raw blob (uint32 size followed by bytes). */
struct LengthPrefixedBlob {
    std::uint32_t size = 0;
    std::uint64_t offset = 0;
    std::uint32_t value = 0;
};

/** Decoded minimal external-format blob wrapper. */
struct BlobWrapper {
    LengthPrefixedBlob blobs[3];
    std::uint32_t blob_count = 0;
    std::size_t consumed = 0;
};

/** Decodes UDestructibleFractureSettings uint32-length raw blob framing. */
ValueResult<BlobWrapper> decode_destructible_fracture_settings(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const char* section = GSection);
/** Encodes UDestructibleFractureSettings with one raw blob. */
ValueResult<std::vector<std::uint8_t>>
encode_destructible_fracture_settings(bool byte_swapped, std::span<const std::uint8_t> raw,
                                      const char* section = GSection);

/** Decoded UDestructibleMesh load framing (name blob, asset blob, optional collision). */
struct DestructibleMeshFraming {
    LengthPrefixedBlob name_blob;
    LengthPrefixedBlob asset_blob;
    LengthPrefixedBlob collision_blob;
    bool has_collision_blob = false;
    std::size_t consumed = 0;
};

/** Decodes UDestructibleMesh load framing with optional collision-overlaps gate. */
ValueResult<DestructibleMeshFraming> decode_destructible_mesh(bool byte_swapped,
                                                              std::span<const std::uint8_t> bytes,
                                                              bool has_collision_overlaps,
                                                              const char* section = GSection);
/** Encodes canonical UDestructibleMesh save framing ("NO_APEX\0" and empty blobs). */
ValueResult<std::vector<std::uint8_t>>
encode_destructible_mesh_save(bool byte_swapped, bool has_collision_overlaps,
                              const char* section = GSection);

/** Decoded FRigCompactTransform plus any trailing fields consumed. */
struct CompactTransform {
    std::uint8_t state = 0;
    bool has_position = false;
    std::array<float, 3> position{};
    bool has_rotation = false;
    std::array<float, 4> rotation{}; // X, Y, Z, W
    bool has_scale = false;
    bool single_scale_x = false;
    std::array<float, 3> scale{};
    bool full_transform = false;
    std::array<double, 3> full_translation{};
    std::array<double, 4> full_rotation{}; // X, Y, Z, W
    std::array<double, 3> full_scale{};
    std::size_t consumed = 0;
};

/** Decodes FRigCompactTransform with compact and legacy full-transform gates. */
ValueResult<CompactTransform>
decode_control_rig_compact_transform(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                     bool store_compact_transforms, bool legacy_full_transform,
                                     bool double_precision = true, const char* section = GSection);
/** Encodes FRigCompactTransform selecting the canonical state byte. */
ValueResult<std::vector<std::uint8_t>>
encode_control_rig_compact_transform(bool byte_swapped, const CompactTransform& transform,
                                     bool store_compact_transforms, bool double_precision = true,
                                     const char* section = GSection);

/** Decoded FRigControlLimitEnabled. */
struct ControlLimitEnabled {
    bool minimum = false;
    bool maximum = false;
    std::size_t consumed = 0;
};

/** Decodes FRigControlLimitEnabled (two generic bools). */
ValueResult<ControlLimitEnabled>
decode_control_rig_limit_enabled(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                 const char* section = GSection);
/** Encodes FRigControlLimitEnabled (two generic bools). */
ValueResult<std::vector<std::uint8_t>>
encode_control_rig_limit_enabled(bool byte_swapped, const ControlLimitEnabled& limit,
                                 const char* section = GSection);

/** Decoded FRigHierarchySerializationSettings (nine fields). */
struct RigHierarchySettings {
    std::int32_t control_rig_version = 0;
    bool is_serializing_to_package = false;
    bool use_compressed_archive = false;
    bool store_compact_transforms = false;
    bool serialize_local_transform = false;
    bool serialize_global_transform = false;
    bool serialize_initial_transform = false;
    bool serialize_current_transform = false;
    std::int32_t serialization_phase = 0;
    std::size_t consumed = 0;
};

/** Decodes the full nine-field hierarchy settings record. */
ValueResult<RigHierarchySettings>
decode_control_rig_hierarchy_settings(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                      const char* section = GSection);
/** Encodes the full nine-field hierarchy settings record. */
ValueResult<std::vector<std::uint8_t>>
encode_control_rig_hierarchy_settings(bool byte_swapped, const RigHierarchySettings& settings,
                                      const char* section = GSection);

/** Decoded FRigBaseMetadata header; typed payload remains opaque. */
struct ControlMetadataHeader {
    NameRef name{};
    std::int32_t type = 0;
    std::uint64_t opaque_offset = 0;
    std::uint64_t opaque_size = 0;
    std::size_t consumed = 0;
};

/** Decodes metadata Name and int32 ERigMetadataType; trailing payload is opaque. */
ValueResult<ControlMetadataHeader>
decode_control_rig_metadata_header(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                   const char* section = GSection);
/** Encodes metadata Name and int32 ERigMetadataType header only. */
ValueResult<std::vector<std::uint8_t>>
encode_control_rig_metadata_header(bool byte_swapped, const ControlMetadataHeader& header,
                                   const char* section = GSection);

/** Decoded FRigHierarchyElementsInfo (seven counts + component count). */
struct HierarchyElementsInfo {
    std::array<std::uint32_t, 7>
        counts{}; // Bone, Reference, Socket, Null, Control, Curve, Connector
    std::uint32_t num_components = 0;
    std::size_t consumed = 0;
};

/** Decodes the eight-uint32 FRigHierarchyElementsInfo record. */
ValueResult<HierarchyElementsInfo>
decode_hierarchy_elements_info(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section = GSection);
/** Encodes the eight-uint32 FRigHierarchyElementsInfo record. */
ValueResult<std::vector<std::uint8_t>>
encode_hierarchy_elements_info(bool byte_swapped, const HierarchyElementsInfo& info,
                               const char* section = GSection);

/** Decoded FRigPreferredEulerAngles with LWC-controlled FVector widths. */
struct PreferredEulerAngles {
    NameRef rotation_order{};
    std::array<double, 3> current{};
    std::array<double, 3> initial{};
    std::size_t consumed = 0;
};

/** Decodes FRigPreferredEulerAngles (FName + FVector Current + FVector Initial). */
ValueResult<PreferredEulerAngles> decode_preferred_euler_angles(bool byte_swapped,
                                                                std::span<const std::uint8_t> bytes,
                                                                bool double_precision,
                                                                const char* section = GSection);
/** Encodes FRigPreferredEulerAngles with the supplied FVector width. */
ValueResult<std::vector<std::uint8_t>>
encode_preferred_euler_angles(bool byte_swapped, const PreferredEulerAngles& angles,
                              bool double_precision, const char* section = GSection);

/** Documented ERigMetadataType ordinal classification. */
enum class MetadataType : std::int32_t {
    bool_scalar = 0,
    bool_array = 1,
    float_scalar = 2,
    float_array = 3,
    int32_scalar = 4,
    int32_array = 5,
    name_scalar = 6,
    name_array = 7,
    vector_scalar = 8,
    vector_array = 9,
    rotator_scalar = 10,
    rotator_array = 11,
    quat_scalar = 12,
    quat_array = 13,
    transform_scalar = 14,
    transform_array = 15,
    linear_color_scalar = 16,
    linear_color_array = 17,
    element_key_scalar = 18,
    element_key_array = 19,
};

/** Decoded one scalar metadata value for typed scalar variants. */
struct MetadataScalarValue {
    bool boolean = false;
    float float32 = 0.0F;
    std::int32_t int32_value = 0;
    NameRef name{};
    std::array<double, 3> vector{};
    std::array<double, 3> rotator{};    // Pitch, Yaw, Roll
    std::array<double, 4> quat{};       // X, Y, Z, W
    std::array<double, 10> transform{}; // Quat(4), Translation(3), Scale3D(3)
    std::array<float, 4> linear_color{};
    std::size_t consumed = 0;
};

/** Decodes one scalar metadata payload for a known-width ERigMetadataType. */
ValueResult<MetadataScalarValue> decode_metadata_scalar(bool byte_swapped, MetadataType type,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool double_precision,
                                                        const char* section = GSection);
/** Encodes one scalar metadata payload for a known-width ERigMetadataType. */
ValueResult<std::vector<std::uint8_t>> encode_metadata_scalar(bool byte_swapped, MetadataType type,
                                                              const MetadataScalarValue& value,
                                                              bool double_precision,
                                                              const char* section = GSection);

/** Decoded array metadata payload for the array ERigMetadataType variants. */
struct MetadataArrayValue {
    std::vector<MetadataScalarValue> elements;
    std::size_t consumed = 0;
};

/** Decodes one array metadata payload (int32 count + typed elements). */
ValueResult<MetadataArrayValue> decode_metadata_array(bool byte_swapped, MetadataType type,
                                                      std::span<const std::uint8_t> bytes,
                                                      bool double_precision,
                                                      const char* section = GSection);
/** Encodes one array metadata payload (int32 count + typed elements). */
ValueResult<std::vector<std::uint8_t>> encode_metadata_array(bool byte_swapped, MetadataType type,
                                                             const MetadataArrayValue& value,
                                                             bool double_precision,
                                                             const char* section = GSection);

/** Decoded FFieldPath record (path names + optional owner package index). */
struct FieldPathRecord {
    std::vector<NameRef> path;
    std::int32_t owner_index = 0;
    bool has_owner = false;
    std::size_t consumed = 0;
};

/** Decodes one FFieldPath with the owner-presence gate. */
ValueResult<FieldPathRecord> decode_field_path(bool byte_swapped,
                                               std::span<const std::uint8_t> bytes,
                                               bool has_owner_gate, const char* section = GSection);
/** Encodes one FFieldPath with the owner-presence gate. */
ValueResult<std::vector<std::uint8_t>> encode_field_path(bool byte_swapped,
                                                         const FieldPathRecord& field,
                                                         bool has_owner_gate,
                                                         const char* section = GSection);

/** Decoded UScriptBlueprintGeneratedClass ScriptProperties array. */
struct ScriptProperties {
    std::vector<FieldPathRecord> properties;
    std::size_t consumed = 0;
};

/** Decodes TArray<TFieldPath<FProperty>> for ScriptProperties. */
ValueResult<ScriptProperties> decode_script_properties(bool byte_swapped,
                                                       std::span<const std::uint8_t> bytes,
                                                       bool has_owner_gate,
                                                       const char* section = GSection);
/** Encodes TArray<TFieldPath<FProperty>> for ScriptProperties. */
ValueResult<std::vector<std::uint8_t>> encode_script_properties(bool byte_swapped,
                                                                const ScriptProperties& properties,
                                                                bool has_owner_gate,
                                                                const char* section = GSection);

/** Decoded FMutableStreamableBlock (uint32 FileId, uint16 Flags, uint64 Offset). */
struct MutableStreamableBlock {
    std::uint32_t file_id = 0;
    std::uint16_t flags = 0;
    std::uint16_t reserved_padding = 0; // packed 16-byte record alignment padding
    std::uint64_t offset = 0;
    std::size_t consumed = 0;
};

/** Decodes one 16-byte FMutableStreamableBlock record. */
ValueResult<MutableStreamableBlock>
decode_mutable_streamable_block(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                const char* section = GSection);
/** Encodes one 16-byte FMutableStreamableBlock record. */
ValueResult<std::vector<std::uint8_t>>
encode_mutable_streamable_block(bool byte_swapped, const MutableStreamableBlock& block,
                                const char* section = GSection);

/** Decoded FModelStreamableBulkData framing. */
struct MutableStreamableBulkData {
    std::vector<std::pair<std::uint32_t, MutableStreamableBlock>> streamables;
    std::vector<BulkRecordInfo> bulk_datas;
    bool cooked = false;
    std::size_t consumed = 0;
};

/** Decodes FModelStreamableBulkData framing with the caller's cooked gate. */
ValueResult<MutableStreamableBulkData>
decode_mutable_streamable_bulk_data(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                    bool cooked, const char* section = GSection);
/** Encodes FModelStreamableBulkData framing with the caller's cooked gate. */
ValueResult<std::vector<std::uint8_t>>
encode_mutable_streamable_bulk_data(bool byte_swapped, const MutableStreamableBulkData& data,
                                    const char* section = GSection);

/** Decoded current-form direct FSoftObjectPath (top-level path + subpath). */
struct DirectSoftObjectPath {
    NameRef package_name{};
    NameRef asset_name{};
    std::string sub_path; // UTF-8 bytes from FUtf8String
    std::size_t consumed = 0;
};

/** Decodes current direct FSoftObjectPath form (no historical table gates). */
ValueResult<DirectSoftObjectPath>
decode_direct_soft_object_path(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section = GSection);
/** Encodes current direct FSoftObjectPath form. */
ValueResult<std::vector<std::uint8_t>>
encode_direct_soft_object_path(bool byte_swapped, const DirectSoftObjectPath& path,
                               const char* section = GSection);
/** Decodes FTG_Material's FSoftObjectPath AssetPath. */
ValueResult<DirectSoftObjectPath> decode_ftg_material(bool byte_swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      const char* section = GSection);
/** Encodes FTG_Material's FSoftObjectPath AssetPath. */
ValueResult<std::vector<std::uint8_t>> encode_ftg_material(bool byte_swapped,
                                                           const DirectSoftObjectPath& path,
                                                           const char* section = GSection);

/** Sparse int32 map used by FSearchIndex. */
struct SparseIntMap {
    std::int32_t max_key = 0;
    std::int32_t max_value = 0;
    std::int32_t delta_key_value = 0;
    std::vector<std::int32_t> values;
};

/** FPoseMetadata 14-byte wire record. */
struct PoseMetadata {
    std::uint32_t value_offset = 0;
    std::uint32_t asset_index = 0;
    bool in_block_transition = false;
    std::uint16_t cost_addend = 0; // raw FFloat16 bits
};

/** FSearchIndexAsset 44-byte wire record. */
struct SearchIndexAsset {
    std::int32_t source_asset_idx = 0;
    bool mirrored = false;
    bool looping = false;
    bool disable_reselection = false;
    std::int32_t permutation_idx = 0;
    float blend_parameter_x = 0.0F;
    float blend_parameter_y = 0.0F;
    std::int32_t first_pose_idx = 0;
    std::int32_t first_sample_idx = 0;
    std::int32_t last_sample_idx = 0;
    float to_real_time_factor = 0.0F;
};

/** FSearchIndex EventData entry: FGameplayTag FName + pose index array. */
struct SearchIndexEvent {
    NameRef tag{};
    std::vector<std::int32_t> pose_indices;
};

/** Decoded FSearchIndex base wire (through MinCostAddend and optional Stats). */
struct PoseSearchIndexBase {
    std::vector<float> values;
    SparseIntMap values_to_pose_indexes;
    std::vector<PoseMetadata> pose_metadata;
    bool any_block_transition = false;
    std::vector<SearchIndexAsset> assets;
    std::vector<SearchIndexEvent> events;
    float min_cost_addend = 0.0F;
    bool has_editor_stats = false;
    std::array<float, 4> editor_stats{};
    std::size_t consumed = 0;
};

/** Decodes FSearchIndex base framing; extension/KDTree remains opaque trailing input. */
ValueResult<PoseSearchIndexBase> decode_pose_search_index_base(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               bool include_editor_stats,
                                                               const char* section = GSection);
/** Encodes FSearchIndex base framing (through MinCostAddend/Stats). */
ValueResult<std::vector<std::uint8_t>>
encode_pose_search_index_base(bool byte_swapped, const PoseSearchIndexBase& index,
                              const char* section = GSection);

/** Decoded UAnimationCompressionLibraryDatabase framing. */
struct AclDatabaseFraming {
    bool cooked = false;
    bool has_bulk_record = false;
    BulkRecordInfo bulk;
    std::size_t consumed = 0;
};

/** Decodes ACL database bool + cooked bulk metadata (clip bytes external). */
ValueResult<AclDatabaseFraming> decode_acl_database_framing(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section = GSection);
/** Encodes ACL database bool + optional cooked bulk metadata. */
ValueResult<std::vector<std::uint8_t>>
encode_acl_database_framing(bool byte_swapped, const AclDatabaseFraming& framing,
                            const char* section = GSection);

/** Decoded UUsdAssetCache2 version prefix. */
struct UsdCacheVersion {
    std::int32_t version = 0;
    std::size_t consumed = 0;
};

/** Decodes int32 cache version, ensuring it does not exceed current (1). */
ValueResult<UsdCacheVersion> decode_usd_cache_version(bool byte_swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      const char* section = GSection);
/** Encodes the current int32 cache version (1). */
ValueResult<std::vector<std::uint8_t>> encode_usd_cache_version(bool byte_swapped,
                                                                const char* section = GSection);

/** Decoded UComputeGraph kernel-resource count framing. */
struct ComputeGraphHeader {
    std::int32_t kernel_resource_count = 0;
    std::size_t consumed = 0;
};

/** Decodes int32 UComputeGraph kernel-resource count. */
ValueResult<ComputeGraphHeader> decode_compute_graph_header(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section = GSection);
/** Encodes int32 UComputeGraph kernel-resource count. */
ValueResult<std::vector<std::uint8_t>> encode_compute_graph_header(bool byte_swapped,
                                                                   const ComputeGraphHeader& header,
                                                                   const char* section = GSection);

/** Decoded UOptimusDeformer legacy pre-SwitchToMeshDeformerBase kernel framing. */
struct DeformerLegacyKernels {
    std::int32_t num_kernels = 0;
    std::vector<std::int32_t> resources_per_kernel;
    std::size_t consumed = 0;
};

/** Decodes legacy NumKernels + per-kernel NumResources (non-zero rejected). */
ValueResult<DeformerLegacyKernels>
decode_deformer_legacy_kernels(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section = GSection);
/** Encodes legacy NumKernels + per-kernel NumResources (must be zero). */
ValueResult<std::vector<std::uint8_t>>
encode_deformer_legacy_kernels(bool byte_swapped, const DeformerLegacyKernels& kernels,
                               const char* section = GSection);

} // namespace libuasset::plugin_part_b

#endif /* LIBUASSET_ASSETS_PLUGIN_ASSET_SERIALIZERS_PART_B_H */
