// SPDX-License-Identifier: MPL-2.0

#include "assets/plugin_asset_serializers_part_b.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

#include "format/binary_io.h"

namespace libuasset::plugin_part_b {
namespace {

constexpr std::uint32_t GNativeExecutable = kCapNativePayload | kCapExecutableCodec;
constexpr std::uint32_t GNativeOpaque = kCapNativePayload | kCapOpaqueBlock;
constexpr std::uint32_t GFixupTagged = kCapTaggedProperties | kCapFixup;
constexpr std::uint32_t GFixupOnly = kCapFixup;
constexpr std::uint32_t GStructured = kCapStructuredArchive | kCapTaggedProperties;
constexpr std::uint32_t GRegistry = kCapRegistryOnly;
constexpr std::uint32_t GClassOnly = kCapNone;
constexpr std::uint32_t GExternal = kCapNativePayload | kCapOpaqueBlock | kCapExternalCodec;

constexpr ClassEntry E(std::string_view name, std::uint32_t section, Kind kind, Codec codec,
                       std::uint32_t capabilities) noexcept {
    return ClassEntry{name, section, kind, codec, capabilities};
}

constexpr ClassEntry GEntries[] = {
    // 23.1 RigVM
    E("URigVM", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("URigVMBlueprintGeneratedClass", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("URigVMHost", 23, Kind::migration_fixup, Codec::none, GFixupOnly),
    E("URigVMNativized", 23, Kind::classification_only, Codec::none, GClassOnly),
    E("UDataAssetLink", 23, Kind::migration_fixup, Codec::none, GFixupOnly),
    E("UNameSpacedUserData", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URigVMMemoryStorageGeneratorClass", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("URigVMEdGraph", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URigVMLink", 23, Kind::native_payload, Codec::rigvm_link, GNativeExecutable),
    E("URigVMNode", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URigVMPin", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 23.2 GeometryCache
    E("UGeometryCache", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UGeometryCacheTrack", 23, Kind::native_payload, Codec::geometry_cache_track,
      GNativeExecutable),
    E("UGeometryCacheTrackStreamable", 23, Kind::native_payload,
      Codec::geometry_cache_track_streamable, GNativeExecutable | kCapOpaqueBlock),
    E("UMovieSceneGeometryCacheSection", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 23.3 HairStrands
    E("UGroomAsset", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UGroomBindingAsset", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UGroomCache", 23, Kind::native_payload, Codec::groom_cache,
      GNativeExecutable | kCapOpaqueBlock),
    // 23.4 Apex
    E("UDestructibleMesh", 23, Kind::native_payload, Codec::destructible_mesh,
      GNativeExecutable | kCapOpaqueBlock),
    E("UDestructibleFractureSettings", 23, Kind::native_payload,
      Codec::destructible_fracture_settings, GNativeExecutable | kCapExternalCodec),
    E("UDestructibleComponent", 23, Kind::migration_fixup, Codec::none, GFixupOnly),
    // 23.5 USDCore
    E("UUsdAssetCache2", 23, Kind::opaque_native, Codec::usd_cache_version,
      GNativeOpaque | kCapExecutableCodec),
    E("UUsdAssetCache", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UUsdAssetCache3", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    // 23.6 Compute / MetaSound / Sound
    E("UComputeGraph", 23, Kind::opaque_native, Codec::compute_graph_header,
      GNativeOpaque | kCapExecutableCodec),
    E("UMetaSoundPatch", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMetaSoundSource", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("USoundMod", 23, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("USoundNodeModPlayer", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAudioImpulseResponse", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USoundSimple", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USoundscapePalette", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USoundscapeColor", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UWaveTableBank", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USoundModulationPatch", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 23.7 InstancedActors
    E("AInstancedActorsManager", 23, Kind::structured_archive, Codec::none, GStructured),
    // 23.8 GoogleARCore
    E("UGoogleARCoreAugmentedImageDatabase", 23, Kind::external_codec, Codec::none, GExternal),
    // 23.9 FusionPatch
    E("UFusionPatch", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 23.10 ReplicationGraph
    E("UReplicationGraph", 23, Kind::registry_only, Codec::none, GRegistry),
    E("UNetReplicationGraphConnection", 23, Kind::registry_only, Codec::none, GRegistry),
    E("UReplicationGraphNode", 23, Kind::registry_only, Codec::none, GRegistry),
    E("UReplicationGraphNode_ActorList", 23, Kind::registry_only, Codec::none, GRegistry),
    E("UReplicationGraphNode_ActorListFrequencyBuckets", 23, Kind::registry_only, Codec::none,
      GRegistry),
    E("UReplicationGraphNode_GridSpatialization2D", 23, Kind::registry_only, Codec::none,
      GRegistry),
    E("UReplicationGraphNode_TearOff_ForConnection", 23, Kind::registry_only, Codec::none,
      GRegistry),
    // 23.11 Other Runtime U/A classification table
    E("UCommonLoadGuard", 23, Kind::migration_fixup, Codec::none, GFixupOnly),
    E("UCommonNumericTextBlock", 23, Kind::migration_fixup, Codec::none, GFixupOnly),
    E("UCommonActionWidget", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCommonRichTextBlock", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCommonTextBlock", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UGameplayAbility", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("AGameplayCueNotify_Actor", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UGameplayCueNotify_Static", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAbilitySystemComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UK2Node_GameplayCueEvent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMassVisualizationTrait", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USmartObjectZoneAnnotations", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMVVMBlueprintView", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMVVMBlueprintViewConversionFunction", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USmartObjectComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("USmartObjectDefinition", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UStateTreeEditorData", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UStateTree", 23, Kind::structured_archive, Codec::none, GStructured | kCapFixup),
    E("UZoneShapeComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UDisplayClusterICVFXCameraComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UDisplayClusterPreviewShareComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UDisplayClusterScreenComponent", 23, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UDisplayClusterConfigurationClusterNode", 23, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    E("UDisplayClusterConfigurationData_Base", 23, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    // 24 MovieScene (Super + fixups/stamps only)
    E("UMovieSceneCinePrestreamingSection", 24, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMoviePipelineExecutorJob", 24, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMovieGraphSetCVarValueNode", 24, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMovieGraphConditionGroupQuery_ComponentTagName", 24, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    E("UMovieGraphConditionGroupQuery_ComponentType", 24, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    E("UMovieGraphQuickRenderModeSettings", 24, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 25 Mutable
    E("UCustomizableObject", 25, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UModelStreamableData", 25, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UCustomizableObjectInstance", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNode", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNodeMacroInstance", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNodeObject", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNodeMaterial", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNodeTexture", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectNodeMesh", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UCustomizableObjectMacroLibrary", 25, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("FMutableStreamableBlock", 25, Kind::native_payload, Codec::mutable_streamable_block,
      GNativeExecutable),
    E("FModelStreamableBulkData", 25, Kind::native_payload, Codec::mutable_bulk_data,
      GNativeExecutable | kCapOpaqueBlock),
    // 26 TextureGraph
    E("UTG_Node", 26, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UTG_Graph", 26, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UTG_Pin", 26, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UTextureGraphBase", 26, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UTG_Expression", 26, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("FTG_Var", 26, Kind::classification_only, Codec::none, GClassOnly),
    E("FTG_Material", 26, Kind::native_payload, Codec::ftg_material_soft_path, GNativeExecutable),
    E("FTG_Variant", 26, Kind::classification_only, Codec::none, GClassOnly),
    // 27 ScriptPlugin
    E("UScriptBlueprintGeneratedClass", 27, Kind::native_payload, Codec::script_properties,
      GNativeExecutable | kCapTaggedProperties),
    // 29 ControlRig
    E("URigHierarchy", 29, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("FRigBaseElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigTransformElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigSingleParentElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigMultiParentElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigBoneElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigControlElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigCurveElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigReferenceElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigConnectorElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigSocketElement", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigHierarchyElementsInfo", 29, Kind::native_payload, Codec::hierarchy_elements_info,
      GNativeExecutable),
    E("FRigCompactTransform", 29, Kind::native_payload, Codec::control_rig_compact_transform,
      GNativeExecutable),
    E("FRigComputedTransform", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigTransformDirtyState", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigLocalAndGlobalTransform", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigCurrentAndInitialTransform", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FControlSettingsTopology", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FControlSettingsData", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigControlLimitEnabled", 29, Kind::native_payload, Codec::control_rig_limit_enabled,
      GNativeExecutable),
    E("FRigControlShapeData", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigPreferredEulerAngles", 29, Kind::native_payload, Codec::preferred_euler_angles,
      GNativeExecutable),
    E("FRigConnectorSettings", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigSocketSettings", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigBaseMetadata", 29, Kind::native_payload, Codec::control_rig_metadata_header,
      GNativeExecutable | kCapOpaqueBlock),
    E("FRigHierarchyMetadataStorage", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FMetadataStorage", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FRigHierarchySerializationSettings", 29, Kind::native_payload,
      Codec::control_rig_hierarchy_settings, GNativeExecutable),
    E("FSampleTrackHost", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FSampleTrackContainer", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("FSampleTrackBase", 29, Kind::classification_only, Codec::none, GClassOnly),
    E("UControlRig", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UControlRigBlueprintGeneratedClass", 29, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UControlRigRuntimeAsset", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UControlRigShapeLibraryLink", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UModularRig", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("AControlRigControlActor", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UControlRigComponent", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UControlRigTestData", 29, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UMovieSceneControlRigParameterSection", 29, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    E("URigHierarchyController", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UControlRigReplay", 29, Kind::migration_fixup, Codec::none, GFixupOnly),
    E("UControlRigBlueprint", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAnimGraphNode_ControlRig", 29, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("IControlRigEditorAssetInterface", 29, Kind::migration_fixup, Codec::none, GFixupOnly),
    // 30 IKRig
    E("UIKRigDefinition", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UIKRetargeter", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URetargetChainSettings", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URetargetRootSettings", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UPinBoneOp", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAnimGraphNode_IKRig", 30, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 31 DeformerGraph
    E("UOptimusDeformer", 31, Kind::opaque_native, Codec::deformer_legacy_kernels,
      GNativeOpaque | kCapExecutableCodec),
    E("UOptimusNode", 31, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UOptimusNode_DataInterface", 31, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UOptimusNode_CustomComputeKernel", 31, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UOptimusComputeGraph", 31, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 32 MLDeformer
    E("UMLDeformerAsset", 32, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMLDeformerModel", 32, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMLDeformerMorphModel", 32, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("UMLDeformerMorphModelInputInfo", 32, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UNeuralMorphModel", 32, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UNearestNeighborModel", 32, Kind::migration_fixup, Codec::none, GFixupTagged),
    // 33 LiveLink / LiveLinkHub
    E("ULiveLinkComponentController", 33, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("ULiveLinkTransformAxisSwitchPreProcessor", 33, Kind::migration_fixup, Codec::none,
      GFixupTagged),
    E("ULiveLinkPreviewController", 33, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UMovieSceneLiveLinkSection", 33, Kind::opaque_native, Codec::none, GNativeOpaque),
    E("ULiveLinkUAssetRecording", 33, Kind::external_codec, Codec::none, GExternal),
    E("FLiveLinkHubBulkData", 33, Kind::external_codec, Codec::none, GExternal),
    // 34 BlendStack / MotionWarping / ACL
    E("UAnimGraphNode_BlendStack", 34, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAnimGraphNode_BlendStack_Base", 34, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("URootMotionModifier_Warp", 34, Kind::migration_fixup, Codec::none, GFixupTagged),
    E("UAnimationCompressionLibraryDatabase", 34, Kind::external_codec, Codec::acl_database_framing,
      GExternal | kCapCookPayload | kCapExecutableCodec),
    // 35 GeneSplicer / RigLogic
    E("UGenePoolAsset", 35, Kind::external_codec, Codec::none, GExternal),
    E("URegionAffiliationAsset", 35, Kind::external_codec, Codec::none, GExternal),
    E("UDNAAsset", 35, Kind::external_codec, Codec::none, GExternal | kCapCookPayload),
    E("UDNA", 35, Kind::external_codec, Codec::none, GExternal | kCapCookPayload),
    // 36 PoseSearch
    E("UPoseSearchDatabase", 36, Kind::structured_archive, Codec::none,
      GStructured | kCapCookPayload),
    E("FPoseSearchDatabaseAnimationAsset", 36, Kind::structured_archive, Codec::none,
      GStructured | kCapCookPayload),
    E("FSearchIndex", 36, Kind::native_payload, Codec::pose_search_index_base,
      GNativeExecutable | kCapOpaqueBlock),
    E("FMotionMatchingBlueprintBlendSettings", 36, Kind::migration_fixup, Codec::none, GFixupOnly),
};

Error codec_error(ErrorCategory category, std::string message, std::uint64_t offset,
                  const char* section) {
    Error error = make_error(category, std::move(message), section != nullptr ? section : GSection);
    error.offset = offset;
    error.has_offset = true;
    return error;
}

Error reader_failure(const Status& status, std::uint64_t offset, const char* section,
                     std::string_view field) {
    if (!status) {
        Error error = status.error();
        if (error.section.empty() && section != nullptr) {
            error.section = section;
        }
        if (error.message.empty()) {
            error.message = std::string("Truncated or invalid ") + std::string(field);
        }
        error.offset = offset;
        error.has_offset = true;
        return error;
    }
    return codec_error(ErrorCategory::malformed_structure, "Invalid field", offset, section);
}

std::uint64_t current_offset(const BinaryReader& reader) noexcept {
    return reader.position();
}

ValueResult<std::int32_t> read_count(BinaryReader& reader, const char* section,
                                     std::string_view field, std::size_t min_item_bytes) {
    std::int32_t count = 0;
    const Status status = reader.read_i32(count);
    if (!status) {
        return std::unexpected(reader_failure(status, current_offset(reader), section, field));
    }
    if (count < 0) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           std::string(field) + " count is negative",
                                           current_offset(reader), section));
    }
    if (min_item_bytes != 0U &&
        static_cast<std::uint64_t>(count) >
            reader.remaining() / static_cast<std::uint64_t>(min_item_bytes)) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           std::string(field) + " count exceeds input bounds",
                                           current_offset(reader), section));
    }
    return count;
}

ValueResult<FString> read_fstring_field(BinaryReader& reader, const char* section,
                                        std::string_view field) {
    const std::uint64_t before = reader.position();
    const ValueResult<FString> value = reader.read_fstring(ParseLimits{});
    if (!value) {
        // Preserve the archive error category but attach section/offset.
        Error error = value.error();
        if (error.section.empty() && section != nullptr) {
            error.section = section;
        }
        error.offset = before;
        error.has_offset = true;
        if (error.message.empty()) {
            error.message = std::string("Invalid FString for ") + std::string(field);
        }
        return std::unexpected(error);
    }
    return value;
}

Status write_int32_count(BinaryWriter& writer, std::size_t count, const char* section,
                         std::string_view field) {
    if (count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                           std::string(field) + " count exceeds int32",
                                           writer.size(), section));
    }
    writer.write_i32(static_cast<std::int32_t>(count));
    return {};
}

ValueResult<std::size_t> read_bulk_field(BinaryReader& reader, std::span<const std::uint8_t> bytes,
                                         bool byte_swapped, BulkRecordInfo& out,
                                         const char* section) {
    const std::size_t offset = static_cast<std::size_t>(reader.position());
    ValueResult<std::size_t> decoded = decode_bulk_record(bytes.subspan(offset), byte_swapped, out);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const Status skipped = reader.skip(*decoded);
    if (!skipped) {
        return std::unexpected(reader_failure(skipped, offset, section, "bulk record"));
    }
    return decoded;
}

Status write_bulk_field(BinaryWriter& writer, const BulkRecordInfo& bulk, bool byte_swapped,
                        const char* section) {
    ValueResult<std::vector<std::uint8_t>> encoded = encode_bulk_record(bulk, byte_swapped);
    if (!encoded) {
        Error error = encoded.error();
        if (error.section.empty() && section != nullptr) {
            error.section = section;
        }
        return std::unexpected(std::move(error));
    }
    writer.write_bytes(*encoded);
    return {};
}

ValueResult<BinaryReader> make_reader(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                      const char* section) {
    if (bytes.data() == nullptr && !bytes.empty()) {
        return std::unexpected(
            codec_error(ErrorCategory::invalid_argument, "Input bytes are required", 0, section));
    }
    return BinaryReader(bytes, byte_swapped);
}

} // namespace

std::span<const ClassEntry> class_entries() noexcept {
    return std::span<const ClassEntry>(GEntries, std::size(GEntries));
}

const ClassEntry* lookup_class(std::string_view class_path) noexcept {
    if (class_path.empty()) {
        return nullptr;
    }
    // Entry names carry U/A/I/F class prefixes; bare input may keep a leading I
    // that belongs to the class name itself (e.g. IKRigDefinition), so only
    // strip prefix letters from input when comparing against prefixed entries.
    const auto strip = [](std::string_view value,
                          bool include_interface) noexcept -> std::string_view {
        const bool is_prefix = value[0] == 'U' || value[0] == 'A' || value[0] == 'F' ||
                               (include_interface && value[0] == 'I');
        if (value.size() > 1U && is_prefix && value[1] >= 'A' && value[1] <= 'Z') {
            return value.substr(1U);
        }
        return value;
    };
    const std::size_t separator = class_path.find_last_of("/.");
    const std::string_view bare =
        separator == std::string_view::npos ? class_path : class_path.substr(separator + 1U);
    if (bare.empty()) {
        return nullptr;
    }
    const std::string_view bare_stem = strip(bare, false);
    for (const ClassEntry& entry : GEntries) {
        if (entry.name == bare || strip(entry.name, true) == bare_stem) {
            return &entry;
        }
    }
    // Mutable editor-node family: 13 CustomizableObjectNode* / MacroLibrary
    // classes share one Super/version/fixup contract.
    if (bare_stem.starts_with("CustomizableObjectNode") ||
        bare_stem == "CustomizableObjectMacroLibrary") {
        static constexpr ClassEntry kMutableNode{"UCustomizableObjectNode*", 25,
                                                 Kind::migration_fixup, Codec::none, GFixupTagged};
        return &kMutableNode;
    }
    return nullptr;
}

namespace {

template <typename Value>
Status read_float_or_double(BinaryReader& reader, bool as_double, Value& out) {
    if (as_double) {
        return reader.read_f64(out);
    }
    float value = 0.0F;
    const Status status = reader.read_f32(value);
    if (status) {
        out = static_cast<Value>(value);
    }
    return status;
}

template <typename Value>
void write_float_or_double(BinaryWriter& writer, bool as_double, Value in) {
    if (as_double) {
        writer.write_f64(static_cast<double>(in));
    } else {
        writer.write_f32(static_cast<float>(in));
    }
}

bool read_transform_fields(BinaryReader& reader, bool double_precision,
                           std::array<double, 4>& rotation, std::array<double, 3>& translation,
                           std::array<double, 3>& scale) {
    // FTransform archive order: Rotation (FQuat), Translation (FVector), Scale3D (FVector).
    bool ok = true;
    for (double& value : rotation) {
        ok = ok && read_float_or_double(reader, double_precision, value).has_value();
    }
    for (double& value : translation) {
        ok = ok && read_float_or_double(reader, double_precision, value).has_value();
    }
    for (double& value : scale) {
        ok = ok && read_float_or_double(reader, double_precision, value).has_value();
    }
    return ok;
}

void write_transform_fields(BinaryWriter& writer, bool double_precision,
                            const std::array<double, 4>& rotation,
                            const std::array<double, 3>& translation,
                            const std::array<double, 3>& scale) {
    for (const double value : rotation) {
        write_float_or_double(writer, double_precision, value);
    }
    for (const double value : translation) {
        write_float_or_double(writer, double_precision, value);
    }
    for (const double value : scale) {
        write_float_or_double(writer, double_precision, value);
    }
}

ValueResult<std::string> read_utf8_compact(BinaryReader& reader, const char* section,
                                           std::string_view field) {
    const std::uint64_t before = current_offset(reader);
    std::int32_t length = 0;
    const Status length_status = reader.read_i32(length);
    if (!length_status) {
        return std::unexpected(reader_failure(length_status, before, section, field));
    }
    if (length < 0 || static_cast<std::uint64_t>(length) > reader.remaining()) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           std::string(field) + " length out of bounds", before,
                                           section));
    }
    ValueResult<std::span<const std::uint8_t>> bytes =
        reader.read_span(static_cast<std::uint64_t>(length));
    if (!bytes) {
        Error error = bytes.error();
        if (error.section.empty() && section != nullptr) {
            error.section = section;
        }
        error.offset = before;
        error.has_offset = true;
        if (error.message.empty()) {
            error.message = std::string(field) + " truncated";
        }
        return std::unexpected(std::move(error));
    }
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

Status write_utf8_compact(BinaryWriter& writer, std::string_view text, const char* section,
                          std::string_view field) {
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                           std::string(field) + " exceeds int32 length",
                                           writer.size(), section));
    }
    writer.write_i32(static_cast<std::int32_t>(text.size()));
    writer.write_bytes(text);
    return {};
}

} // namespace

ValueResult<RigVMLink> decode_rigvm_link(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                         const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<FString> source = read_fstring_field(reader, sec, "SourcePinPath");
    if (!source) {
        return std::unexpected(source.error());
    }
    ValueResult<FString> target = read_fstring_field(reader, sec, "TargetPinPath");
    if (!target) {
        return std::unexpected(target.error());
    }
    RigVMLink link;
    link.source_pin_path = std::move(*source);
    link.target_pin_path = std::move(*target);
    link.consumed = static_cast<std::size_t>(reader.position());
    return link;
}

ValueResult<std::vector<std::uint8_t>> encode_rigvm_link(bool byte_swapped, const RigVMLink& link,
                                                         const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    const Status source = writer.write_fstring(link.source_pin_path);
    if (!source) {
        return std::unexpected(source.error());
    }
    const Status target = writer.write_fstring(link.target_pin_path);
    if (!target) {
        return std::unexpected(target.error());
    }
    return writer.take_bytes();
}

ValueResult<GeometryCacheTrack> decode_geometry_cache_track(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> sample_count = read_count(reader, sec, "MatrixSamples", 64U);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }
    GeometryCacheTrack track;
    track.matrix_samples.reserve(static_cast<std::size_t>(*sample_count));
    for (std::int32_t i = 0; i < *sample_count; ++i) {
        MatrixSample sample;
        for (float& value : sample.values) {
            const Status status = reader.read_f32(value);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, current_offset(reader), sec, "MatrixSamples"));
            }
        }
        track.matrix_samples.push_back(sample);
    }
    ValueResult<std::int32_t> time_count = read_count(reader, sec, "MatrixSampleTimes", 4U);
    if (!time_count) {
        return std::unexpected(time_count.error());
    }
    track.matrix_sample_times.reserve(static_cast<std::size_t>(*time_count));
    for (std::int32_t i = 0; i < *time_count; ++i) {
        float time = 0.0F;
        const Status status = reader.read_f32(time);
        if (!status) {
            return std::unexpected(
                reader_failure(status, current_offset(reader), sec, "MatrixSampleTimes"));
        }
        track.matrix_sample_times.push_back(time);
    }
    const Status materials = reader.read_u32(track.num_materials);
    if (!materials) {
        return std::unexpected(
            reader_failure(materials, current_offset(reader), sec, "NumMaterials"));
    }
    track.consumed = static_cast<std::size_t>(reader.position());
    return track;
}

ValueResult<std::vector<std::uint8_t>> encode_geometry_cache_track(bool byte_swapped,
                                                                   const GeometryCacheTrack& track,
                                                                   const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status sample_status =
        write_int32_count(writer, track.matrix_samples.size(), sec, "MatrixSamples");
    if (!sample_status) {
        return std::unexpected(sample_status.error());
    }
    for (const MatrixSample& sample : track.matrix_samples) {
        for (const float value : sample.values) {
            writer.write_f32(value);
        }
    }
    const Status time_status =
        write_int32_count(writer, track.matrix_sample_times.size(), sec, "MatrixSampleTimes");
    if (!time_status) {
        return std::unexpected(time_status.error());
    }
    for (const float time : track.matrix_sample_times) {
        writer.write_f32(time);
    }
    writer.write_u32(track.num_materials);
    return writer.take_bytes();
}

ValueResult<GeometryCacheTrackStreamable>
decode_geometry_cache_track_streamable(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                       const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> chunk_count = read_count(reader, sec, "NumChunks", 0U);
    if (!chunk_count) {
        return std::unexpected(chunk_count.error());
    }
    GeometryCacheTrackStreamable track;
    track.chunks.reserve(static_cast<std::size_t>(*chunk_count));
    for (std::int32_t i = 0; i < *chunk_count; ++i) {
        GeometryTrackChunk chunk;
        const std::uint64_t before = current_offset(reader);
        ValueResult<std::size_t> bulk_size =
            read_bulk_field(reader, bytes, byte_swapped, chunk.bulk, sec);
        if (!bulk_size) {
            return std::unexpected(bulk_size.error());
        }
        const Status data_size = reader.read_i32(chunk.data_size);
        const Status first = reader.read_f32(chunk.first_frame);
        const Status last = reader.read_f32(chunk.last_frame);
        if (!data_size || !first || !last) {
            const Status& failed = !data_size ? data_size : (!first ? first : last);
            return std::unexpected(
                reader_failure(failed, before, sec, "FStreamedGeometryCacheChunk"));
        }
        track.chunks.push_back(chunk);
    }
    ValueResult<std::int32_t> sample_count = read_count(reader, sec, "Samples", 36U);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }
    track.samples.reserve(static_cast<std::size_t>(*sample_count));
    for (std::int32_t i = 0; i < *sample_count; ++i) {
        GeometryTrackSample sample;
        const std::uint64_t before = current_offset(reader);
        bool ok = true;
        ok = ok && reader.read_f32(sample.sample_time).has_value();
        for (float& bound : sample.bounding_box) {
            ok = ok && reader.read_f32(bound).has_value();
        }
        ok = ok && reader.read_i32(sample.num_vertices).has_value();
        ok = ok && reader.read_i32(sample.num_indices).has_value();
        if (!ok) {
            return std::unexpected(
                codec_error(ErrorCategory::malformed_structure, "Truncated sample", before, sec));
        }
        track.samples.push_back(sample);
    }
    ValueResult<std::int32_t> visibility_count = read_count(reader, sec, "VisibilitySamples", 12U);
    if (!visibility_count) {
        return std::unexpected(visibility_count.error());
    }
    track.visibility_samples.reserve(static_cast<std::size_t>(*visibility_count));
    for (std::int32_t i = 0; i < *visibility_count; ++i) {
        GeometryTrackVisibilitySample sample;
        const std::uint64_t before = current_offset(reader);
        const Status min_status = reader.read_f32(sample.range_min);
        const Status max_status = reader.read_f32(sample.range_max);
        const Status visible_status = reader.read_bool32(sample.visible);
        if (!min_status || !max_status || !visible_status) {
            return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                               "Truncated visibility sample", before, sec));
        }
        track.visibility_samples.push_back(sample);
    }
    track.consumed = static_cast<std::size_t>(reader.position());
    return track;
}

ValueResult<std::vector<std::uint8_t>>
encode_geometry_cache_track_streamable(bool byte_swapped, const GeometryCacheTrackStreamable& track,
                                       const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status chunk_status = write_int32_count(writer, track.chunks.size(), sec, "NumChunks");
    if (!chunk_status) {
        return std::unexpected(chunk_status.error());
    }
    for (const GeometryTrackChunk& chunk : track.chunks) {
        const Status bulk_status = write_bulk_field(writer, chunk.bulk, byte_swapped, sec);
        if (!bulk_status) {
            return std::unexpected(bulk_status.error());
        }
        writer.write_i32(chunk.data_size);
        writer.write_f32(chunk.first_frame);
        writer.write_f32(chunk.last_frame);
    }
    const Status sample_status = write_int32_count(writer, track.samples.size(), sec, "Samples");
    if (!sample_status) {
        return std::unexpected(sample_status.error());
    }
    for (const GeometryTrackSample& sample : track.samples) {
        writer.write_f32(sample.sample_time);
        for (const float bound : sample.bounding_box) {
            writer.write_f32(bound);
        }
        writer.write_i32(sample.num_vertices);
        writer.write_i32(sample.num_indices);
    }
    const Status visibility_status =
        write_int32_count(writer, track.visibility_samples.size(), sec, "VisibilitySamples");
    if (!visibility_status) {
        return std::unexpected(visibility_status.error());
    }
    for (const GeometryTrackVisibilitySample& sample : track.visibility_samples) {
        writer.write_f32(sample.range_min);
        writer.write_f32(sample.range_max);
        writer.write_bool32(sample.visible);
    }
    return writer.take_bytes();
}

ValueResult<GroomCache> decode_groom_cache(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                           const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> count = read_count(reader, sec, "GroomCacheChunks", 0U);
    if (!count) {
        return std::unexpected(count.error());
    }
    GroomCache cache;
    cache.chunks.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        GroomCacheChunk chunk;
        const std::uint64_t before = current_offset(reader);
        const Status data_size = reader.read_i32(chunk.data_size);
        const Status frame_index = reader.read_i32(chunk.frame_index);
        if (!data_size || !frame_index) {
            return std::unexpected(reader_failure(!data_size ? data_size : frame_index, before, sec,
                                                  "GroomCache chunk header"));
        }
        ValueResult<std::size_t> bulk_size =
            read_bulk_field(reader, bytes, byte_swapped, chunk.bulk, sec);
        if (!bulk_size) {
            return std::unexpected(bulk_size.error());
        }
        cache.chunks.push_back(chunk);
    }
    cache.consumed = static_cast<std::size_t>(reader.position());
    return cache;
}

ValueResult<std::vector<std::uint8_t>>
encode_groom_cache(bool byte_swapped, const GroomCache& cache, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status count_status =
        write_int32_count(writer, cache.chunks.size(), sec, "GroomCacheChunks");
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    for (const GroomCacheChunk& chunk : cache.chunks) {
        writer.write_i32(chunk.data_size);
        writer.write_i32(chunk.frame_index);
        const Status bulk_status = write_bulk_field(writer, chunk.bulk, byte_swapped, sec);
        if (!bulk_status) {
            return std::unexpected(bulk_status.error());
        }
    }
    return writer.take_bytes();
}

namespace {

ValueResult<LengthPrefixedBlob> decode_u32_blob(BinaryReader& reader,
                                                std::span<const std::uint8_t> bytes,
                                                std::uint64_t base_offset, std::string_view field,
                                                const char* section) {
    const std::uint64_t before = reader.position();
    LengthPrefixedBlob blob;
    const Status size_status = reader.read_u32(blob.size);
    if (!size_status) {
        return std::unexpected(reader_failure(size_status, before, section, field));
    }
    blob.offset = base_offset + before + 4U;
    if (static_cast<std::uint64_t>(blob.size) > reader.remaining()) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           std::string(field) + " length exceeds input bounds",
                                           before, section));
    }
    const Status skip_status = reader.skip(blob.size);
    if (!skip_status) {
        return std::unexpected(reader_failure(skip_status, before, section, field));
    }
    (void)bytes;
    return blob;
}

} // namespace

