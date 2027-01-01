// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "core/versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

struct GateExpectation {
    std::int32_t actual;
    std::int32_t expected;
};

void test_documented_gate_values() {
    namespace cv = libuasset::custom_version;
    const GateExpectation checks[] = {
        {cv::kEditorRootMetaDataSupport, 3},
        {cv::kEditorCultureInvariantTextSerializationKeyStability, 32},
        {cv::kCoreMaterialInputNativeSerialize, 1},
        {cv::kCoreEnumProperties, 2},
        {cv::kCoreFProperties, 4},
        {cv::kWorldSettingDeprecatedEnableHierarchicalLodSystem, 1},
        {cv::kWorldSettingVersionPlusOne, 2},
        {cv::kWorldSettingLatest, 1},
        {cv::kReleaseLevelTransArrayConvertedToTArray, 3},
        {cv::kReleaseConvertHlodScreenSize, 6},
        {cv::kReleasePropertiesSerializeRepCondition, 21},
        {cv::kReleaseFieldPathOwnerSerialization, 30},
        {cv::kReleasePinTypeIncludesUObjectWrapperFlag, 32},
        {cv::kBlueprintsEdGraphPinOptimized, 4},
        {cv::kBlueprintsAdvancedContainerSupport, 6},
        {cv::kEnterpriseBookmarkExtensibilityUpgrade, 2},
        {cv::kFortniteMainWidgetStopDuplicatingAnimations, 21},
        {cv::kFortniteMainFieldPathOwnerSerialization, 33},
        {cv::kFortniteMainBpgcCookedEditorTags, 57},
        {cv::kFortniteMainLevelInstanceActorGuidSerialize, 66},
        {cv::kFortniteMainWorldPartitionStreamingCellsNamingShortened, 76},
        {cv::kFortniteMainWorldPartitionActorDescSerializeContentBundleGuid, 77},
        {cv::kFortniteMainWorldPartitionActorDescSerializeActorIsRuntimeOnly, 78},
        {cv::kFortniteMainWorldPartitionHlodActorUseSourceCellGuid, 83},
        {cv::kFortniteMainWorldPartitionActorFilter, 86},
        {cv::kFortniteMainWorldPartitionActorClassDescSerialize, 88},
        {cv::kFortniteMainWorldPartitionPrivateDataLayers, 90},
        {cv::kFortniteMainLevelInstanceActorDescDeltaSerializeFilter, 92},
        {cv::kFortniteMainWorldPartitionActorDescSerializeInvalidBounds, 96},
        {cv::kFortniteMainWorldPartitionActorDescSerializeEditorOnlyReferences, 98},
        {cv::kFortniteMainWorldPartitionActorDescSerializeSoftObjectPathSupport, 99},
        {cv::kFortniteMainWorldPartitionClassDescGuidTransient, 100},
        {cv::kFortniteMainWorldPartitionActorDescIsMainWorldOnly, 101},
        {cv::kFortniteMainWorldPartitionRuntimeSpatialHashCVarOverrides, 104},
        {cv::kFortniteMainWorldPartitionDataLayersLogicOperatorAdded, 117},
        {cv::kFortniteMainAddDataLayerInstanceExternalPackage, 123},
        {cv::kFortniteMainLevelInstancePropertyOverrides, 138},
        {cv::kFortniteMainWorldPartitionActorDescSerializeEditorBounds, 156},
        {cv::kFortniteMainWorldPartitionActorDescSerializeRelativeTransform, 177},
        {cv::kFortniteMainResetLevelInstanceHlodRelevancy, 184},
        {cv::kFortniteMainSoftObjectPathUtf8SubPaths, 192},
        {cv::kFortniteMainSoftObjectPathTrailingNulsMaintained, 193},
        {cv::kFortniteMainUpgradeWidgetBlueprintLegacySequencePlayer, 201},
        {cv::kFortniteMainWorldPartitionActorComponentDesc, 222},
        {cv::kFortniteMainWorldPartitionDataLayerDefaultRuntimeState, 229},
        {cv::kFortniteMainEnumUnderlyingType, 255},
        {cv::kFortniteMainAddDevNotesToFText, 260},
        {cv::kFortniteMainDynamicDelegatePayloads, 262},
        {cv::kFortniteMainCompactDynamicDelegatePayloads, 263},
        {cv::kFortniteMainWorldPartitionActorDescSerializeAbsoluteTransformFlags, 271},
        {cv::kFortniteMainLatest, 273},
        {cv::kFortniteSeasonAddedWorldDataLayersActorDesc, 1},
        {cv::kFortniteSeasonFixedDataLayerInstanceDesc, 2},
        {cv::kFortniteSeasonWorldPartitionActorDescSerializeDataLayerAssets, 3},
        {cv::kFortniteSeasonWorldPartitionActorDescNativeBaseClassSerialization, 5},
        {cv::kFortniteSeasonWorldPartitionActorDescTagsSerialization, 6},
        {cv::kFortniteSeasonWorldPartitionActorDescPropertyMapSerialization, 7},
        {cv::kFortniteSeasonWorldPartitionActorDescActorTransformSerialization, 11},
        {cv::kUe5ReleaseWorldPartitionActorDescSerializeHlodInfo, 2},
        {cv::kUe5ReleaseLevelInstanceSerializeRuntimeBehavior, 4},
        {cv::kUe5ReleaseWorldPartitionActorDescSerializeActorFolderPath, 6},
        {cv::kUe5ReleasePackedLevelInstanceBoundsFix, 10},
        {cv::kUe5ReleaseTextFormatArgumentData64bitSupport, 12},
        {cv::kUe5ReleaseAddLevelActorPackagingScheme, 16},
        {cv::kUe5ReleaseWorldPartitionActorDescSerializeAttachParent, 17},
        {cv::kUe5ReleaseConvertedActorGridPlacementToSpatiallyLoadedFlag, 18},
        {cv::kUe5ReleaseAddLevelActorFolders, 21},
        {cv::kUe5ReleaseLargeWorldCoordinates, 28},
        {cv::kUe5ReleaseBlueprintPinsUseRealNumbers, 29},
        {cv::kUe5ReleaseSerializeFloatPinDefaultValuesAsSinglePrecision, 36},
        {cv::kUe5ReleaseWorldPartitionActorDescSerializeActorIsListedInSceneOutliner, 46},
        {cv::kUe5ReleaseWorldPartitionExternalDataLayers, 48},
        {cv::kUe5ReleaseWorldPartitionAddStandaloneHlodSupport, 55},
        {cv::kUe5MainWorldPartitionActorDescSerializeDataLayers, 8},
        {cv::kUe5MainWorldPartitionActorDescSerializeActorLabel, 22},
        {cv::kUe5MainWorldPartitionActorDescSerializeArchivePersistent, 23},
        {cv::kUe5MainWorldPartitionActorDescSerializeHlodInfo, 27},
        {cv::kUe5MainSparseClassDataStructSerialization, 33},
        {cv::kUe5MainPackedLevelInstanceBoundsFix, 34},
        {cv::kUe5MainWorldPartitionStreamingCellsNamingShortened, 39},
        {cv::kUe5MainWorldPartitionActorDescGetStreamingBounds, 40},
        {cv::kUe5MainEdGraphPinSourceIndex, 50},
        {cv::kUe5MainVirtualizedBulkDataHaveUniqueGuids, 51},
        {cv::kUe5MainSoundWaveVirtualizationUpdate, 66},
        {cv::kUe5MainWorldPartitionSerializeStreamingPolicyOnCook, 74},
        {cv::kUe5MainWorldPartitionActorDescRemoveBoundsRelevantSerialization, 75},
        {cv::kUe5MainWorldPartitionActorDescActorAndClassPaths, 88},
        {cv::kFrameworkEdGraphPinContainerType, 26},
        {cv::kFrameworkChangeAssetPinsToString, 27},
        {cv::kFrameworkRemoveUFieldNext, 29},
        {cv::kFrameworkUserDefinedStructsBlueprintVisible, 30},
        {cv::kFrameworkPinsStoreFName, 31},
        {cv::kFrameworkUserDefinedStructsStoreDefaultInstance, 32},
        {cv::kFrameworkBlueprintGeneratedClassIsAlwaysAuthoritative, 35},
        {cv::kUe5SpecialProjectConvertWorldPartitionHlodsCellsToName, 5},
        {cv::kEditorTextFormatArgumentDataIsVariant, 5},
        {cv::kEditorStableUserDefinedEnumDisplayNames, 13},
        {cv::kEditorAddedAlwaysSignNumberFormattingOption, 21},
        {cv::kEditorLatest, 40},
        {cv::kFrameworkMoveCompressedAnimDataToTheDDC, 5},
        {cv::kFrameworkRemoveSoundWaveCompressionName, 12},
        {cv::kFrameworkLatest, 37},
        {cv::kBlueprintsLatest, 10},
        {cv::kReleaseLatest, 44},
        {cv::kEnterpriseLatest, 11},
        {cv::kFortniteMainFortMappedCookedAnimation, 26},
        {cv::kFortniteMainLevelInstanceStaticLightingSupport, 150},
        {cv::kFortniteMainMaterialInputUsesLinearColor, 171},
        {cv::kFortniteSeasonRemappedEvaluateWorldPositionOffsetInRayTracing, 4},
        {cv::kFortniteSeasonEnhancedInputMappingContextProfileMappingsUpdate, 14},
        {cv::kFortniteSeasonSceneGraphExternalOwnedEntities, 15},
        {cv::kFortniteReleaseActorComponentUcsModifiedPropertiesSparseStorage, 4},
        {cv::kFortniteReleaseLatest, 21},
        {cv::kUe5ReleaseMaterialInterfaceSavedCachedData, 14},
        {cv::kUe5ReleaseRemovedSmartNameContainerPayload, 64},
        {cv::kUe5ReleaseLatest, 68},
        {cv::kUe5MainSerializeMeshDescriptionBase, 25},
        {cv::kUe5MainIncreasedSkinWeightPrecision, 90},
        {cv::kUe5MainLatest, 127},
        {cv::kUe5SpecialProjectSerializeActorLabelInCookedBuilds, 4},
        {cv::kUe5SpecialProjectLatest, 9},
        {cv::kRenderingMaterialAttributeLayerParameters, 21},
        {cv::kRenderingMaterialShaderMapIdSerialization, 36},
        {cv::kRenderingStaticMeshSectionForceOpaqueField, 37},
        {cv::kRenderingNaniteForceMaterialUsage, 47},
        {cv::kRenderingAddedMaterialExpressionIncludesHash, 48},
        {cv::kRenderingDeprecatedHighResSourceMesh, 49},
        {cv::kAnimStoreMarkerNamesOnSkeleton, 2},
        {cv::kAnimUnlimitedBoneInfluences, 5},
        {cv::kPhysicsLatest, 20},
        {cv::kPhysicsVersionPlusOne, 21},
        {cv::kSequencerLatest, 13},
        {cv::kSequencerVersionPlusOne, 14},
        {cv::kLegacyFOptionPropertyLatest, 3},
    };
    for (const GateExpectation& entry : checks) {
        CHECK(entry.actual == entry.expected);
    }
}

