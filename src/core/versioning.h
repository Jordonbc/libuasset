// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace libuasset {

/**
 * Package format constants from Specifications/03-Package-Summary.md and
 * Specifications/04-Versioning.md.
 */
inline constexpr std::uint32_t kPackageFileTag = 0x9E2A83C1U;
inline constexpr std::uint32_t kPackageFileTagSwapped = 0xC1832A9EU;

inline constexpr std::int32_t kCurrentLegacyFileVersion = -9;
inline constexpr std::int32_t kOldestSupportedLegacyFileVersion = -9;
inline constexpr std::int32_t kLegacyUE3VersionCurrent = 864;
inline constexpr std::int32_t kCurrentUE4Version = 522;
inline constexpr std::int32_t kCurrentUE5Version = 1018;
inline constexpr std::int32_t kCurrentLicenseeVersion = 0;
inline constexpr std::int32_t kOldestLoadableUE4Version = 214;
inline constexpr std::int32_t kFirstUE5Version = 1000;
inline constexpr std::int32_t kMaxSupportedUE4Version = kCurrentUE4Version;
inline constexpr std::int32_t kMaxSupportedUE5Version = kCurrentUE5Version;
inline constexpr std::int32_t kMaxSupportedLicenseeVersion = kCurrentLicenseeVersion;

/**
 * UE4 legacy object version gates
 * (Specifications/04-Versioning.md section 3.2).
 */
namespace ue4_version {
inline constexpr std::int32_t kOldestLoadable = 214;
inline constexpr std::int32_t kWorldLevelInfo = 224;
inline constexpr std::int32_t kAddedCookedToUClass = 241;
inline constexpr std::int32_t kAddedChunkId = 278;
inline constexpr std::int32_t kArrayPropertyInnerTags = 282;
inline constexpr std::int32_t kChunkIdsArray = 326;
inline constexpr std::int32_t kEngineVersionObject = 336;
inline constexpr std::int32_t kSerializeInterfacesAfterLinking = 361;
inline constexpr std::int32_t kLoadForEditorGame = 365;
inline constexpr std::int32_t kTextHistory = 368;
inline constexpr std::int32_t kSoftPackageReferences = 384;
inline constexpr std::int32_t kCasePreservingName = 400;
inline constexpr std::int32_t kTextHistoryDateTimeZone = 422;
inline constexpr std::int32_t kStructGuidInPropertyTag = 441;
inline constexpr std::int32_t kCompatibleEngineVersion = 444;
inline constexpr std::int32_t kSerializeBlueprintEventGraphFastCallsInUFunction = 451;
inline constexpr std::int32_t kSerializeTextInPackages = 459;
inline constexpr std::int32_t kNativeImmutableStructs = 466;
inline constexpr std::int32_t kCookedAssetsInEditor = 485;
inline constexpr std::int32_t kInnerArrayTagInfo = 500;
inline constexpr std::int32_t kPropertyGuidInTag = 503;
inline constexpr std::int32_t kNameHashesSerialized = 504;
inline constexpr std::int32_t kPreloadDependencies = 507;
inline constexpr std::int32_t kTemplateIndex = 508;
inline constexpr std::int32_t kSetMapTagSupport = 509;
inline constexpr std::int32_t kSearchableNames = 510;
inline constexpr std::int32_t k64BitExportMapSizes = 511;
inline constexpr std::int32_t kSoftObjectPath = 514;
inline constexpr std::int32_t kLocalizationId = 516;
inline constexpr std::int32_t kPackageOwner = 518;
inline constexpr std::int32_t kNonOuterPackageImport = 520;
inline constexpr std::int32_t kAssetRegistryDependencyFlags = 521;
inline constexpr std::int32_t kCorrectLicenseeFlag = 522;
inline constexpr std::int32_t kAutomaticVersion = 522;
inline constexpr std::int32_t kAutomaticVersionPlusOne = 523;
} // namespace ue4_version

/**
 * UE5 object version gates
 * (Specifications/04-Versioning.md section 3.1).
 */
namespace ue5_version {
inline constexpr std::int32_t kInitial = 1000;
inline constexpr std::int32_t kNamesReferencedFromExportData = 1001;
inline constexpr std::int32_t kPayloadToc = 1002;
inline constexpr std::int32_t kOptionalResources = 1003;
inline constexpr std::int32_t kLargeWorldCoordinates = 1004;
inline constexpr std::int32_t kRemoveObjectExportPackageGuid = 1005;
inline constexpr std::int32_t kTrackObjectExportIsInherited = 1006;
inline constexpr std::int32_t kSoftObjectPathRemoveAssetPathFNames = 1007;
inline constexpr std::int32_t kAddSoftObjectPathList = 1008;
inline constexpr std::int32_t kDataResources = 1009;
inline constexpr std::int32_t kScriptSerializationOffset = 1010;
inline constexpr std::int32_t kPropertyTagExtension = 1011;
inline constexpr std::int32_t kPropertyTagCompleteTypeName = 1012;
inline constexpr std::int32_t kAssetRegistryPackageBuildDependencies = 1013;
inline constexpr std::int32_t kMetadataSerializationOffset = 1014;
inline constexpr std::int32_t kVerseCells = 1015;
inline constexpr std::int32_t kPackageSavedHash = 1016;
inline constexpr std::int32_t kOsSubObjectShadowSerialization = 1017;
inline constexpr std::int32_t kImportTypeHierarchies = 1018;
inline constexpr std::int32_t kAutomaticVersion = 1018;
} // namespace ue5_version

/**
 * Package flags from Specifications/03-Package-Summary.md section 6.
 */