ValueResult<BlobWrapper> decode_destructible_fracture_settings(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<LengthPrefixedBlob> blob =
        decode_u32_blob(reader, bytes, 0, "DestructibleFractureSettings", sec);
    if (!blob) {
        return std::unexpected(blob.error());
    }
    BlobWrapper wrapper;
    wrapper.blobs[0] = *blob;
    wrapper.blob_count = 1;
    wrapper.consumed = static_cast<std::size_t>(reader.position());
    return wrapper;
}

ValueResult<std::vector<std::uint8_t>>
encode_destructible_fracture_settings(bool byte_swapped, std::span<const std::uint8_t> raw,
                                      const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (raw.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::unexpected(
            codec_error(ErrorCategory::invalid_argument, "Raw blob exceeds uint32 length", 0, sec));
    }
    BinaryWriter writer(byte_swapped);
    writer.write_u32(static_cast<std::uint32_t>(raw.size()));
    writer.write_bytes(raw);
    return writer.take_bytes();
}

ValueResult<DestructibleMeshFraming> decode_destructible_mesh(bool byte_swapped,
                                                              std::span<const std::uint8_t> bytes,
                                                              bool has_collision_overlaps,
                                                              const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    DestructibleMeshFraming framing;
    ValueResult<LengthPrefixedBlob> name_blob =
        decode_u32_blob(reader, bytes, 0, "NameBuffer", sec);
    if (!name_blob) {
        return std::unexpected(name_blob.error());
    }
    framing.name_blob = *name_blob;
    ValueResult<LengthPrefixedBlob> asset_blob =
        decode_u32_blob(reader, bytes, 0, "DestructibleAsset", sec);
    if (!asset_blob) {
        return std::unexpected(asset_blob.error());
    }
    framing.asset_blob = *asset_blob;
    if (has_collision_overlaps) {
        ValueResult<LengthPrefixedBlob> collision_blob =
            decode_u32_blob(reader, bytes, 0, "CollisionBuffer", sec);
        if (!collision_blob) {
            return std::unexpected(collision_blob.error());
        }
        framing.collision_blob = *collision_blob;
        framing.has_collision_blob = true;
    }
    framing.consumed = static_cast<std::size_t>(reader.position());
    return framing;
}