void test_explicit_version_gate_helper() {
    using libuasset::custom_version_gate_at_least;
    const std::optional<std::int32_t> absent;
    CHECK(!custom_version_gate_at_least(absent, 0));
    CHECK(!custom_version_gate_at_least(absent, -1));
    CHECK(custom_version_gate_at_least(std::optional<std::int32_t>(0), 0));
    CHECK(!custom_version_gate_at_least(std::optional<std::int32_t>(0), 1));
    CHECK(custom_version_gate_at_least(std::optional<std::int32_t>(5), 5));
    CHECK(!custom_version_gate_at_least(std::optional<std::int32_t>(4), 5));

    CHECK(!custom_version_gate_at_least(false, 100, 1));
    CHECK(custom_version_gate_at_least(true, 100, 100));
    CHECK(!custom_version_gate_at_least(true, 99, 100));

    namespace cv = libuasset::custom_version;
    CHECK(!custom_version_gate_at_least(true, 0, cv::kFortniteSeasonAddedWorldDataLayersActorDesc));
    CHECK(custom_version_gate_at_least(true, 1, cv::kFortniteSeasonAddedWorldDataLayersActorDesc));
    CHECK(custom_version_gate_at_least(
        true, 11, cv::kFortniteSeasonWorldPartitionActorDescActorTransformSerialization));
    CHECK(!custom_version_gate_at_least(
        true, 10, cv::kFortniteSeasonWorldPartitionActorDescActorTransformSerialization));
    CHECK(custom_version_gate_at_least(true, 2, cv::kEnterpriseBookmarkExtensibilityUpgrade));
    CHECK(custom_version_gate_at_least(
        true, 36, cv::kUe5ReleaseSerializeFloatPinDefaultValuesAsSinglePrecision));
    CHECK(custom_version_gate_at_least(true, 88,
                                       cv::kUe5MainWorldPartitionActorDescActorAndClassPaths));
    CHECK(custom_version_gate_at_least(true, 35,
                                       cv::kFrameworkBlueprintGeneratedClassIsAlwaysAuthoritative));
    CHECK(!custom_version_gate_at_least(
        true, 34, cv::kFrameworkBlueprintGeneratedClassIsAlwaysAuthoritative));
    CHECK(custom_version_gate_at_least(
        true, 5, cv::kUe5SpecialProjectConvertWorldPartitionHlodsCellsToName));
}