namespace package_flags {
inline constexpr std::uint32_t kNone = 0x00000000U;
inline constexpr std::uint32_t kNewlyCreated = 0x00000001U;
inline constexpr std::uint32_t kClientOptional = 0x00000002U;
inline constexpr std::uint32_t kServerSideOnly = 0x00000004U;
inline constexpr std::uint32_t kCompiledIn = 0x00000010U;
inline constexpr std::uint32_t kForDiffing = 0x00000020U;
inline constexpr std::uint32_t kEditorOnly = 0x00000040U;
inline constexpr std::uint32_t kDeveloper = 0x00000080U;
inline constexpr std::uint32_t kUncookedOnly = 0x00000100U;
inline constexpr std::uint32_t kCooked = 0x00000200U;
inline constexpr std::uint32_t kContainsNoAsset = 0x00000400U;
inline constexpr std::uint32_t kNotExternallyReferenceable = 0x00000800U;
inline constexpr std::uint32_t kAccessSpecifierEpicInternal = 0x00001000U;
inline constexpr std::uint32_t kUnversionedProperties = 0x00002000U;
inline constexpr std::uint32_t kContainsMapData = 0x00004000U;
inline constexpr std::uint32_t kIsSaving = 0x00008000U;
inline constexpr std::uint32_t kCompiling = 0x00010000U;
inline constexpr std::uint32_t kContainsMap = 0x00020000U;
inline constexpr std::uint32_t kRequiresLocalizationGather = 0x00040000U;
inline constexpr std::uint32_t kLoadUncooked = 0x00080000U;
inline constexpr std::uint32_t kPlayInEditor = 0x00100000U;
inline constexpr std::uint32_t kContainsScript = 0x00200000U;
inline constexpr std::uint32_t kDisallowExport = 0x00400000U;
inline constexpr std::uint32_t kCookGenerated = 0x08000000U;
inline constexpr std::uint32_t kRuntimeGenerated = 0x20000000U;
inline constexpr std::uint32_t kReloadingForCooker = 0x40000000U;
inline constexpr std::uint32_t kFilterEditorOnly = 0x80000000U;

/** Flags masked out of effective package flags. */
inline constexpr std::uint32_t kTransientMask = kNewlyCreated | kIsSaving | kReloadingForCooker;
/** Flags that are unsupported when serializing or modifying a package. */
inline constexpr std::uint32_t kForbiddenMask =
    kCooked | kUnversionedProperties | kLoadUncooked | kCookGenerated | kFilterEditorOnly;
} // namespace package_flags

/**
 * Custom-version GUID keys from Specifications/04-Versioning.md section 4.1.
 */
inline constexpr Guid kBlueprintsObjectVersionKey{0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U,
                                                  0x36FD4AA2U};