ValueResult<std::vector<std::uint8_t>>
encode_destructible_mesh_save(bool byte_swapped, bool has_collision_overlaps, const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    constexpr char kNoApex[] = "NO_APEX\0";
    writer.write_u32(8U);
    writer.write_bytes(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(kNoApex), 8U));
    writer.write_u32(0U);
    if (has_collision_overlaps) {
        writer.write_u32(0U);
    }
    return writer.take_bytes();
}

ValueResult<CompactTransform>
decode_control_rig_compact_transform(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                     bool store_compact_transforms, bool legacy_full_transform,
                                     bool double_precision, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    (void)store_compact_transforms;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    std::uint8_t state = 0;
    if (!legacy_full_transform) {
        const Status state_status = reader.read_u8(state);
        if (!state_status) {
            return std::unexpected(
                reader_failure(state_status, current_offset(reader), sec, "State"));
        }
    } else {
        state = 12U;
    }
    if (state == 12U) {
        CompactTransform transform;
        transform.state = 12U;
        transform.full_transform = true;
        transform.has_position = true;
        transform.has_rotation = true;
        transform.has_scale = true;
        const std::uint64_t before = current_offset(reader);
        const bool ok = read_transform_fields(reader, double_precision, transform.full_rotation,
                                              transform.full_translation, transform.full_scale);
        if (!ok) {
            return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                               "Truncated full FTransform", before, sec));
        }
        for (std::size_t i = 0; i < 4U; ++i) {
            transform.rotation[i] = static_cast<float>(transform.full_rotation[i]);
        }
        for (std::size_t i = 0; i < 3U; ++i) {
            transform.position[i] = static_cast<float>(transform.full_translation[i]);
            transform.scale[i] = static_cast<float>(transform.full_scale[i]);
        }
        transform.consumed = static_cast<std::size_t>(reader.position());
        return transform;
    }
    if (state > 12U) {
        return std::unexpected(
            codec_error(ErrorCategory::malformed_structure, "Invalid compact state", 0, sec));
    }
    CompactTransform transform;
    transform.state = state;
    transform.has_position = state >= 6U;
    const std::uint8_t remainder = static_cast<std::uint8_t>(state % 6U);
    transform.has_rotation = remainder >= 3U;
    const std::uint8_t scale_state = static_cast<std::uint8_t>(remainder % 3U);
    if (scale_state == 1U || scale_state == 2U) {
        transform.has_scale = true;
        transform.single_scale_x = scale_state == 1U;
    }
    if (transform.has_position) {
        for (float& value : transform.position) {
            const Status status = reader.read_f32(value);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, current_offset(reader), sec, "Position"));
            }
        }
    }
    if (transform.has_rotation) {
        for (float& value : transform.rotation) {
            const Status status = reader.read_f32(value);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, current_offset(reader), sec, "Rotation"));
            }
        }
    }
    if (transform.has_scale && transform.single_scale_x) {
        float scale_x = 1.0F;
        const Status status = reader.read_f32(scale_x);
        if (!status) {
            return std::unexpected(reader_failure(status, current_offset(reader), sec, "ScaleX"));
        }
        transform.scale = {scale_x, scale_x, scale_x};
    } else if (transform.has_scale) {
        for (float& value : transform.scale) {
            const Status status = reader.read_f32(value);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, current_offset(reader), sec, "Scale"));
            }
        }
    } else {
        transform.scale = {1.0F, 1.0F, 1.0F};
    }
    transform.consumed = static_cast<std::size_t>(reader.position());
    return transform;
}