void test_version_view_known_key_gates() {
    namespace cv = libuasset::custom_version;
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView view(files, custom);

    CHECK(!view.world_setting_at_least(cv::kWorldSettingLatest));
    CHECK(!view.editor_at_least(cv::kEditorCultureInvariantTextSerializationKeyStability));
    CHECK(!view.core_at_least(cv::kCoreEnumProperties));
    CHECK(!view.blueprints_at_least(cv::kBlueprintsAdvancedContainerSupport));
    CHECK(!view.release_at_least(cv::kReleasePinTypeIncludesUObjectWrapperFlag));

    custom.set(libuasset::kWorldSettingVersionKey, cv::kWorldSettingLatest);
    CHECK(view.world_setting_at_least(cv::kWorldSettingLatest));
    CHECK(!view.world_setting_at_least(cv::kWorldSettingVersionPlusOne));

    custom.set(libuasset::kEditorObjectVersionKey,
               cv::kEditorCultureInvariantTextSerializationKeyStability - 1);
    CHECK(!view.editor_at_least(cv::kEditorCultureInvariantTextSerializationKeyStability));
    custom.set(libuasset::kEditorObjectVersionKey,
               cv::kEditorCultureInvariantTextSerializationKeyStability);
    CHECK(view.editor_at_least(cv::kEditorCultureInvariantTextSerializationKeyStability));

    custom.set(libuasset::kCoreObjectVersionKey, cv::kCoreEnumProperties - 1);
    CHECK(!view.core_at_least(cv::kCoreEnumProperties));
    custom.set(libuasset::kCoreObjectVersionKey, cv::kCoreEnumProperties);
    CHECK(view.core_at_least(cv::kCoreEnumProperties));
    custom.set(libuasset::kCoreObjectVersionKey, cv::kCoreFProperties);
    CHECK(view.core_at_least(cv::kCoreFProperties));

    custom.set(libuasset::kBlueprintsObjectVersionKey, cv::kBlueprintsAdvancedContainerSupport - 1);
    CHECK(!view.blueprints_at_least(cv::kBlueprintsAdvancedContainerSupport));
    custom.set(libuasset::kBlueprintsObjectVersionKey, cv::kBlueprintsAdvancedContainerSupport);
    CHECK(view.blueprints_at_least(cv::kBlueprintsAdvancedContainerSupport));

    custom.set(libuasset::kReleaseObjectVersionKey,
               cv::kReleasePinTypeIncludesUObjectWrapperFlag - 1);
    CHECK(!view.release_at_least(cv::kReleasePinTypeIncludesUObjectWrapperFlag));
    custom.set(libuasset::kReleaseObjectVersionKey, cv::kReleasePinTypeIncludesUObjectWrapperFlag);
    CHECK(view.release_at_least(cv::kReleasePinTypeIncludesUObjectWrapperFlag));

    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               cv::kFortniteMainWorldPartitionActorDescSerializeAbsoluteTransformFlags);
    CHECK(view.fortnite_main_at_least(
        cv::kFortniteMainWorldPartitionActorDescSerializeAbsoluteTransformFlags));
    CHECK(!view.fortnite_main_at_least(cv::kFortniteMainLatest));
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, cv::kFortniteMainLatest);
    CHECK(view.fortnite_main_at_least(cv::kFortniteMainLatest));

    const libuasset::Guid unlisted{0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    CHECK(!view.custom_at_least(unlisted, 0));
}