inline constexpr Guid kBuildObjectVersionKey{0xE1C64328U, 0xA22C4D53U, 0xA36C8E86U, 0x6417BD8CU};
inline constexpr Guid kCoreObjectVersionKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
inline constexpr Guid kEditorObjectVersionKey{0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
inline constexpr Guid kFrameworkObjectVersionKey{0xCFFC743FU, 0x43B04480U, 0x939114DFU,
                                                 0x171D2073U};
inline constexpr Guid kEnterpriseObjectVersionKey{0x9DFFBCD6U, 0x494F0158U, 0xE2211282U,
                                                  0x3C92A888U};
inline constexpr Guid kReleaseObjectVersionKey{0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U};
inline constexpr Guid kFortniteMainBranchObjectVersionKey{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                          0x0DEAC7D6U};
inline constexpr Guid kFortniteValkyrieBranchObjectVersionKey{0x8DBC2C5BU, 0x54A743E0U, 0xA768FCBBU,
                                                              0x7DA29060U};
inline constexpr Guid kFortniteSeasonBranchObjectVersionKey{0x5B4C06B7U, 0x24634AF8U, 0x805BBF70U,
                                                            0xCDF5D0DDU};
inline constexpr Guid kFortniteReleaseBranchCustomObjectVersionKey{0xE7086368U, 0x6B234C58U,
                                                                   0x84391B70U, 0x16265E91U};
inline constexpr Guid kUe5MainStreamObjectVersionKey{0x697DD581U, 0xE64F41ABU, 0xAA4A51ECU,
                                                     0xBEB7B628U};
inline constexpr Guid kUe5ReleaseStreamObjectVersionKey{0xD89B5E42U, 0x24BD4D46U, 0x8412ACA8U,
                                                        0xDF641779U};
inline constexpr Guid kUe5SpecialProjectStreamObjectVersionKey{0x59DA5D52U, 0x12324948U,
                                                               0xB8785978U, 0x70B8E98BU};
inline constexpr Guid kAssetRegistryVersionKey{0x717F9EE7U, 0xE9B0493AU, 0x88B39132U, 0x1B388107U};
inline constexpr Guid kSoundSubmixCustomVersionKey{0x79D25301U, 0x47AF41F8U, 0xADCF10E7U,
                                                   0x97415C16U};
inline constexpr Guid kRenderingObjectVersionKey{0x12F88B9FU, 0x88754AFCU, 0xA67CD90CU,
                                                 0x383ABD29U};
inline constexpr Guid kAnimObjectVersionKey{0xAF43A65DU, 0x7FD34947U, 0x98733E8EU, 0xD9C1BB05U};
inline constexpr Guid kAnimPhysObjectVersionKey{0x29E575DDU, 0xE0A34627U, 0x9D10D276U, 0x232CDCEAU};
inline constexpr Guid kPhysicsObjectVersionKey{0x78F01B33U, 0xEBEA4F98U, 0xB9B484EAU, 0xCCB95AA2U};
inline constexpr Guid kExternalPhysicsCustomObjectVersionKey{0x35F94A83U, 0xE258406CU, 0xA31809F5U,
                                                             0x9610247CU};
inline constexpr Guid kExternalPhysicsMaterialCustomObjectVersionKey{0xB68FC16EU, 0x8B1B42E2U,
                                                                     0xB453215CU, 0x058844FEU};
inline constexpr Guid kDestructionObjectVersionKey{0x174F1F0BU, 0xB4C645A5U, 0xB13F2EE8U,
                                                   0xD0FB917DU};
inline constexpr Guid kCineCameraObjectVersionKey{0xB2E18506U, 0x4273CFC2U, 0xA54EF4BBU,
                                                  0x758BBA07U};
inline constexpr Guid kNiagaraObjectVersionKey{0xF2AED0ACU, 0x9AFE416FU, 0x8664AA7FU, 0xFA26D6FCU};
inline constexpr Guid kMediaFrameworkObjectVersionKey{0x6F0ED827U, 0xA6094895U, 0x9C91998DU,
                                                      0x90180EA4U};
inline constexpr Guid kVirtualProductionObjectVersionKey{0x64F58936U, 0xFD1B42BAU, 0xBA967289U,
                                                         0xD5D0FA4EU};
inline constexpr Guid kPlatformObjectVersionKey{0x6631380FU, 0x2D4D43E0U, 0x8009CF27U, 0x6956A95AU};
inline constexpr Guid kSequencerObjectVersionKey{0x7B5AE74CU, 0xD2704C10U, 0xA9585798U,
                                                 0x0B212A5AU};
inline constexpr Guid kMobileObjectVersionKey{0xB02B49B5U, 0xBB2044E9U, 0xA30432B7U, 0x52E40360U};
inline constexpr Guid kNetworkingObjectVersionKey{0xA4E4105CU, 0x59A149B5U, 0xA7C540C4U,
                                                  0x547EDFEEU};
inline constexpr Guid kOnlineObjectVersionKey{0x39C831C9U, 0x5AE647DCU, 0x9A449C17U, 0x3E1C8E7CU};
inline constexpr Guid kVRObjectVersionKey{0xD7296918U, 0x1DD64BDDU, 0x9DE264A8U, 0x3CC13884U};
inline constexpr Guid kLoadTimesObjectVersionKey{0xC2A15278U, 0xBFE74AFEU, 0x6C1790FFU,
                                                 0x531DF755U};
inline constexpr Guid kGeometryObjectVersionKey{0x6EACA3D4U, 0x40EC4CC1U, 0xB7868BEDU, 0x09428FC5U};
inline constexpr Guid kReflectionCaptureObjectVersionKey{0x6B266CECU, 0x1EC74B8FU, 0xA30BE4D9U,
                                                         0x0942FC07U};
inline constexpr Guid kAutomationObjectVersionKey{0x0DF73D61U, 0xA23F47EAU, 0xB72789E9U,
                                                  0x0C41499AU};
// WorldSettings custom-version stream (format compatibility matrix, section 5).
inline constexpr Guid kWorldSettingVersionKey{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
inline constexpr Guid kLegacyFOptionPropertyCustomVersionKey{0x68C409FCU, 0x70954986U, 0x8963ACD2U,
                                                             0xC4865183U};

/**
 * Custom-version numeric gate values and latest revisions documented by
 * Specifications/04-Versioning.md sections 4.1 and 9 and
 * Specifications/28-Compatibility-Matrix.md section 5.
 */
namespace custom_version {
inline constexpr std::int32_t kBlueprintsEdGraphPinOptimized = 4;
inline constexpr std::int32_t kBlueprintsAdvancedContainerSupport = 6;
inline constexpr std::int32_t kBlueprintsLatest = 10;
inline constexpr std::int32_t kBlueprintsDisallowObjectConfigVars = 10;
inline constexpr std::int32_t kBuildLatest = 0;
inline constexpr std::int32_t kEditorRootMetaDataSupport = 3;
inline constexpr std::int32_t kEditorTextFormatArgumentDataIsVariant = 5;
inline constexpr std::int32_t kEditorUPropertryForMeshSection = 10;
inline constexpr std::int32_t kEditorStableUserDefinedEnumDisplayNames = 13;
inline constexpr std::int32_t kEditorUPropertryForMeshSectionSerialize = 15;
inline constexpr std::int32_t kEditorAddedAlwaysSignNumberFormattingOption = 21;
inline constexpr std::int32_t kEditorStaticMeshDeprecatedRawMesh = 28;
inline constexpr std::int32_t kEditorCultureInvariantTextSerializationKeyStability = 32;
inline constexpr std::int32_t kEditorSkeletalMeshSourceDataSupport16bitOfMaterialNumber = 40;
inline constexpr std::int32_t kEditorLatest = 40;
inline constexpr std::int32_t kCoreMaterialInputNativeSerialize = 1;
inline constexpr std::int32_t kCoreEnumProperties = 2;
inline constexpr std::int32_t kCoreFProperties = 4;
inline constexpr std::int32_t kCoreLatest = 4;
inline constexpr std::int32_t kFrameworkMoveCompressedAnimDataToTheDDC = 5;
inline constexpr std::int32_t kFrameworkRemoveSoundWaveCompressionName = 12;
inline constexpr std::int32_t kFrameworkEdGraphPinContainerType = 26;
inline constexpr std::int32_t kFrameworkChangeAssetPinsToString = 27;
inline constexpr std::int32_t kFrameworkLocalVariablesBlueprintVisible = 28;
inline constexpr std::int32_t kFrameworkRemoveUFieldNext = 29;
inline constexpr std::int32_t kFrameworkUserDefinedStructsBlueprintVisible = 30;
inline constexpr std::int32_t kFrameworkPinsStoreFName = 31;
inline constexpr std::int32_t kFrameworkUserDefinedStructsStoreDefaultInstance = 32;
inline constexpr std::int32_t kFrameworkBlueprintGeneratedClassIsAlwaysAuthoritative = 35;
inline constexpr std::int32_t kFrameworkStoringUCSSerializationIndex = 37;
inline constexpr std::int32_t kFrameworkLatest = 37;
inline constexpr std::int32_t kEnterpriseBookmarkExtensibilityUpgrade = 2;
inline constexpr std::int32_t kEnterpriseAddedParametricSurfaceData = 11;
inline constexpr std::int32_t kEnterpriseLatest = 11;
inline constexpr std::int32_t kReleaseLevelTransArrayConvertedToTArray = 3;
inline constexpr std::int32_t kReleaseConvertHlodScreenSize = 6;
inline constexpr std::int32_t kReleaseMaterialLayersParameterSerializationRefactor = 11;
inline constexpr std::int32_t kReleasePropertiesSerializeRepCondition = 21;
inline constexpr std::int32_t kReleaseFieldPathOwnerSerialization = 30;
inline constexpr std::int32_t kReleasePinTypeIncludesUObjectWrapperFlag = 32;
inline constexpr std::int32_t kReleaseGeometryCollectionCacheRemovesMassToLocal = 44;
inline constexpr std::int32_t kReleaseLatest = 44;
inline constexpr std::int32_t kWorldSettingDeprecatedEnableHierarchicalLodSystem = 1;
inline constexpr std::int32_t kWorldSettingVersionPlusOne = 2;
inline constexpr std::int32_t kWorldSettingLatest = 1;
inline constexpr std::int32_t kLegacyFOptionPropertyBeforeCustomVersionWasAdded = 0;
inline constexpr std::int32_t kLegacyFOptionPropertyConditionalSerializeValue = 1;
inline constexpr std::int32_t kLegacyFOptionPropertyAlwaysSavingIsSetForFObjectProperty = 2;
inline constexpr std::int32_t kLegacyFOptionPropertyRemoveIsValueNonNullablePointerHack = 3;
inline constexpr std::int32_t kLegacyFOptionPropertyLatest = 3;
inline constexpr std::int32_t kFortniteMainWidgetStopDuplicatingAnimations = 21;
inline constexpr std::int32_t kFortniteMainFortMappedCookedAnimation = 26;
inline constexpr std::int32_t kFortniteMainFieldPathOwnerSerialization = 33;
inline constexpr std::int32_t kFortniteMainBpgcCookedEditorTags = 57;
inline constexpr std::int32_t kFortniteMainLevelInstanceActorGuidSerialize = 66;
inline constexpr std::int32_t kFortniteMainWorldPartitionStreamingCellsNamingShortened = 76;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeContentBundleGuid = 77;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeActorIsRuntimeOnly = 78;
inline constexpr std::int32_t kFortniteMainWorldPartitionHlodActorUseSourceCellGuid = 83;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorFilter = 86;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorClassDescSerialize = 88;
inline constexpr std::int32_t kFortniteMainWorldPartitionPrivateDataLayers = 90;
inline constexpr std::int32_t kFortniteMainLevelInstanceActorDescDeltaSerializeFilter = 92;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeInvalidBounds = 96;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeEditorOnlyReferences =
    98;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeSoftObjectPathSupport =
    99;
inline constexpr std::int32_t kFortniteMainWorldPartitionClassDescGuidTransient = 100;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescIsMainWorldOnly = 101;
inline constexpr std::int32_t kFortniteMainWorldPartitionRuntimeSpatialHashCVarOverrides = 104;
inline constexpr std::int32_t kFortniteMainWorldPartitionDataLayersLogicOperatorAdded = 117;
inline constexpr std::int32_t kFortniteMainAddDataLayerInstanceExternalPackage = 123;
inline constexpr std::int32_t kFortniteMainLevelInstancePropertyOverrides = 138;
inline constexpr std::int32_t kFortniteMainLevelInstanceStaticLightingSupport = 150;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeEditorBounds = 156;
inline constexpr std::int32_t kFortniteMainMaterialInputUsesLinearColor = 171;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeRelativeTransform = 177;
inline constexpr std::int32_t kFortniteMainResetLevelInstanceHlodRelevancy = 184;
inline constexpr std::int32_t kFortniteMainSoftObjectPathUtf8SubPaths = 192;
inline constexpr std::int32_t kFortniteMainSoftObjectPathTrailingNulsMaintained = 193;
inline constexpr std::int32_t kFortniteMainUpgradeWidgetBlueprintLegacySequencePlayer = 201;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorComponentDesc = 222;
inline constexpr std::int32_t kFortniteMainWorldPartitionDataLayerDefaultRuntimeState = 229;
inline constexpr std::int32_t kFortniteMainEnumUnderlyingType = 255;
inline constexpr std::int32_t kFortniteMainAddDevNotesToFText = 260;
inline constexpr std::int32_t kFortniteMainDynamicDelegatePayloads = 262;
inline constexpr std::int32_t kFortniteMainCompactDynamicDelegatePayloads = 263;
inline constexpr std::int32_t kFortniteMainWorldPartitionActorDescSerializeAbsoluteTransformFlags =
    271;
inline constexpr std::int32_t kFortniteMainSkeletalMeshPolygonWireframe = 273;
inline constexpr std::int32_t kFortniteMainLatest = 273;
inline constexpr std::int32_t kFortniteValkyrieLatest = 8;

inline constexpr std::int32_t kFortniteSeasonRemappedEvaluateWorldPositionOffsetInRayTracing = 4;
inline constexpr std::int32_t kFortniteSeasonAddedWorldDataLayersActorDesc = 1;
inline constexpr std::int32_t kFortniteSeasonFixedDataLayerInstanceDesc = 2;
inline constexpr std::int32_t kFortniteSeasonWorldPartitionActorDescSerializeDataLayerAssets = 3;
inline constexpr std::int32_t kFortniteSeasonWorldPartitionActorDescNativeBaseClassSerialization =
    5;
inline constexpr std::int32_t kFortniteSeasonWorldPartitionActorDescTagsSerialization = 6;
inline constexpr std::int32_t kFortniteSeasonWorldPartitionActorDescPropertyMapSerialization = 7;
inline constexpr std::int32_t kFortniteSeasonAddShapeIsProbe = 8;
inline constexpr std::int32_t kFortniteSeasonPhysicsAssetNewSolverSettings = 9;
inline constexpr std::int32_t kFortniteSeasonChaosGeometryCollectionSaveLevelsAttribute = 10;
inline constexpr std::int32_t kFortniteSeasonWorldPartitionActorDescActorTransformSerialization =
    11;
inline constexpr std::int32_t kFortniteSeasonChaosImplicitObjectUnionLeafObjectsToInt32 = 12;
inline constexpr std::int32_t kFortniteSeasonCvdSerializationFixMissingSerializationProperties = 13;
inline constexpr std::int32_t kFortniteSeasonEnhancedInputMappingContextProfileMappingsUpdate = 14;
inline constexpr std::int32_t kFortniteSeasonSceneGraphExternalOwnedEntities = 15;
inline constexpr std::int32_t kFortniteSeasonLatest = 15;
inline constexpr std::int32_t kFortniteReleaseActorComponentUcsModifiedPropertiesSparseStorage = 4;
inline constexpr std::int32_t kFortniteReleaseUafVariableScopeAdded = 21;
inline constexpr std::int32_t kFortniteReleaseLatest = 21;

inline constexpr std::int32_t kUe5ReleaseWorldPartitionActorDescSerializeHlodInfo = 2;
inline constexpr std::int32_t kUe5ReleaseLevelInstanceSerializeRuntimeBehavior = 4;
inline constexpr std::int32_t kUe5ReleaseWorldPartitionActorDescSerializeActorFolderPath = 6;
inline constexpr std::int32_t kUe5ReleasePackedLevelInstanceBoundsFix = 10;
inline constexpr std::int32_t kUe5ReleaseTextFormatArgumentData64bitSupport = 12;
inline constexpr std::int32_t kUe5ReleaseMaterialLayerStacksAreNotParameters = 13;
inline constexpr std::int32_t kUe5ReleaseMaterialInterfaceSavedCachedData = 14;
inline constexpr std::int32_t kUe5ReleaseAddLevelActorPackagingScheme = 16;
inline constexpr std::int32_t kUe5ReleaseWorldPartitionActorDescSerializeAttachParent = 17;
inline constexpr std::int32_t kUe5ReleaseConvertedActorGridPlacementToSpatiallyLoadedFlag = 18;
inline constexpr std::int32_t kUe5ReleaseActorGridPlacementDeprecateDefaultValueFixup = 19;
inline constexpr std::int32_t kUe5ReleaseAddLevelActorFolders = 21;
inline constexpr std::int32_t kUe5ReleaseLargeWorldCoordinates = 28;
inline constexpr std::int32_t kUe5ReleaseBlueprintPinsUseRealNumbers = 29;
inline constexpr std::int32_t kUe5ReleaseSerializeFloatPinDefaultValuesAsSinglePrecision = 36;
inline constexpr std::int32_t
    kUe5ReleaseWorldPartitionActorDescSerializeActorIsListedInSceneOutliner = 46;
inline constexpr std::int32_t kUe5ReleaseWorldPartitionExternalDataLayers = 48;
inline constexpr std::int32_t kUe5ReleaseWorldPartitionAddStandaloneHlodSupport = 55;
inline constexpr std::int32_t kUe5ReleaseRemovedSmartNameContainerPayload = 64;
inline constexpr std::int32_t kUe5ReleaseAudioSectionPlayUntilFinished = 68;
inline constexpr std::int32_t kUe5ReleaseLatest = 68;

inline constexpr std::int32_t kUe5MainWorldPartitionActorDescSerializeDataLayers = 8;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescSerializeActorLabel = 22;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescSerializeArchivePersistent = 23;
inline constexpr std::int32_t kUe5MainSerializeMeshDescriptionBase = 25;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescSerializeHlodInfo = 27;
inline constexpr std::int32_t kUe5MainSparseClassDataStructSerialization = 33;
inline constexpr std::int32_t kUe5MainPackedLevelInstanceBoundsFix = 34;
inline constexpr std::int32_t kUe5MainMaterialSavedCachedData = 36;
inline constexpr std::int32_t kUe5MainWorldPartitionStreamingCellsNamingShortened = 39;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescGetStreamingBounds = 40;
inline constexpr std::int32_t kUe5MainEdGraphPinSourceIndex = 50;
inline constexpr std::int32_t kUe5MainVirtualizedBulkDataHaveUniqueGuids = 51;
inline constexpr std::int32_t kUe5MainSoundWaveVirtualizationUpdate = 66;
inline constexpr std::int32_t kUe5MainWorldPartitionSerializeStreamingPolicyOnCook = 74;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescRemoveBoundsRelevantSerialization = 75;
inline constexpr std::int32_t kUe5MainWorldPartitionActorDescActorAndClassPaths = 88;
inline constexpr std::int32_t kUe5MainIncreasedSkinWeightPrecision = 90;
inline constexpr std::int32_t kUe5MainMaterialInstanceBasePropertyOverridesThinSurface = 99;
inline constexpr std::int32_t kUe5MainUafBindableValueBindingInstancedStruct = 127;
inline constexpr std::int32_t kUe5MainLatest = 127;

inline constexpr std::int32_t kUe5SpecialProjectSerializeActorLabelInCookedBuilds = 4;
inline constexpr std::int32_t kUe5SpecialProjectConvertWorldPartitionHlodsCellsToName = 5;
inline constexpr std::int32_t kUe5SpecialProjectStateTreeGlobalParameterChanges = 9;
inline constexpr std::int32_t kUe5SpecialProjectLatest = 9;
inline constexpr std::int32_t kAssetRegistryHardSoftDependencies = 1;
inline constexpr std::int32_t kAssetRegistryAddedDependencyFlags = 7;
inline constexpr std::int32_t kAssetRegistryClassPaths = 14;
inline constexpr std::int32_t kAssetRegistryRemoveAssetPathFNames = 15;
inline constexpr std::int32_t kAssetRegistryAddedHeader = 16;
inline constexpr std::int32_t kAssetRegistryTagSetMapSupports64BitStringNum = 23;
inline constexpr std::int32_t kAssetRegistryMemoryMappedTagDataStore = 24;
inline constexpr std::int32_t kAssetRegistryLatest = 24;
inline constexpr std::int32_t kSoundSubmixMigrateModulatedSendProperties = 1;
inline constexpr std::int32_t kSoundSubmixConvertLinearModulatorsToDb = 2;
inline constexpr std::int32_t kSoundSubmixLatest = 2;
inline constexpr std::int32_t kRenderingMaterialAttributeLayerParameters = 21;
inline constexpr std::int32_t kRenderingMaterialShaderMapIdSerialization = 36;
inline constexpr std::int32_t kRenderingStaticMeshSectionForceOpaqueField = 37;
inline constexpr std::int32_t kRenderingNaniteForceMaterialUsage = 47;
inline constexpr std::int32_t kRenderingAddedMaterialExpressionIncludesHash = 48;
inline constexpr std::int32_t kRenderingDeprecatedHighResSourceMesh = 49;
inline constexpr std::int32_t kRenderingLatest = 49;
inline constexpr std::int32_t kAnimStoreMarkerNamesOnSkeleton = 2;
inline constexpr std::int32_t kAnimUnlimitedBoneInfluences = 5;
inline constexpr std::int32_t kAnimLatest = 15;
inline constexpr std::int32_t kAnimPhysLatest = 17;
inline constexpr std::int32_t kPhysicsGeometryCollectionConvexDefaults = 20;
inline constexpr std::int32_t kPhysicsVersionPlusOne = 21;
inline constexpr std::int32_t kPhysicsLatest = 20;
inline constexpr std::int32_t kExternalPhysicsLatest = 41;
inline constexpr std::int32_t kExternalPhysicsMaterialLatest = 1;
inline constexpr std::int32_t kDestructionLatest = 10;
inline constexpr std::int32_t kCineCameraLatest = 1;
inline constexpr std::int32_t kNiagaraLatest = 1;
inline constexpr std::int32_t kMediaFrameworkLatest = 2;
inline constexpr std::int32_t kVirtualProductionLatest = 1;
inline constexpr std::int32_t kPlatformLatest = 0;
inline constexpr std::int32_t kSequencerSpawnableImprovements = 13;
inline constexpr std::int32_t kSequencerVersionPlusOne = 14;
inline constexpr std::int32_t kSequencerLatest = 13;
inline constexpr std::int32_t kMobileLatest = 3;
inline constexpr std::int32_t kNetworkingLatest = 0;
inline constexpr std::int32_t kOnlineLatest = 0;
inline constexpr std::int32_t kVRLatest = 3;
inline constexpr std::int32_t kLoadTimesLatest = 1;
inline constexpr std::int32_t kGeometryLatest = 3;
inline constexpr std::int32_t kReflectionCaptureLatest = 1;
inline constexpr std::int32_t kAutomationLatest = 1;
} // namespace custom_version

/**
 * Evaluates a documented read-side custom-version gate from an explicitly
 * supplied logical revision and presence flag.
 *
 * Use for keys whose GUIDs are not enumerated by the specifications, where the
 * caller already holds the logical stream value and presence. An absent stream
 * is inactive.
 *
 * @param has_version True when the stored stream entry was present.
 * @param version Stored revision value when has_version is true.
 * @param threshold Documented gate ordinal.
 * @return True when has_version is true and version >= threshold.
 */
inline bool custom_version_gate_at_least(bool has_version, std::int32_t version,
                                         std::int32_t threshold) noexcept {
    return has_version && version >= threshold;
}

/**
 * Evaluates a documented read-side custom-version gate from an optional stored
 * revision. A missing entry is an inactive gate.
 *
 * @param stored_version Optional stored revision value.
 * @param threshold Documented gate ordinal.
 * @return True when stored_version is present and at least threshold.
 */
inline bool custom_version_gate_at_least(const std::optional<std::int32_t>& stored_version,
                                         std::int32_t threshold) noexcept {
    return stored_version.has_value() && *stored_version >= threshold;
}

/**
 * Single custom version entry from the package summary.
 */
struct CustomVersionEntry {
    /** Custom version GUID key. */
    Guid key;
    /** Custom version numeric value. */
    std::int32_t version = 0;
    /** Optional friendly name string. */
    FString friendly_name;
    /** True when friendly_name was serialized. */
    bool has_friendly_name = false;

    friend bool operator==(const CustomVersionEntry& left,
                           const CustomVersionEntry& right) = default;
};

/**
 * Ordered collection of custom version entries with lookup and I/O helpers.
 */
class CustomVersionContainer {
  public:
    CustomVersionContainer() = default;

    /** Returns entries in serialized order. */
    const std::vector<CustomVersionEntry>& entries() const noexcept {
        return entries_;
    }
    /** Returns mutable access to entries. */
    std::vector<CustomVersionEntry>& entries() noexcept {
        return entries_;
    }
    /** Returns true when there are no entries. */
    bool empty() const noexcept {
        return entries_.empty();
    }
    /** Returns the number of entries. */
    std::size_t size() const noexcept {
        return entries_.size();
    }

    /**
     * Finds the first entry matching key.
     *
     * @param key GUID to look up.
     * @return Entry pointer or nullptr when absent.
     */
    const CustomVersionEntry* find(const Guid& key) const noexcept;
    /**
     * Looks up a version value by key.
     *
     * @param key GUID to look up.
     * @return Version value or std::nullopt when absent.
     */
    std::optional<std::int32_t> version(const Guid& key) const noexcept;
    /**
     * Updates an existing entry's version or appends a new entry.
     *
     * @param key Custom version GUID.
     * @param version New version value.
     */
    void set(const Guid& key, std::int32_t version);
    /**
     * Appends an entry without deduplication.
     *
     * @param entry Entry to append.
     */
    void add(CustomVersionEntry entry);
    /**
     * Returns a copy of entries stably sorted by GUID.
     */
    std::vector<CustomVersionEntry> sorted_entries() const;

    /**
     * Reads custom version entries for a packable legacy version.
     *
     * Clears the container first. For legacy_file_version == -1 no entries are
     * read; for versions greater than -2 the container is malformed.
     *
     * @param reader Reader positioned at the container.
     * @param legacy_file_version Legacy file version value.
     * @param limits Parsing limits.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t legacy_file_version, const ParseLimits& limits);
    /**
     * Serializes custom version entries for a packable legacy version.
     *
     * @param writer Destination writer.
     * @param legacy_file_version Legacy file version value.
     * @return Empty Status on success or an encoding error.
     */
    Status write(BinaryWriter& writer, std::int32_t legacy_file_version) const;

  private:
    std::vector<CustomVersionEntry> entries_;
};

/**
 * Global package file versions stored in the summary.
 */
struct PackageFileVersion {
    /** Legacy file version value. */
    std::int32_t legacy_file_version = kCurrentLegacyFileVersion;
    /** Legacy UE3 version value. */
    std::int32_t legacy_ue3_version = kLegacyUE3VersionCurrent;
    /** UE4 object version, or 0 when absent. */
    std::int32_t ue4 = kCurrentUE4Version;
    /** UE5 object version, or 0 when absent. */
    std::int32_t ue5 = kCurrentUE5Version;
    /** Licensee version. */
    std::int32_t licensee = kCurrentLicenseeVersion;
    /** True when the legacy UE3 version field is serialized. */
    bool legacy_ue3_field_present = true;
    /** True when the UE5 version field is serialized. */
    bool ue5_field_present = true;

    /** Returns ue4 >= threshold. */
    bool ue4_at_least(std::int32_t threshold) const noexcept {
        return ue4 >= threshold;
    }
    /** Returns ue5 >= threshold. */
    bool ue5_at_least(std::int32_t threshold) const noexcept {
        return ue5 >= threshold;
    }
    /** Returns legacy_file_version <= threshold. */
    bool legacy_at_most(std::int32_t threshold) const noexcept {
        return legacy_file_version <= threshold;
    }
    /** Returns legacy_file_version >= threshold. */
    bool legacy_at_least(std::int32_t threshold) const noexcept {
        return legacy_file_version >= threshold;
    }
    /** Returns true when ue4, ue5, and licensee versions are all zero. */
    bool is_unversioned_native() const noexcept {
        return ue4 == 0 && ue5 == 0 && licensee == 0;
    }
};

/**
 * Unpacked legacy file version value and optional packed offset-table location.
 */
struct LegacyFileVersionUnpacked {
    /** Decoded signed legacy file version. */
    std::int32_t legacy_file_version = kCurrentLegacyFileVersion;
    /** Offset table location packed into the legacy version word. */
    std::int64_t offset_table_offset = 0;
    /** True when a nonzero offset table location was packed. */
    bool had_packed_offset = false;
};

/**
 * Unpacks a raw legacy file version integer into version and offset fields.
 *
 * @param raw_value Raw int32 legacy file version value.
 * @return Unpacked fields, always successful.
 */
ValueResult<LegacyFileVersionUnpacked> unpack_legacy_file_version(std::int32_t raw_value);
/**
 * Packs a legacy file version and offset table location into one int32.
 *
 * @param legacy_file_version Legacy version in [-256, -1] when an offset is packed.
 * @param offset_table_offset Offset in [0, 0x7FFFFF); 0 returns the version unchanged.
 * @return Packed value or invalid_argument Error for out-of-range input.
 */
ValueResult<std::int32_t> pack_legacy_file_version(std::int32_t legacy_file_version,
                                                   std::int64_t offset_table_offset);

/**
 * Optional registered custom-version validator predicate.
 *
 * Invoked during comparison with the stored revision and the full stored
 * custom-version container. Returning false classifies the entry as Invalid.
 * A null validator accepts any int32 stored revision.
 */
using CustomVersionValidator = bool (*)(std::int32_t stored_version,
                                        const CustomVersionContainer& all_stored) noexcept;

/**
 * Registered custom version descriptor used for validation.
 */
struct RegisteredCustomVersion {
    /** Registered custom version GUID key. */
    Guid key;
    /** Human-readable registered name. */
    const char* name;
    /** Highest supported version when has_latest_supported is true. */
    std::int32_t latest_supported;
    /** True when latest_supported bounds the version value. */
    bool has_latest_supported;
    /** Optional validator predicate; null accepts any stored int32 revision. */
    CustomVersionValidator validator = nullptr;
};

/**
 * Returns the static built-in table of registered custom versions.
 */
const std::vector<RegisteredCustomVersion>& registered_custom_versions();
/**
 * Finds one built-in or caller-registered custom version by GUID key.
 *
 * @param key GUID key to look up.
 * @return Matching descriptor or std::nullopt when unknown. The name pointer
 *         remains valid for the process lifetime.
 */
std::optional<RegisteredCustomVersion> find_registered_custom_version(const Guid& key);
/**
 * Returns all built-in and caller-registered custom version descriptors.
 *
 * @return Snapshot copy of the registration table.
 */
std::vector<RegisteredCustomVersion> all_registered_custom_versions();
/**
 * Registers a custom version descriptor for subsequent package validation.
 *
 * Registration is process-global and thread-safe. A repeated identical
 * registration is idempotent; a conflicting descriptor for an existing key is
 * rejected without changing the existing entry.
 *
 * @param key Custom version GUID key.
 * @param name Non-empty registered display name.
 * @param latest_supported Highest supported revision when bounded.
 * @param has_latest_supported True to enforce the latest supported revision.
 * @return Empty Status on success, or invalid_argument Error.
 */
Status register_custom_version(const Guid& key, std::string name, std::int32_t latest_supported,
                               bool has_latest_supported);
/**
 * Registers a custom version descriptor with an optional validator predicate.
 *
 * @param key Custom version GUID key.
 * @param name Non-empty registered display name.
 * @param latest_supported Highest supported revision when bounded.
 * @param has_latest_supported True to enforce the latest supported revision.
 * @param validator Optional validator predicate; null accepts any int32.
 * @return Empty Status on success, or invalid_argument Error.
 */
Status register_custom_version_with_validator(const Guid& key, std::string name,
                                              std::int32_t latest_supported,
                                              bool has_latest_supported,
                                              CustomVersionValidator validator);
/** Checks a single declaration. Unknown keys are allowed and optionally diagnosed. */
Status validate_custom_version(const Guid& key, std::int32_t version, Diagnostics* diagnostics);
/**
 * Validates custom version entries against known versions.
 *
 * Missing keys (unknown GUIDs) produce warnings and are preserved. Registered
 * keys reject stored values above latest_supported as unsupported_version and
 * reject stored values whose registered validator returns false as
 * malformed_structure. Older values (including negative values when no
 * validator rejects them) are accepted.
 *
 * @param container Container to validate.
 * @param diagnostics Receives warnings for unknown GUIDs.
 * @return Empty Status when valid, or malformed_structure/unsupported_version.
 */
Status validate_custom_version_container(const CustomVersionContainer& container,
                                         Diagnostics& diagnostics);

/**
 * Evaluates the package engine-version compatibility predicate.
 *
 * Specifications/04-Versioning.md section 5: CompatibleWithEngineVersion is
 * the baseline with which strict compatibility is claimed; compatible builds
 * zero the patch component. The predicate requires matching major and minor,
 * matching patch unless the compatible patch is zero, and compatible
 * changelist <= engine changelist using the full 32-bit value (the high
 * licensee bit is not truncated). An empty compatible version compares equal
 * only to an empty engine version and otherwise fails (matching the spec note
 * that an empty compatible version may compare as incompatible).
 *
 * @param compatible Package CompatibleWithEngineVersion metadata.
 * @param engine Target/current engine version metadata.
 * @return True when the package is compatible with the target engine version.
 */
bool engine_version_is_compatible(const EngineVersion& compatible,
                                  const EngineVersion& engine) noexcept;

/**
 * View over package file and custom versions used by version-gated code.
 */
struct VersionView {
    /**
     * Constructs a view copying file versions and referencing custom versions.
     *
     * @param file_versions File version state copied into the view.
     * @param custom_versions Custom version container; must outlive the view.
     */
    VersionView(const PackageFileVersion& file_versions,
                const CustomVersionContainer& custom_versions)
        : file_(file_versions), custom_(custom_versions) {}

    /** Returns the stored file versions. */
    const PackageFileVersion& file() const noexcept {
        return file_;
    }
    /** Returns the borrowed custom version container. */
    const CustomVersionContainer& custom() const noexcept {
        return custom_;
    }
    /** Returns the UE4 version. */
    std::int32_t ue4() const noexcept {
        return file_.ue4;
    }
    /** Returns the UE5 version. */
    std::int32_t ue5() const noexcept {
        return file_.ue5;
    }
    /** Returns true when the UE4 version is at least threshold. */
    bool ue4_at_least(std::int32_t threshold) const noexcept {
        return file_.ue4_at_least(threshold);
    }
    /** Returns true when the UE5 version is at least threshold. */
    bool ue5_at_least(std::int32_t threshold) const noexcept {
        return file_.ue5_at_least(threshold);
    }
    /** Returns the custom version value for key when present. */
    std::optional<std::int32_t> custom_version(const Guid& key) const noexcept {
        return custom_.version(key);
    }
    /** Returns true when key is present and its value is at least threshold. */
    bool custom_at_least(const Guid& key, std::int32_t threshold) const noexcept {
        return custom_version_gate_at_least(custom_version(key), threshold);
    }
    /** Returns true when the FortniteMain custom version is at least threshold. */
    bool fortnite_main_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kFortniteMainBranchObjectVersionKey, threshold);
    }
    /** Returns true when FEditorObjectVersion is at least threshold. */
    bool editor_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kEditorObjectVersionKey, threshold);
    }
    /** Returns true when FCoreObjectVersion is at least threshold. */
    bool core_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kCoreObjectVersionKey, threshold);
    }
    /** Returns true when FReleaseObjectVersion is at least threshold. */
    bool release_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kReleaseObjectVersionKey, threshold);
    }
    /** Returns true when FBlueprintsObjectVersion is at least threshold. */
    bool blueprints_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kBlueprintsObjectVersionKey, threshold);
    }
    /** Returns true when WorldSettingVer is at least threshold. */
    bool world_setting_at_least(std::int32_t threshold) const noexcept {
        return custom_at_least(kWorldSettingVersionKey, threshold);
    }
    /** True when field paths are serialized with their owner. */
    bool field_path_owner_serialized() const noexcept;
    /** True when soft object path sub-paths use UTF-8 encoding. */
    bool soft_object_path_utf8_subpaths() const noexcept;
    /** True when soft object path trailing NULs are maintained. */
    bool soft_object_path_trailing_nuls_maintained() const noexcept;
    /** True when dev notes are serialized into FText. */
    bool add_dev_notes_to_ftext() const noexcept;
    /** Returns the delegate payload custom version, or 0 when absent. */
    std::int32_t delegate_payload_version() const noexcept;

  private:
    PackageFileVersion file_;
    const CustomVersionContainer& custom_;
};

} // namespace libuasset