ValueResult<std::vector<std::uint8_t>>
encode_control_rig_compact_transform(bool byte_swapped, const CompactTransform& transform,
                                     bool store_compact_transforms, bool double_precision,
                                     const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    (void)sec;
    if (!store_compact_transforms || transform.full_transform || transform.state == 12U) {
        BinaryWriter writer(byte_swapped);
        writer.write_u8(12U);
        write_transform_fields(writer, double_precision, transform.full_rotation,
                               transform.full_translation, transform.full_scale);
        return writer.take_bytes();
    }
    const bool has_position = transform.has_position;
    const bool has_rotation = transform.has_rotation;
    bool has_scale = transform.has_scale;
    bool single_scale = transform.single_scale_x;
    if (!has_scale) {
        const bool uniform_non_one = transform.scale[0] != 1.0F &&
                                     transform.scale[0] == transform.scale[1] &&
                                     transform.scale[0] == transform.scale[2];
        const bool non_uniform =
            transform.scale[0] != 1.0F || transform.scale[1] != 1.0F || transform.scale[2] != 1.0F;
        if (uniform_non_one) {
            has_scale = true;
            single_scale = true;
        } else if (non_uniform) {
            has_scale = true;
            single_scale = false;
        }
    }
    if (has_scale && single_scale && transform.scale[0] != transform.scale[1]) {
        has_scale = true;
        single_scale = false;
    }
    const std::uint8_t scale_state = !has_scale ? 0U : (single_scale ? 1U : 2U);
    const std::uint8_t state = static_cast<std::uint8_t>((has_position ? 6U : 0U) +
                                                         (has_rotation ? 3U : 0U) + scale_state);
    BinaryWriter writer(byte_swapped);
    writer.write_u8(state);
    if (has_position) {
        for (const float value : transform.position) {
            writer.write_f32(value);
        }
    }
    if (has_rotation) {
        for (const float value : transform.rotation) {
            writer.write_f32(value);
        }
    }
    if (has_scale) {
        if (single_scale) {
            writer.write_f32(transform.scale[0]);
        } else {
            for (const float value : transform.scale) {
                writer.write_f32(value);
            }
        }
    }
    return writer.take_bytes();
}