void test_known_key_guid_words() {
    CHECK((libuasset::kEditorObjectVersionKey ==
           libuasset::Guid{0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U}));
    CHECK((libuasset::kFortniteMainBranchObjectVersionKey ==
           libuasset::Guid{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U}));
    CHECK((libuasset::kReleaseObjectVersionKey ==
           libuasset::Guid{0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U}));
    CHECK((libuasset::kBlueprintsObjectVersionKey ==
           libuasset::Guid{0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U, 0x36FD4AA2U}));
    CHECK((libuasset::kWorldSettingVersionKey ==
           libuasset::Guid{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU}));
    CHECK((libuasset::kCoreObjectVersionKey ==
           libuasset::Guid{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU}));
    CHECK((libuasset::kFortniteReleaseBranchCustomObjectVersionKey ==
           libuasset::Guid{0xE7086368U, 0x6B234C58U, 0x84391B70U, 0x16265E91U}));
    CHECK((libuasset::kFrameworkObjectVersionKey ==
           libuasset::Guid{0xCFFC743FU, 0x43B04480U, 0x939114DFU, 0x171D2073U}));
    CHECK((libuasset::kUe5MainStreamObjectVersionKey ==
           libuasset::Guid{0x697DD581U, 0xE64F41ABU, 0xAA4A51ECU, 0xBEB7B628U}));
    CHECK((libuasset::kUe5ReleaseStreamObjectVersionKey ==
           libuasset::Guid{0xD89B5E42U, 0x24BD4D46U, 0x8412ACA8U, 0xDF641779U}));
    CHECK((libuasset::kUe5SpecialProjectStreamObjectVersionKey ==
           libuasset::Guid{0x59DA5D52U, 0x12324948U, 0xB8785978U, 0x70B8E98BU}));
    CHECK((libuasset::kFortniteSeasonBranchObjectVersionKey ==
           libuasset::Guid{0x5B4C06B7U, 0x24634AF8U, 0x805BBF70U, 0xCDF5D0DDU}));
    CHECK((libuasset::kGeometryObjectVersionKey ==
           libuasset::Guid{0x6EACA3D4U, 0x40EC4CC1U, 0xB7868BEDU, 0x09428FC5U}));
    CHECK((libuasset::kLegacyFOptionPropertyCustomVersionKey ==
           libuasset::Guid{0x68C409FCU, 0x70954986U, 0x8963ACD2U, 0xC4865183U}));
}