ValueResult<ControlLimitEnabled>
decode_control_rig_limit_enabled(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                 const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ControlLimitEnabled limit;
    const Status minimum = reader.read_bool32(limit.minimum);
    const Status maximum = reader.read_bool32(limit.maximum);
    if (!minimum || !maximum) {
        return std::unexpected(reader_failure(!minimum ? minimum : maximum, current_offset(reader),
                                              sec, "FRigControlLimitEnabled"));
    }
    limit.consumed = static_cast<std::size_t>(reader.position());
    return limit;
}

ValueResult<std::vector<std::uint8_t>>
encode_control_rig_limit_enabled(bool byte_swapped, const ControlLimitEnabled& limit,
                                 const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_bool32(limit.minimum);
    writer.write_bool32(limit.maximum);
    return writer.take_bytes();
}

ValueResult<RigHierarchySettings>
decode_control_rig_hierarchy_settings(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                      const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    RigHierarchySettings settings;
    const Status version = reader.read_i32(settings.control_rig_version);
    const Status package = reader.read_bool32(settings.is_serializing_to_package);
    const Status compressed = reader.read_bool32(settings.use_compressed_archive);
    const Status compact = reader.read_bool32(settings.store_compact_transforms);
    const Status local = reader.read_bool32(settings.serialize_local_transform);
    const Status global = reader.read_bool32(settings.serialize_global_transform);
    const Status initial = reader.read_bool32(settings.serialize_initial_transform);
    const Status current = reader.read_bool32(settings.serialize_current_transform);
    const Status phase = reader.read_i32(settings.serialization_phase);
    if (!version || !package || !compressed || !compact || !local || !global || !initial ||
        !current || !phase) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           "Truncated FRigHierarchySerializationSettings",
                                           current_offset(reader), sec));
    }
    settings.consumed = static_cast<std::size_t>(reader.position());
    return settings;
}

ValueResult<std::vector<std::uint8_t>>
encode_control_rig_hierarchy_settings(bool byte_swapped, const RigHierarchySettings& settings,
                                      const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_i32(settings.control_rig_version);
    writer.write_bool32(settings.is_serializing_to_package);
    writer.write_bool32(settings.use_compressed_archive);
    writer.write_bool32(settings.store_compact_transforms);
    writer.write_bool32(settings.serialize_local_transform);
    writer.write_bool32(settings.serialize_global_transform);
    writer.write_bool32(settings.serialize_initial_transform);
    writer.write_bool32(settings.serialize_current_transform);
    writer.write_i32(settings.serialization_phase);
    return writer.take_bytes();
}

ValueResult<ControlMetadataHeader>
decode_control_rig_metadata_header(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                   const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ControlMetadataHeader header;
    const Status name = reader.read_name_ref(header.name);
    const Status type = reader.read_i32(header.type);
    if (!name || !type) {
        return std::unexpected(reader_failure(!name ? name : type, current_offset(reader), sec,
                                              "FRigBaseMetadata header"));
    }
    header.consumed = static_cast<std::size_t>(reader.position());
    header.opaque_offset = header.consumed;
    header.opaque_size = static_cast<std::uint64_t>(reader.remaining());
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_control_rig_metadata_header(bool byte_swapped, const ControlMetadataHeader& header,
                                   const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_name_ref(header.name);
    writer.write_i32(header.type);
    return writer.take_bytes();
}

ValueResult<HierarchyElementsInfo>
decode_hierarchy_elements_info(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    HierarchyElementsInfo info;
    for (std::uint32_t& count : info.counts) {
        const Status status = reader.read_u32(count);
        if (!status) {
            return std::unexpected(
                reader_failure(status, current_offset(reader), sec, "FRigHierarchyElementsInfo"));
        }
    }
    const Status components = reader.read_u32(info.num_components);
    if (!components) {
        return std::unexpected(
            reader_failure(components, current_offset(reader), sec, "NumComponents"));
    }
    info.consumed = static_cast<std::size_t>(reader.position());
    return info;
}

ValueResult<std::vector<std::uint8_t>>
encode_hierarchy_elements_info(bool byte_swapped, const HierarchyElementsInfo& info,
                               const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    for (const std::uint32_t count : info.counts) {
        writer.write_u32(count);
    }
    writer.write_u32(info.num_components);
    return writer.take_bytes();
}

ValueResult<PreferredEulerAngles> decode_preferred_euler_angles(bool byte_swapped,
                                                                std::span<const std::uint8_t> bytes,
                                                                bool double_precision,
                                                                const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    PreferredEulerAngles angles;
    const Status order = reader.read_name_ref(angles.rotation_order);
    if (!order) {
        return std::unexpected(reader_failure(order, current_offset(reader), sec, "RotationOrder"));
    }
    for (double& value : angles.current) {
        const Status status = read_float_or_double(reader, double_precision, value);
        if (!status) {
            return std::unexpected(reader_failure(status, current_offset(reader), sec, "Current"));
        }
    }
    for (double& value : angles.initial) {
        const Status status = read_float_or_double(reader, double_precision, value);
        if (!status) {
            return std::unexpected(reader_failure(status, current_offset(reader), sec, "Initial"));
        }
    }
    angles.consumed = static_cast<std::size_t>(reader.position());
    return angles;
}

ValueResult<std::vector<std::uint8_t>>
encode_preferred_euler_angles(bool byte_swapped, const PreferredEulerAngles& angles,
                              bool double_precision, const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_name_ref(angles.rotation_order);
    for (const double value : angles.current) {
        write_float_or_double(writer, double_precision, value);
    }
    for (const double value : angles.initial) {
        write_float_or_double(writer, double_precision, value);
    }
    return writer.take_bytes();
}

namespace {

MetadataType base_metadata_type(MetadataType type) noexcept {
    const std::int32_t raw = static_cast<std::int32_t>(type);
    if (raw < 0 || raw > 19) {
        return static_cast<MetadataType>(-1);
    }
    return static_cast<MetadataType>(raw % 2 == 0 ? raw : raw - 1);
}

bool metadata_type_is_array(MetadataType type) noexcept {
    const std::int32_t raw = static_cast<std::int32_t>(type);
    return raw >= 0 && raw <= 19 && raw % 2 == 1;
}

MetadataType metadata_scalar_for_array(MetadataType type) noexcept {
    const std::int32_t raw = static_cast<std::int32_t>(type);
    if (raw < 0 || raw > 19 || raw % 2 == 0) {
        return static_cast<MetadataType>(-1);
    }
    return static_cast<MetadataType>(raw - 1);
}

ValueResult<MetadataScalarValue> decode_metadata_scalar_element(BinaryReader& reader,
                                                                MetadataType base,
                                                                bool double_precision,
                                                                const char* section) {
    MetadataScalarValue value;
    const std::uint64_t before = current_offset(reader);
    switch (base) {
    case MetadataType::bool_scalar: {
        const Status status = reader.read_bool32(value.boolean);
        if (!status) {
            return std::unexpected(reader_failure(status, before, section, "Metadata bool"));
        }
        break;
    }
    case MetadataType::float_scalar: {
        const Status status = reader.read_f32(value.float32);
        if (!status) {
            return std::unexpected(reader_failure(status, before, section, "Metadata float"));
        }
        break;
    }
    case MetadataType::int32_scalar: {
        const Status status = reader.read_i32(value.int32_value);
        if (!status) {
            return std::unexpected(reader_failure(status, before, section, "Metadata int32"));
        }
        break;
    }
    case MetadataType::name_scalar: {
        const Status status = reader.read_name_ref(value.name);
        if (!status) {
            return std::unexpected(reader_failure(status, before, section, "Metadata name"));
        }
        break;
    }
    case MetadataType::vector_scalar: {
        for (double& component : value.vector) {
            const Status status = read_float_or_double(reader, double_precision, component);
            if (!status) {
                return std::unexpected(reader_failure(status, before, section, "Metadata vector"));
            }
        }
        break;
    }
    case MetadataType::rotator_scalar: {
        for (double& component : value.rotator) {
            const Status status = read_float_or_double(reader, double_precision, component);
            if (!status) {
                return std::unexpected(reader_failure(status, before, section, "Metadata rotator"));
            }
        }
        break;
    }
    case MetadataType::quat_scalar: {
        for (double& component : value.quat) {
            const Status status = read_float_or_double(reader, double_precision, component);
            if (!status) {
                return std::unexpected(reader_failure(status, before, section, "Metadata quat"));
            }
        }
        break;
    }
    case MetadataType::transform_scalar: {
        // FTransform archive order: Quat rotation, Vector translation, Vector scale.
        for (double& component : value.transform) {
            const Status status = read_float_or_double(reader, double_precision, component);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, before, section, "Metadata transform"));
            }
        }
        break;
    }
    case MetadataType::linear_color_scalar: {
        for (float& component : value.linear_color) {
            const Status status = reader.read_f32(component);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, before, section, "Metadata linear color"));
            }
        }
        break;
    }
    default:
        return std::unexpected(codec_error(
            ErrorCategory::unsupported_operation,
            "FRigElementKey metadata layout is not statically specified; preserved opaque", before,
            section));
    }
    value.consumed = static_cast<std::size_t>(reader.position());
    return value;
}

void write_metadata_scalar_element(BinaryWriter& writer, MetadataType base,
                                   const MetadataScalarValue& value, bool double_precision) {
    switch (base) {
    case MetadataType::bool_scalar:
        writer.write_bool32(value.boolean);
        break;
    case MetadataType::float_scalar:
        writer.write_f32(value.float32);
        break;
    case MetadataType::int32_scalar:
        writer.write_i32(value.int32_value);
        break;
    case MetadataType::name_scalar:
        writer.write_name_ref(value.name);
        break;
    case MetadataType::vector_scalar:
        for (const double component : value.vector) {
            write_float_or_double(writer, double_precision, component);
        }
        break;
    case MetadataType::rotator_scalar:
        for (const double component : value.rotator) {
            write_float_or_double(writer, double_precision, component);
        }
        break;
    case MetadataType::quat_scalar:
        for (const double component : value.quat) {
            write_float_or_double(writer, double_precision, component);
        }
        break;
    case MetadataType::transform_scalar:
        for (const double component : value.transform) {
            write_float_or_double(writer, double_precision, component);
        }
        break;
    case MetadataType::linear_color_scalar:
        for (const float component : value.linear_color) {
            writer.write_f32(component);
        }
        break;
    default:
        break;
    }
}

} // namespace

ValueResult<MetadataScalarValue> decode_metadata_scalar(bool byte_swapped, MetadataType type,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool double_precision,
                                                        const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (metadata_type_is_array(type) || static_cast<std::int32_t>(type) < 0 ||
        static_cast<std::int32_t>(type) > 19) {
        return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                           "Metadata scalar type is invalid", 0, sec));
    }
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    return decode_metadata_scalar_element(*reader_result, type, double_precision, sec);
}

ValueResult<std::vector<std::uint8_t>> encode_metadata_scalar(bool byte_swapped, MetadataType type,
                                                              const MetadataScalarValue& value,
                                                              bool double_precision,
                                                              const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (metadata_type_is_array(type) || static_cast<std::int32_t>(type) < 0 ||
        static_cast<std::int32_t>(type) > 19 ||
        base_metadata_type(type) == MetadataType::element_key_scalar) {
        return std::unexpected(codec_error(ErrorCategory::unsupported_operation,
                                           "Metadata scalar type is unsupported or invalid", 0,
                                           sec));
    }
    BinaryWriter writer(byte_swapped);
    write_metadata_scalar_element(writer, type, value, double_precision);
    return writer.take_bytes();
}

ValueResult<MetadataArrayValue> decode_metadata_array(bool byte_swapped, MetadataType type,
                                                      std::span<const std::uint8_t> bytes,
                                                      bool double_precision, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (!metadata_type_is_array(type)) {
        return std::unexpected(
            codec_error(ErrorCategory::invalid_argument, "Metadata array type is invalid", 0, sec));
    }
    const MetadataType base = metadata_scalar_for_array(type);
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> count = read_count(reader, sec, "Metadata array", 0U);
    if (!count) {
        return std::unexpected(count.error());
    }
    MetadataArrayValue array;
    array.elements.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        ValueResult<MetadataScalarValue> element =
            decode_metadata_scalar_element(reader, base, double_precision, sec);
        if (!element) {
            return std::unexpected(element.error());
        }
        array.elements.push_back(*element);
    }
    array.consumed = static_cast<std::size_t>(reader.position());
    return array;
}

ValueResult<std::vector<std::uint8_t>> encode_metadata_array(bool byte_swapped, MetadataType type,
                                                             const MetadataArrayValue& value,
                                                             bool double_precision,
                                                             const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (!metadata_type_is_array(type) ||
        metadata_scalar_for_array(type) == MetadataType::element_key_scalar) {
        return std::unexpected(codec_error(ErrorCategory::unsupported_operation,
                                           "Metadata array type is unsupported or invalid", 0,
                                           sec));
    }
    const MetadataType base = metadata_scalar_for_array(type);
    BinaryWriter writer(byte_swapped);
    const Status count = write_int32_count(writer, value.elements.size(), sec, "Metadata array");
    if (!count) {
        return std::unexpected(count.error());
    }
    for (const MetadataScalarValue& element : value.elements) {
        write_metadata_scalar_element(writer, base, element, double_precision);
    }
    return writer.take_bytes();
}

ValueResult<FieldPathRecord> decode_field_path(bool byte_swapped,
                                               std::span<const std::uint8_t> bytes,
                                               bool has_owner_gate, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    FieldPathRecord field;
    ValueResult<std::int32_t> count = read_count(reader, sec, "FieldPath", 8U);
    if (!count) {
        return std::unexpected(count.error());
    }
    field.path.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        NameRef name;
        const Status status = reader.read_name_ref(name);
        if (!status) {
            return std::unexpected(
                reader_failure(status, current_offset(reader), sec, "FieldPath Name"));
        }
        field.path.push_back(name);
    }
    if (has_owner_gate) {
        const Status owner = reader.read_i32(field.owner_index);
        if (!owner) {
            return std::unexpected(
                reader_failure(owner, current_offset(reader), sec, "FieldPath Owner"));
        }
        field.has_owner = true;
    }
    field.consumed = static_cast<std::size_t>(reader.position());
    return field;
}

ValueResult<std::vector<std::uint8_t>> encode_field_path(bool byte_swapped,
                                                         const FieldPathRecord& field,
                                                         bool has_owner_gate, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status count = write_int32_count(writer, field.path.size(), sec, "FieldPath");
    if (!count) {
        return std::unexpected(count.error());
    }
    for (const NameRef& name : field.path) {
        writer.write_name_ref(name);
    }
    if (has_owner_gate) {
        writer.write_i32(field.owner_index);
    }
    return writer.take_bytes();
}

ValueResult<ScriptProperties> decode_script_properties(bool byte_swapped,
                                                       std::span<const std::uint8_t> bytes,
                                                       bool has_owner_gate, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> count = read_count(reader, sec, "ScriptProperties", 0U);
    if (!count) {
        return std::unexpected(count.error());
    }
    ScriptProperties properties;
    properties.properties.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        const std::size_t start = static_cast<std::size_t>(reader.position());
        ValueResult<FieldPathRecord> field =
            decode_field_path(byte_swapped, bytes.subspan(start), has_owner_gate, sec);
        if (!field) {
            return std::unexpected(field.error());
        }
        const Status skipped = reader.skip(field->consumed);
        if (!skipped) {
            return std::unexpected(
                reader_failure(skipped, current_offset(reader), sec, "ScriptProperties entry"));
        }
        properties.properties.push_back(*field);
    }
    properties.consumed = static_cast<std::size_t>(reader.position());
    return properties;
}

ValueResult<std::vector<std::uint8_t>> encode_script_properties(bool byte_swapped,
                                                                const ScriptProperties& properties,
                                                                bool has_owner_gate,
                                                                const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status count =
        write_int32_count(writer, properties.properties.size(), sec, "ScriptProperties");
    if (!count) {
        return std::unexpected(count.error());
    }
    for (const FieldPathRecord& field : properties.properties) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_field_path(byte_swapped, field, has_owner_gate, sec);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    return writer.take_bytes();
}

ValueResult<MutableStreamableBlock>
decode_mutable_streamable_block(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    MutableStreamableBlock block;
    const Status file_id = reader.read_u32(block.file_id);
    const Status flags = reader.read_u16(block.flags);
    const Status reserved = reader.read_u16(block.reserved_padding);
    const Status offset = reader.read_u64(block.offset);
    if (!file_id || !flags || !reserved || !offset) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           "Truncated FMutableStreamableBlock",
                                           current_offset(reader), sec));
    }
    block.consumed = static_cast<std::size_t>(reader.position());
    return block;
}

ValueResult<std::vector<std::uint8_t>>
encode_mutable_streamable_block(bool byte_swapped, const MutableStreamableBlock& block,
                                const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_u32(block.file_id);
    writer.write_u16(block.flags);
    writer.write_u16(block.reserved_padding);
    writer.write_u64(block.offset);
    return writer.take_bytes();
}