struct RegisteredExpectation {
    libuasset::Guid key;
    const char* name;
    std::int32_t latest;
};

void test_registered_version_ranges() {
    const RegisteredExpectation expected[] = {
        {libuasset::kBlueprintsObjectVersionKey, "FBlueprintsObjectVersion", 10},
        {libuasset::kBuildObjectVersionKey, "FBuildObjectVersion", 0},
        {libuasset::kCoreObjectVersionKey, "FCoreObjectVersion", 4},
        {libuasset::kEditorObjectVersionKey, "FEditorObjectVersion", 40},
        {libuasset::kFrameworkObjectVersionKey, "FFrameworkObjectVersion", 37},
        {libuasset::kEnterpriseObjectVersionKey, "FEnterpriseObjectVersion", 11},
        {libuasset::kReleaseObjectVersionKey, "FReleaseObjectVersion", 44},
        {libuasset::kFortniteMainBranchObjectVersionKey, "FFortniteMainBranchObjectVersion", 273},
        {libuasset::kFortniteValkyrieBranchObjectVersionKey, "FFortniteValkyrieBranchObjectVersion",
         8},
        {libuasset::kFortniteSeasonBranchObjectVersionKey, "FFortniteSeasonBranchObjectVersion",
         15},
        {libuasset::kFortniteReleaseBranchCustomObjectVersionKey,
         "FFortniteReleaseBranchCustomObjectVersion", 21},
        {libuasset::kUe5MainStreamObjectVersionKey, "FUE5MainStreamObjectVersion", 127},
        {libuasset::kUe5ReleaseStreamObjectVersionKey, "FUE5ReleaseStreamObjectVersion", 68},
        {libuasset::kUe5SpecialProjectStreamObjectVersionKey,
         "FUE5SpecialProjectStreamObjectVersion", 9},
        {libuasset::kAssetRegistryVersionKey, "FAssetRegistryVersion", 24},
        {libuasset::kSoundSubmixCustomVersionKey, "FSoundSubmixCustomVersion", 2},
        {libuasset::kRenderingObjectVersionKey, "FRenderingObjectVersion", 49},
        {libuasset::kAnimObjectVersionKey, "FAnimObjectVersion", 15},
        {libuasset::kAnimPhysObjectVersionKey, "FAnimPhysObjectVersion", 17},
        {libuasset::kPhysicsObjectVersionKey, "FPhysicsObjectVersion", 20},
        {libuasset::kExternalPhysicsCustomObjectVersionKey, "FExternalPhysicsCustomObjectVersion",
         41},
        {libuasset::kExternalPhysicsMaterialCustomObjectVersionKey,
         "FExternalPhysicsMaterialCustomObjectVersion", 1},
        {libuasset::kDestructionObjectVersionKey, "FDestructionObjectVersion", 10},
        {libuasset::kCineCameraObjectVersionKey, "FCineCameraObjectVersion", 1},
        {libuasset::kNiagaraObjectVersionKey, "FNiagaraObjectVersion", 1},
        {libuasset::kMediaFrameworkObjectVersionKey, "FMediaFrameworkObjectVersion", 2},
        {libuasset::kVirtualProductionObjectVersionKey, "FVirtualProductionObjectVersion", 1},
        {libuasset::kPlatformObjectVersionKey, "FPlatformObjectVersion", 0},
        {libuasset::kSequencerObjectVersionKey, "FSequencerObjectVersion", 13},
        {libuasset::kMobileObjectVersionKey, "FMobileObjectVersion", 3},
        {libuasset::kNetworkingObjectVersionKey, "FNetworkingObjectVersion", 0},
        {libuasset::kOnlineObjectVersionKey, "FOnlineObjectVersion", 0},
        {libuasset::kVRObjectVersionKey, "FVRObjectVersion", 3},
        {libuasset::kLoadTimesObjectVersionKey, "FLoadTimesObjectVersion", 1},
        {libuasset::kGeometryObjectVersionKey, "FGeometryObjectVersion", 3},
        {libuasset::kReflectionCaptureObjectVersionKey, "FReflectionCaptureObjectVersion", 1},
        {libuasset::kAutomationObjectVersionKey, "FAutomationObjectVersion", 1},
        {libuasset::kWorldSettingVersionKey, "WorldSettingVer", 1},
        {libuasset::kLegacyFOptionPropertyCustomVersionKey, "FLegacyFOptionPropertyCustomVersion",
         3},
    };
    CHECK(libuasset::registered_custom_versions().size() == 39U);
    for (const RegisteredExpectation& expectation : expected) {
        const std::optional<libuasset::RegisteredCustomVersion> registered =
            libuasset::find_registered_custom_version(expectation.key);
        CHECK(registered.has_value());
        if (!registered) {
            continue;
        }
        CHECK(registered->key == expectation.key);
        CHECK(std::string(registered->name) == expectation.name);
        CHECK(registered->has_latest_supported);
        CHECK(registered->latest_supported == expectation.latest);

        libuasset::CustomVersionContainer at_latest;
        at_latest.set(expectation.key, registered->latest_supported);
        libuasset::Diagnostics latest_diagnostics;
        CHECK(libuasset::validate_custom_version_container(at_latest, latest_diagnostics)
                  .has_value());
        CHECK(!latest_diagnostics.has_warnings());

        libuasset::CustomVersionContainer older;
        older.set(expectation.key, -1);
        libuasset::Diagnostics older_diagnostics;
        CHECK(libuasset::validate_custom_version_container(older, older_diagnostics).has_value());
        CHECK(!older_diagnostics.has_warnings());

        libuasset::CustomVersionContainer newer;
        newer.set(expectation.key, registered->latest_supported + 1);
        libuasset::Diagnostics newer_diagnostics;
        const libuasset::Status newer_status =
            libuasset::validate_custom_version_container(newer, newer_diagnostics);
        CHECK(!newer_status.has_value());
        if (!newer_status) {
            CHECK(newer_status.error().category == libuasset::ErrorCategory::unsupported_version);
            CHECK(newer_status.error().limit ==
                  "latest_supported=" + std::to_string(registered->latest_supported));
            CHECK(contains(newer_status.error().path, expectation.name));
        }
    }

    const libuasset::Guid unlisted{0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    CHECK(!libuasset::find_registered_custom_version(unlisted).has_value());
}

} // namespace

int main() {
    test_documented_gate_values();
    test_explicit_version_gate_helper();
    test_version_view_known_key_gates();
    test_known_key_guid_words();
    test_registered_version_ranges();
    if (GFailures == 0) {
        std::printf("[PASS] unit.custom_version_gates\n");
        return 0;
    }
    std::fprintf(stderr, "%d custom version gate check(s) failed\n", GFailures);
    return 1;
}