ValueResult<MutableStreamableBulkData>
decode_mutable_streamable_bulk_data(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                    bool cooked, const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> count = read_count(reader, sec, "ModelStreamables", 20U);
    if (!count) {
        return std::unexpected(count.error());
    }
    MutableStreamableBulkData data;
    data.cooked = cooked;
    data.streamables.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        const std::uint64_t before = current_offset(reader);
        std::uint32_t key = 0U;
        const Status key_status = reader.read_u32(key);
        if (!key_status) {
            return std::unexpected(reader_failure(key_status, before, sec, "ModelStreamables key"));
        }
        ValueResult<MutableStreamableBlock> block =
            decode_mutable_streamable_block(byte_swapped, bytes.subspan(before + 4U), sec);
        if (!block) {
            return std::unexpected(block.error());
        }
        const Status skipped = reader.skip(block->consumed);
        if (!skipped) {
            return std::unexpected(reader_failure(skipped, before, sec, "ModelStreamables block"));
        }
        data.streamables.emplace_back(key, *block);
    }
    if (cooked) {
        ValueResult<std::int32_t> bulk_count = read_count(reader, sec, "NumBulkDatas", 0U);
        if (!bulk_count) {
            return std::unexpected(bulk_count.error());
        }
        data.bulk_datas.reserve(static_cast<std::size_t>(*bulk_count));
        for (std::int32_t i = 0; i < *bulk_count; ++i) {
            BulkRecordInfo bulk;
            ValueResult<std::size_t> bulk_size =
                read_bulk_field(reader, bytes, byte_swapped, bulk, sec);
            if (!bulk_size) {
                return std::unexpected(bulk_size.error());
            }
            data.bulk_datas.push_back(bulk);
        }
    }
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>>
encode_mutable_streamable_bulk_data(bool byte_swapped, const MutableStreamableBulkData& data,
                                    const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status count =
        write_int32_count(writer, data.streamables.size(), sec, "ModelStreamables");
    if (!count) {
        return std::unexpected(count.error());
    }
    for (const std::pair<std::uint32_t, MutableStreamableBlock>& entry : data.streamables) {
        writer.write_u32(entry.first);
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mutable_streamable_block(byte_swapped, entry.second, sec);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    if (data.cooked) {
        const Status bulk_count =
            write_int32_count(writer, data.bulk_datas.size(), sec, "NumBulkDatas");
        if (!bulk_count) {
            return std::unexpected(bulk_count.error());
        }
        for (const BulkRecordInfo& bulk : data.bulk_datas) {
            const Status bulk_status = write_bulk_field(writer, bulk, byte_swapped, sec);
            if (!bulk_status) {
                return std::unexpected(bulk_status.error());
            }
        }
    }
    return writer.take_bytes();
}

ValueResult<DirectSoftObjectPath>
decode_direct_soft_object_path(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    DirectSoftObjectPath path;
    const Status package = reader.read_name_ref(path.package_name);
    const Status asset = reader.read_name_ref(path.asset_name);
    if (!package || !asset) {
        return std::unexpected(reader_failure(!package ? package : asset, current_offset(reader),
                                              sec, "FSoftObjectPath"));
    }
    ValueResult<std::string> sub = read_utf8_compact(reader, sec, "SubPathString");
    if (!sub) {
        return std::unexpected(sub.error());
    }
    path.sub_path = std::move(*sub);
    path.consumed = static_cast<std::size_t>(reader.position());
    return path;
}

ValueResult<std::vector<std::uint8_t>>
encode_direct_soft_object_path(bool byte_swapped, const DirectSoftObjectPath& path,
                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    writer.write_name_ref(path.package_name);
    writer.write_name_ref(path.asset_name);
    const Status sub = write_utf8_compact(writer, path.sub_path, sec, "SubPathString");
    if (!sub) {
        return std::unexpected(sub.error());
    }
    return writer.take_bytes();
}

ValueResult<DirectSoftObjectPath>
decode_ftg_material(bool byte_swapped, std::span<const std::uint8_t> bytes, const char* section) {
    return decode_direct_soft_object_path(byte_swapped, bytes, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_ftg_material(bool byte_swapped, const DirectSoftObjectPath& path, const char* section) {
    return encode_direct_soft_object_path(byte_swapped, path, section);
}

namespace {

ValueResult<SparseIntMap> decode_sparse_int_map(BinaryReader& reader, const char* section,
                                                std::string_view field) {
    SparseIntMap map;
    const std::uint64_t before = current_offset(reader);
    const Status max_key = reader.read_i32(map.max_key);
    const Status max_value = reader.read_i32(map.max_value);
    const Status delta = reader.read_i32(map.delta_key_value);
    if (!max_key || !max_value || !delta) {
        return std::unexpected(reader_failure(!max_key ? max_key : (!max_value ? max_value : delta),
                                              before, section, field));
    }
    ValueResult<std::int32_t> count = read_count(reader, section, field, 4U);
    if (!count) {
        return std::unexpected(count.error());
    }
    map.values.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        std::int32_t value = 0;
        const Status status = reader.read_i32(value);
        if (!status) {
            return std::unexpected(reader_failure(status, before, section, field));
        }
        map.values.push_back(value);
    }
    return map;
}

Status encode_sparse_int_map(BinaryWriter& writer, const SparseIntMap& map, const char* section,
                             std::string_view field) {
    writer.write_i32(map.max_key);
    writer.write_i32(map.max_value);
    writer.write_i32(map.delta_key_value);
    const Status count = write_int32_count(writer, map.values.size(), section, field);
    if (!count) {
        return count;
    }
    for (const std::int32_t value : map.values) {
        writer.write_i32(value);
    }
    return {};
}

} // namespace

ValueResult<PoseSearchIndexBase> decode_pose_search_index_base(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               bool include_editor_stats,
                                                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    PoseSearchIndexBase index;

    ValueResult<std::int32_t> value_count = read_count(reader, sec, "Values", 4U);
    if (!value_count) {
        return std::unexpected(value_count.error());
    }
    index.values.reserve(static_cast<std::size_t>(*value_count));
    for (std::int32_t i = 0; i < *value_count; ++i) {
        float value = 0.0F;
        const Status status = reader.read_f32(value);
        if (!status) {
            return std::unexpected(reader_failure(status, current_offset(reader), sec, "Values"));
        }
        index.values.push_back(value);
    }

    ValueResult<SparseIntMap> values_map =
        decode_sparse_int_map(reader, sec, "ValuesVectorToPoseIndexes");
    if (!values_map) {
        return std::unexpected(values_map.error());
    }
    index.values_to_pose_indexes = std::move(*values_map);

    ValueResult<std::int32_t> metadata_count = read_count(reader, sec, "PoseMetadata", 14U);
    if (!metadata_count) {
        return std::unexpected(metadata_count.error());
    }
    index.pose_metadata.reserve(static_cast<std::size_t>(*metadata_count));
    for (std::int32_t i = 0; i < *metadata_count; ++i) {
        PoseMetadata metadata;
        const std::uint64_t before = current_offset(reader);
        const Status value_offset = reader.read_u32(metadata.value_offset);
        const Status asset_index = reader.read_u32(metadata.asset_index);
        const Status transition = reader.read_bool32(metadata.in_block_transition);
        const Status cost = reader.read_u16(metadata.cost_addend);
        if (!value_offset || !asset_index || !transition || !cost) {
            return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                               "Truncated FPoseMetadata", before, sec));
        }
        index.pose_metadata.push_back(metadata);
    }

    const Status any_block = reader.read_bool32(index.any_block_transition);
    if (!any_block) {
        return std::unexpected(
            reader_failure(any_block, current_offset(reader), sec, "bAnyBlockTransition"));
    }

    ValueResult<std::int32_t> asset_count = read_count(reader, sec, "Assets", 44U);
    if (!asset_count) {
        return std::unexpected(asset_count.error());
    }
    index.assets.reserve(static_cast<std::size_t>(*asset_count));
    for (std::int32_t i = 0; i < *asset_count; ++i) {
        SearchIndexAsset asset;
        const std::uint64_t before = current_offset(reader);
        bool ok = true;
        ok = ok && reader.read_i32(asset.source_asset_idx).has_value();
        ok = ok && reader.read_bool32(asset.mirrored).has_value();
        ok = ok && reader.read_bool32(asset.looping).has_value();
        ok = ok && reader.read_bool32(asset.disable_reselection).has_value();
        ok = ok && reader.read_i32(asset.permutation_idx).has_value();
        ok = ok && reader.read_f32(asset.blend_parameter_x).has_value();
        ok = ok && reader.read_f32(asset.blend_parameter_y).has_value();
        ok = ok && reader.read_i32(asset.first_pose_idx).has_value();
        ok = ok && reader.read_i32(asset.first_sample_idx).has_value();
        ok = ok && reader.read_i32(asset.last_sample_idx).has_value();
        ok = ok && reader.read_f32(asset.to_real_time_factor).has_value();
        if (!ok) {
            return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                               "Truncated FSearchIndexAsset", before, sec));
        }
        index.assets.push_back(asset);
    }

    ValueResult<std::int32_t> event_count = read_count(reader, sec, "EventData", 12U);
    if (!event_count) {
        return std::unexpected(event_count.error());
    }
    index.events.reserve(static_cast<std::size_t>(*event_count));
    for (std::int32_t i = 0; i < *event_count; ++i) {
        SearchIndexEvent event;
        const std::uint64_t before = current_offset(reader);
        const Status tag = reader.read_name_ref(event.tag);
        if (!tag) {
            return std::unexpected(reader_failure(tag, before, sec, "EventData tag"));
        }
        ValueResult<std::int32_t> pose_count = read_count(reader, sec, "EventData poses", 4U);
        if (!pose_count) {
            return std::unexpected(pose_count.error());
        }
        event.pose_indices.reserve(static_cast<std::size_t>(*pose_count));
        for (std::int32_t j = 0; j < *pose_count; ++j) {
            std::int32_t pose = 0;
            const Status status = reader.read_i32(pose);
            if (!status) {
                return std::unexpected(reader_failure(status, before, sec, "EventData pose"));
            }
            event.pose_indices.push_back(pose);
        }
        index.events.push_back(std::move(event));
    }

    const Status min_cost = reader.read_f32(index.min_cost_addend);
    if (!min_cost) {
        return std::unexpected(
            reader_failure(min_cost, current_offset(reader), sec, "MinCostAddend"));
    }
    if (include_editor_stats) {
        index.has_editor_stats = true;
        for (float& stat : index.editor_stats) {
            const Status status = reader.read_f32(stat);
            if (!status) {
                return std::unexpected(
                    reader_failure(status, current_offset(reader), sec, "Stats"));
            }
        }
    }
    index.consumed = static_cast<std::size_t>(reader.position());
    return index;
}

ValueResult<std::vector<std::uint8_t>>
encode_pose_search_index_base(bool byte_swapped, const PoseSearchIndexBase& index,
                              const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    const Status value_count = write_int32_count(writer, index.values.size(), sec, "Values");
    if (!value_count) {
        return std::unexpected(value_count.error());
    }
    for (const float value : index.values) {
        writer.write_f32(value);
    }
    const Status values_map = encode_sparse_int_map(writer, index.values_to_pose_indexes, sec,
                                                    "ValuesVectorToPoseIndexes");
    if (!values_map) {
        return std::unexpected(values_map.error());
    }
    const Status metadata_count =
        write_int32_count(writer, index.pose_metadata.size(), sec, "PoseMetadata");
    if (!metadata_count) {
        return std::unexpected(metadata_count.error());
    }
    for (const PoseMetadata& metadata : index.pose_metadata) {
        writer.write_u32(metadata.value_offset);
        writer.write_u32(metadata.asset_index);
        writer.write_bool32(metadata.in_block_transition);
        writer.write_u16(metadata.cost_addend);
    }
    writer.write_bool32(index.any_block_transition);
    const Status asset_count = write_int32_count(writer, index.assets.size(), sec, "Assets");
    if (!asset_count) {
        return std::unexpected(asset_count.error());
    }
    for (const SearchIndexAsset& asset : index.assets) {
        writer.write_i32(asset.source_asset_idx);
        writer.write_bool32(asset.mirrored);
        writer.write_bool32(asset.looping);
        writer.write_bool32(asset.disable_reselection);
        writer.write_i32(asset.permutation_idx);
        writer.write_f32(asset.blend_parameter_x);
        writer.write_f32(asset.blend_parameter_y);
        writer.write_i32(asset.first_pose_idx);
        writer.write_i32(asset.first_sample_idx);
        writer.write_i32(asset.last_sample_idx);
        writer.write_f32(asset.to_real_time_factor);
    }
    const Status event_count = write_int32_count(writer, index.events.size(), sec, "EventData");
    if (!event_count) {
        return std::unexpected(event_count.error());
    }
    for (const SearchIndexEvent& event : index.events) {
        writer.write_name_ref(event.tag);
        const Status pose_count =
            write_int32_count(writer, event.pose_indices.size(), sec, "EventData poses");
        if (!pose_count) {
            return std::unexpected(pose_count.error());
        }
        for (const std::int32_t pose : event.pose_indices) {
            writer.write_i32(pose);
        }
    }
    writer.write_f32(index.min_cost_addend);
    if (index.has_editor_stats) {
        for (const float stat : index.editor_stats) {
            writer.write_f32(stat);
        }
    }
    return writer.take_bytes();
}

ValueResult<AclDatabaseFraming> decode_acl_database_framing(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    AclDatabaseFraming framing;
    const Status cooked = reader.read_bool32(framing.cooked);
    if (!cooked) {
        return std::unexpected(reader_failure(cooked, current_offset(reader), sec, "bCooked"));
    }
    if (framing.cooked) {
        ValueResult<std::size_t> bulk_size =
            read_bulk_field(reader, bytes, byte_swapped, framing.bulk, sec);
        if (!bulk_size) {
            return std::unexpected(bulk_size.error());
        }
        framing.has_bulk_record = true;
    }
    framing.consumed = static_cast<std::size_t>(reader.position());
    return framing;
}

ValueResult<std::vector<std::uint8_t>>
encode_acl_database_framing(bool byte_swapped, const AclDatabaseFraming& framing,
                            const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    BinaryWriter writer(byte_swapped);
    writer.write_bool32(framing.cooked);
    if (framing.cooked) {
        if (!framing.has_bulk_record) {
            return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                               "Cooked ACL framing requires bulk metadata", 0,
                                               sec));
        }
        const Status bulk = write_bulk_field(writer, framing.bulk, byte_swapped, sec);
        if (!bulk) {
            return std::unexpected(bulk.error());
        }
    }
    return writer.take_bytes();
}

ValueResult<UsdCacheVersion> decode_usd_cache_version(bool byte_swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    UsdCacheVersion result;
    const Status status = reader_result->read_i32(result.version);
    if (!status) {
        return std::unexpected(
            reader_failure(status, current_offset(*reader_result), sec, "CacheVersion"));
    }
    if (result.version > 1) {
        return std::unexpected(codec_error(ErrorCategory::unsupported_version,
                                           "USD asset cache version exceeds current version 1", 0,
                                           sec));
    }
    if (result.version < 0) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           "USD asset cache version is negative", 0, sec));
    }
    result.consumed = static_cast<std::size_t>(reader_result->position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_usd_cache_version(bool byte_swapped,
                                                                const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_i32(1);
    return writer.take_bytes();
}

ValueResult<ComputeGraphHeader> decode_compute_graph_header(bool byte_swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    ComputeGraphHeader header;
    const Status status = reader_result->read_i32(header.kernel_resource_count);
    if (!status) {
        return std::unexpected(
            reader_failure(status, current_offset(*reader_result), sec, "KernelResources"));
    }
    if (header.kernel_resource_count < 0) {
        return std::unexpected(codec_error(ErrorCategory::malformed_structure,
                                           "Kernel resource count is negative", 0, sec));
    }
    header.consumed = static_cast<std::size_t>(reader_result->position());
    return header;
}

ValueResult<std::vector<std::uint8_t>> encode_compute_graph_header(bool byte_swapped,
                                                                   const ComputeGraphHeader& header,
                                                                   const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (header.kernel_resource_count < 0) {
        return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                           "Kernel resource count is negative", 0, sec));
    }
    BinaryWriter writer(byte_swapped);
    writer.write_i32(header.kernel_resource_count);
    return writer.take_bytes();
}

ValueResult<DeformerLegacyKernels>
decode_deformer_legacy_kernels(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    ValueResult<BinaryReader> reader_result = make_reader(byte_swapped, bytes, sec);
    if (!reader_result) {
        return std::unexpected(reader_result.error());
    }
    BinaryReader& reader = *reader_result;
    ValueResult<std::int32_t> count = read_count(reader, sec, "NumKernels", 4U);
    if (!count) {
        return std::unexpected(count.error());
    }
    DeformerLegacyKernels kernels;
    kernels.num_kernels = *count;
    kernels.resources_per_kernel.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t i = 0; i < *count; ++i) {
        std::int32_t resources = 0;
        const std::uint64_t before = current_offset(reader);
        const Status status = reader.read_i32(resources);
        if (!status) {
            return std::unexpected(reader_failure(status, before, sec, "NumResources"));
        }
        if (resources != 0) {
            return std::unexpected(
                codec_error(ErrorCategory::malformed_structure,
                            "Legacy UOptimusDeformer kernel resources must be zero", before, sec));
        }
        kernels.resources_per_kernel.push_back(resources);
    }
    kernels.consumed = static_cast<std::size_t>(reader.position());
    return kernels;
}

ValueResult<std::vector<std::uint8_t>>
encode_deformer_legacy_kernels(bool byte_swapped, const DeformerLegacyKernels& kernels,
                               const char* section) {
    const char* const sec = section != nullptr ? section : GSection;
    if (!kernels.resources_per_kernel.empty() &&
        kernels.resources_per_kernel.size() != static_cast<std::size_t>(kernels.num_kernels)) {
        return std::unexpected(codec_error(ErrorCategory::invalid_argument,
                                           "Kernel resource array size does not match NumKernels",
                                           0, sec));
    }
    BinaryWriter writer(byte_swapped);
    const Status count = write_int32_count(writer,
                                           kernels.resources_per_kernel.empty()
                                               ? static_cast<std::size_t>(kernels.num_kernels)
                                               : kernels.resources_per_kernel.size(),
                                           sec, "NumKernels");
    if (!count) {
        return std::unexpected(count.error());
    }
    if (kernels.resources_per_kernel.empty()) {
        for (std::int32_t i = 0; i < kernels.num_kernels; ++i) {
            writer.write_i32(0);
        }
    } else {
        for (const std::int32_t resources : kernels.resources_per_kernel) {
            if (resources != 0) {
                return std::unexpected(codec_error(
                    ErrorCategory::invalid_argument,
                    "Legacy UOptimusDeformer kernel resources must be zero", writer.size(), sec));
            }
            writer.write_i32(resources);
        }
    }
    return writer.take_bytes();
}

} // namespace libuasset::plugin_part_b
