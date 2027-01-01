// SPDX-License-Identifier: MPL-2.0

#include "core/versioning.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace libuasset {

namespace {

/** Maximum number of caller-registered custom version descriptors. */
constexpr std::size_t GMaxDynamicCustomVersionRegistrations = 4096U;

/** Caller-registered custom version entry with stable string storage. */
struct DynamicCustomVersionEntry {
    Guid key;
    std::string name;
    std::int32_t latest_supported = 0;
    bool has_latest_supported = false;
    CustomVersionValidator validator = nullptr;
};

/** Protects the process-global dynamic custom version registration table. */
std::mutex& custom_version_registry_mutex() {
    static std::mutex mutex;
    return mutex;
}

/** Returns the process-global caller registration table. */
std::vector<std::unique_ptr<DynamicCustomVersionEntry>>& dynamic_custom_versions() {
    static std::vector<std::unique_ptr<DynamicCustomVersionEntry>> entries;
    return entries;
}

bool same_descriptor(const RegisteredCustomVersion& left, const RegisteredCustomVersion& right) {
    return left.key == right.key && left.latest_supported == right.latest_supported &&
           left.has_latest_supported == right.has_latest_supported &&
           left.validator == right.validator && std::string(left.name) == std::string(right.name);
}

/** Historical raw legacy version value repaired to the signed form. */
constexpr std::uint32_t GHistoricalZeroOffsetRaw = 0x000000F7U;
/** Sign-extended historical zero-offset legacy version value. */
constexpr std::uint32_t GHistoricalZeroOffsetRepaired = 0xFFFFFFF7U;
/** Mask selecting the low byte of a packed legacy version. */
constexpr std::uint32_t GLowByteMask = 0xFFU;
/** Mask selecting the 23-bit offset-table location from a packed legacy version. */
constexpr std::uint32_t GPackedOffsetMask = 0x7FFFFFU;
/** All-ones offset bits indicating no packed offset-table location. */
constexpr std::uint32_t GPackedOffsetAllOnesHigh = 0xFFFFFFU;
/** Minimum legacy version accepted for packed offset-table encoding. */
constexpr std::int32_t GPackableLegacyMinimum = -256;
/** Maximum legacy version accepted for packed offset-table encoding. */
constexpr std::int32_t GPackableLegacyMaximum = -1;
/** High bit marking a packed offset-table legacy version. */
constexpr std::uint32_t GPackedMarkerBit = 0x80000000U;
/** Shift placing the packed offset-table location above the low legacy byte. */
constexpr unsigned int GPackedOffsetShift = 8U;
/** Legacy version with no custom-version container field. */
constexpr std::int32_t GLegacyNoCustomVersions = -1;
/** Legacy version with tagged custom-version entries. */
constexpr std::int32_t GLegacyTaggedCustomVersions = -2;
/** Legacy version threshold for GUID-and-int32 custom-version entries. */
constexpr std::int32_t GLegacyGuidOnlyThreshold = -6;
/** Serialized size of an int32 field in bytes. */
constexpr std::uint64_t GInt32Size = 4U;
/** Serialized size of a GUID key in bytes. */
constexpr std::uint64_t GGuidSize = 16U;
/** Minimum serialized size of an FString field in bytes. */
constexpr std::uint64_t GFStringMinSize = 4U;
/** Serialized size of a GUID plus int32 custom-version entry. */
constexpr std::uint64_t GGuidOnlyEntrySize = GGuidSize + GInt32Size;
/** Serialized size of a tagged custom-version entry. */
constexpr std::uint64_t GTaggedEntrySize = 2U * GInt32Size;
/** Minimum serialized size of a friendly-name custom-version entry. */
constexpr std::uint64_t GFriendlyEntryMinSize = GGuidSize + GInt32Size + GFStringMinSize;

bool is_guid_less(const CustomVersionEntry& left, const CustomVersionEntry& right) noexcept {
    return compare_guid(left.key, right.key) < 0;
}

/** Builds structured context for one custom-version validation outcome. */
CustomVersionContext make_custom_version_context(const Guid& key, std::int32_t version,
                                                 std::int32_t allowed_bound,
                                                 bool has_allowed_bound) noexcept {
    CustomVersionContext context;
    context.present = true;
    context.key_words[0] = key.a;
    context.key_words[1] = key.b;
    context.key_words[2] = key.c;
    context.key_words[3] = key.d;
    context.stored_version = version;
    context.allowed_bound = allowed_bound;
    context.has_allowed_bound = has_allowed_bound;
    return context;
}

} // namespace

const CustomVersionEntry* CustomVersionContainer::find(const Guid& key) const noexcept {
    for (const CustomVersionEntry& entry : entries_) {
        if (entry.key == key) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::int32_t> CustomVersionContainer::version(const Guid& key) const noexcept {
    const CustomVersionEntry* entry = find(key);
    if (entry == nullptr) {
        return std::nullopt;
    }
    return entry->version;
}

void CustomVersionContainer::set(const Guid& key, std::int32_t version) {
    for (CustomVersionEntry& entry : entries_) {
        if (entry.key == key) {
            entry.version = version;
            return;
        }
    }
    CustomVersionEntry added;
    added.key = key;
    added.version = version;
    entries_.push_back(added);
}

void CustomVersionContainer::add(CustomVersionEntry entry) {
    entries_.push_back(std::move(entry));
}

std::vector<CustomVersionEntry> CustomVersionContainer::sorted_entries() const {
    std::vector<CustomVersionEntry> sorted = entries_;
    std::stable_sort(sorted.begin(), sorted.end(), is_guid_less);
    return sorted;
}

Status CustomVersionContainer::read(BinaryReader& reader, std::int32_t legacy_file_version,
                                    const ParseLimits& limits) {
    entries_.clear();
    if (legacy_file_version == GLegacyNoCustomVersions) {
        return {};
    }
    if (legacy_file_version > GLegacyTaggedCustomVersions) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Custom version container is not present for legacy version " +
                           std::to_string(legacy_file_version),
                       "custom-versions", reader.position()));
    }
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Custom version count is negative", "custom-versions",
                                          reader.position() - GInt32Size));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Custom version count exceeds configured limit",
                                          "custom-versions", reader.position() - GInt32Size));
    }
    const std::uint64_t count_u = static_cast<std::uint64_t>(count);
    if (legacy_file_version <= GLegacyGuidOnlyThreshold) {
        if (count_u > reader.remaining() / GGuidOnlyEntrySize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Custom version entries exceed remaining input",
                                              "custom-versions", reader.position()));
        }
        entries_.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            CustomVersionEntry entry;
            Status status = reader.read_guid(entry.key);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(entry.version);
            if (!status) {
                return std::unexpected(status.error());
            }
            entries_.push_back(std::move(entry));
        }
        return {};
    }
    if (legacy_file_version == GLegacyTaggedCustomVersions) {
        if (count_u > reader.remaining() / GTaggedEntrySize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Custom version entries exceed remaining input",
                                              "custom-versions", reader.position()));
        }
        entries_.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            std::uint32_t tag = 0;
            std::int32_t version = 0;
            Status status = reader.read_u32(tag);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(version);
            if (!status) {
                return std::unexpected(status.error());
            }
            CustomVersionEntry entry;
            entry.key = Guid{0, 0, 0, tag};
            entry.version = version;
            entries_.push_back(std::move(entry));
        }
        return {};
    }
    // Legacy -3..-5: GUID + int32 + friendly-name FString.
    if (count_u > reader.remaining() / GFriendlyEntryMinSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Custom version entries exceed remaining input",
                                          "custom-versions", reader.position()));
    }
    entries_.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        CustomVersionEntry entry;
        Status status = reader.read_guid(entry.key);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(entry.version);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> friendly = reader.read_fstring(limits);
        if (!friendly) {
            return std::unexpected(friendly.error());
        }
        entry.friendly_name = std::move(*friendly);
        entry.has_friendly_name = true;
        entries_.push_back(std::move(entry));
    }
    return {};
}

Status CustomVersionContainer::write(BinaryWriter& writer, std::int32_t legacy_file_version) const {
    if (legacy_file_version == GLegacyNoCustomVersions) {
        return {};
    }
    if (legacy_file_version > GLegacyTaggedCustomVersions) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Cannot serialize custom versions for legacy version " +
                                              std::to_string(legacy_file_version)));
    }
    const std::vector<CustomVersionEntry> sorted = sorted_entries();
    if (sorted.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Too many custom version entries"));
    }
    writer.write_i32(static_cast<std::int32_t>(sorted.size()));
    if (legacy_file_version <= GLegacyGuidOnlyThreshold) {
        for (const CustomVersionEntry& entry : sorted) {
            writer.write_guid(entry.key);
            writer.write_i32(entry.version);
        }
        return {};
    }
    if (legacy_file_version == GLegacyTaggedCustomVersions) {
        for (const CustomVersionEntry& entry : sorted) {
            if (entry.key.a != 0 || entry.key.b != 0 || entry.key.c != 0) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument,
                               "Legacy -2 custom versions require GUID key with zero A/B/C words"));
            }
            writer.write_u32(entry.key.d);
            writer.write_i32(entry.version);
        }
        return {};
    }
    for (const CustomVersionEntry& entry : sorted) {
        writer.write_guid(entry.key);
        writer.write_i32(entry.version);
        const FString friendly = entry.has_friendly_name ? entry.friendly_name : FString::empty();
        const Status status = writer.write_fstring(friendly);
        if (!status) {
            return status;
        }
    }
    return {};
}

ValueResult<LegacyFileVersionUnpacked> unpack_legacy_file_version(std::int32_t raw_value) {
    LegacyFileVersionUnpacked result;
    std::uint32_t raw = static_cast<std::uint32_t>(raw_value);
    if (raw == GHistoricalZeroOffsetRaw) {
        // Historical zero-offset repair from Specifications/02-Package-Layout.md
        // section 5.1.
        raw = GHistoricalZeroOffsetRepaired;
    }
    if (static_cast<std::int32_t>(raw) >= 0) {
        result.legacy_file_version = static_cast<std::int32_t>(raw);
        result.offset_table_offset = 0;
        result.had_packed_offset = false;
        return result;
    }
    const std::uint32_t low_byte = raw & GLowByteMask;
    const std::uint32_t offset_bits = (raw >> GPackedOffsetShift) & GPackedOffsetMask;
    const bool all_ones_offset =
        (raw >> GPackedOffsetShift) == GPackedOffsetAllOnesHigh || offset_bits == GPackedOffsetMask;
    result.legacy_file_version = static_cast<std::int32_t>(static_cast<std::int8_t>(low_byte));
    if (all_ones_offset) {
        result.offset_table_offset = 0;
        result.had_packed_offset = false;
    } else {
        result.offset_table_offset = static_cast<std::int64_t>(offset_bits);
        result.had_packed_offset = offset_bits != 0;
    }
    return result;
}

ValueResult<std::int32_t> pack_legacy_file_version(std::int32_t legacy_file_version,
                                                   std::int64_t offset_table_offset) {
    if (offset_table_offset == 0) {
        return legacy_file_version;
    }
    if (legacy_file_version < GPackableLegacyMinimum ||
        legacy_file_version > GPackableLegacyMaximum) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Packed offset-table location requires legacy file version in [-256, -1]"));
    }
    if (offset_table_offset < 0 || offset_table_offset >= GPackedOffsetMask) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Offset-table location must be in [0, 0x7FFFFF) to fit packed encoding"));
    }
    const std::uint32_t packed =
        GPackedMarkerBit | (static_cast<std::uint32_t>(offset_table_offset) << GPackedOffsetShift) |
        static_cast<std::uint32_t>(legacy_file_version & GLowByteMask);
    return static_cast<std::int32_t>(packed);
}

const std::vector<RegisteredCustomVersion>& registered_custom_versions() {
    static const std::vector<RegisteredCustomVersion> registered = {
        {kBlueprintsObjectVersionKey, "FBlueprintsObjectVersion", custom_version::kBlueprintsLatest,
         true},
        {kBuildObjectVersionKey, "FBuildObjectVersion", custom_version::kBuildLatest, true},
        {kCoreObjectVersionKey, "FCoreObjectVersion", custom_version::kCoreLatest, true},
        {kEditorObjectVersionKey, "FEditorObjectVersion", custom_version::kEditorLatest, true},
        {kFrameworkObjectVersionKey, "FFrameworkObjectVersion", custom_version::kFrameworkLatest,
         true},
        {kEnterpriseObjectVersionKey, "FEnterpriseObjectVersion", custom_version::kEnterpriseLatest,
         true},
        {kReleaseObjectVersionKey, "FReleaseObjectVersion", custom_version::kReleaseLatest, true},
        {kFortniteMainBranchObjectVersionKey, "FFortniteMainBranchObjectVersion",
         custom_version::kFortniteMainLatest, true},
        {kFortniteValkyrieBranchObjectVersionKey, "FFortniteValkyrieBranchObjectVersion",
         custom_version::kFortniteValkyrieLatest, true},
        {kFortniteSeasonBranchObjectVersionKey, "FFortniteSeasonBranchObjectVersion",
         custom_version::kFortniteSeasonLatest, true},
        {kFortniteReleaseBranchCustomObjectVersionKey, "FFortniteReleaseBranchCustomObjectVersion",
         custom_version::kFortniteReleaseLatest, true},
        {kUe5MainStreamObjectVersionKey, "FUE5MainStreamObjectVersion",
         custom_version::kUe5MainLatest, true},
        {kUe5ReleaseStreamObjectVersionKey, "FUE5ReleaseStreamObjectVersion",
         custom_version::kUe5ReleaseLatest, true},
        {kUe5SpecialProjectStreamObjectVersionKey, "FUE5SpecialProjectStreamObjectVersion",
         custom_version::kUe5SpecialProjectLatest, true},
        {kAssetRegistryVersionKey, "FAssetRegistryVersion", custom_version::kAssetRegistryLatest,
         true},
        {kSoundSubmixCustomVersionKey, "FSoundSubmixCustomVersion",
         custom_version::kSoundSubmixLatest, true},
        {kRenderingObjectVersionKey, "FRenderingObjectVersion", custom_version::kRenderingLatest,
         true},
        {kAnimObjectVersionKey, "FAnimObjectVersion", custom_version::kAnimLatest, true},
        {kAnimPhysObjectVersionKey, "FAnimPhysObjectVersion", custom_version::kAnimPhysLatest,
         true},
        {kPhysicsObjectVersionKey, "FPhysicsObjectVersion", custom_version::kPhysicsLatest, true},
        {kExternalPhysicsCustomObjectVersionKey, "FExternalPhysicsCustomObjectVersion",
         custom_version::kExternalPhysicsLatest, true},
        {kExternalPhysicsMaterialCustomObjectVersionKey,
         "FExternalPhysicsMaterialCustomObjectVersion",
         custom_version::kExternalPhysicsMaterialLatest, true},
        {kDestructionObjectVersionKey, "FDestructionObjectVersion",
         custom_version::kDestructionLatest, true},
        {kCineCameraObjectVersionKey, "FCineCameraObjectVersion", custom_version::kCineCameraLatest,
         true},
        {kNiagaraObjectVersionKey, "FNiagaraObjectVersion", custom_version::kNiagaraLatest, true},
        {kMediaFrameworkObjectVersionKey, "FMediaFrameworkObjectVersion",
         custom_version::kMediaFrameworkLatest, true},
        {kVirtualProductionObjectVersionKey, "FVirtualProductionObjectVersion",
         custom_version::kVirtualProductionLatest, true},
        {kPlatformObjectVersionKey, "FPlatformObjectVersion", custom_version::kPlatformLatest,
         true},
        {kSequencerObjectVersionKey, "FSequencerObjectVersion", custom_version::kSequencerLatest,
         true},
        {kMobileObjectVersionKey, "FMobileObjectVersion", custom_version::kMobileLatest, true},
        {kNetworkingObjectVersionKey, "FNetworkingObjectVersion", custom_version::kNetworkingLatest,
         true},
        {kOnlineObjectVersionKey, "FOnlineObjectVersion", custom_version::kOnlineLatest, true},
        {kVRObjectVersionKey, "FVRObjectVersion", custom_version::kVRLatest, true},
        {kLoadTimesObjectVersionKey, "FLoadTimesObjectVersion", custom_version::kLoadTimesLatest,
         true},
        {kGeometryObjectVersionKey, "FGeometryObjectVersion", custom_version::kGeometryLatest,
         true},
        {kReflectionCaptureObjectVersionKey, "FReflectionCaptureObjectVersion",
         custom_version::kReflectionCaptureLatest, true},
        {kAutomationObjectVersionKey, "FAutomationObjectVersion", custom_version::kAutomationLatest,
         true},
        {kWorldSettingVersionKey, "WorldSettingVer", custom_version::kWorldSettingLatest, true},
        {kLegacyFOptionPropertyCustomVersionKey, "FLegacyFOptionPropertyCustomVersion",
         custom_version::kLegacyFOptionPropertyLatest, true},
    };
    return registered;
}

std::optional<RegisteredCustomVersion> find_registered_custom_version(const Guid& key) {
    for (const RegisteredCustomVersion& registered : registered_custom_versions()) {
        if (registered.key == key) {
            return registered;
        }
    }
    const std::lock_guard<std::mutex> lock(custom_version_registry_mutex());
    for (const std::unique_ptr<DynamicCustomVersionEntry>& entry : dynamic_custom_versions()) {
        if (entry->key == key) {
            return RegisteredCustomVersion{entry->key, entry->name.c_str(), entry->latest_supported,
                                           entry->has_latest_supported, entry->validator};
        }
    }
    return std::nullopt;
}

std::vector<RegisteredCustomVersion> all_registered_custom_versions() {
    std::vector<RegisteredCustomVersion> result = registered_custom_versions();
    const std::lock_guard<std::mutex> lock(custom_version_registry_mutex());
    result.reserve(result.size() + dynamic_custom_versions().size());
    for (const std::unique_ptr<DynamicCustomVersionEntry>& entry : dynamic_custom_versions()) {
        result.push_back(RegisteredCustomVersion{entry->key, entry->name.c_str(),
                                                 entry->latest_supported,
                                                 entry->has_latest_supported, entry->validator});
    }
    return result;
}

Status register_custom_version_with_validator(const Guid& key, std::string name,
                                              std::int32_t latest_supported,
                                              bool has_latest_supported,
                                              CustomVersionValidator validator) {
    if (name.empty()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Registered custom version name must be non-empty",
                                          "custom-versions"));
    }
    const RegisteredCustomVersion requested{key, name.c_str(), latest_supported,
                                            has_latest_supported, validator};
    if (const std::optional<RegisteredCustomVersion> existing =
            find_registered_custom_version(key)) {
        if (same_descriptor(*existing, requested)) {
            return {};
        }
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Custom version GUID " + key.to_string() +
                                              " is already registered as '" + existing->name + "'",
                                          "custom-versions"));
    }
    const std::lock_guard<std::mutex> lock(custom_version_registry_mutex());
    if (dynamic_custom_versions().size() >= GMaxDynamicCustomVersionRegistrations) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Custom version registration table is full",
                                          "custom-versions"));
    }
    std::unique_ptr<DynamicCustomVersionEntry> entry =
        std::make_unique<DynamicCustomVersionEntry>();
    entry->key = key;
    entry->name = std::move(name);
    entry->latest_supported = latest_supported;
    entry->has_latest_supported = has_latest_supported;
    entry->validator = validator;
    dynamic_custom_versions().push_back(std::move(entry));
    return {};
}

Status register_custom_version(const Guid& key, std::string name, std::int32_t latest_supported,
                               bool has_latest_supported) {
    return register_custom_version_with_validator(key, std::move(name), latest_supported,
                                                  has_latest_supported, nullptr);
}

namespace {

Status validate_custom_version_entry(const RegisteredCustomVersion& registered, const Guid& key,
                                     std::int32_t version,
                                     const CustomVersionContainer& container) {
    if (registered.has_latest_supported && version > registered.latest_supported) {
        Error error = make_error(ErrorCategory::unsupported_version,
                                 std::string("Custom version ") + registered.name + " is " +
                                     std::to_string(version) + ", newer than supported " +
                                     std::to_string(registered.latest_supported),
                                 "custom-versions");
        error.path = std::string("custom-versions/") + registered.name;
        error.limit = "latest_supported=" + std::to_string(registered.latest_supported);
        error.custom_version =
            make_custom_version_context(key, version, registered.latest_supported, true);
        return std::unexpected(error);
    }
    if (registered.validator != nullptr && !registered.validator(version, container)) {
        Error error =
            make_error(ErrorCategory::malformed_structure,
                       std::string("Custom version ") + registered.name + " value " +
                           std::to_string(version) + " was rejected by its registered validator",
                       "custom-versions");
        error.path = std::string("custom-versions/") + registered.name;
        error.limit = "validator=false";
        error.custom_version = make_custom_version_context(
            key, version, registered.latest_supported, registered.has_latest_supported);
        return std::unexpected(error);
    }
    return {};
}

} // namespace

Status validate_custom_version(const Guid& key, std::int32_t version, Diagnostics* diagnostics) {
    if (const std::optional<RegisteredCustomVersion> registered =
            find_registered_custom_version(key)) {
        CustomVersionContainer container;
        container.set(key, version);
        return validate_custom_version_entry(*registered, key, version, container);
    }
    if (diagnostics != nullptr) {
        diagnostics->warning(ErrorCategory::none,
                             "Unknown custom version GUID " + key.to_string() + " version " +
                                 std::to_string(version),
                             "custom-versions", false, 0U, {}, {}, false,
                             make_custom_version_context(key, version, 0, false));
    }
    return {};
}

Status validate_custom_version_container(const CustomVersionContainer& container,
                                         Diagnostics& diagnostics) {
    for (const CustomVersionEntry& entry : container.entries()) {
        if (const std::optional<RegisteredCustomVersion> registered =
                find_registered_custom_version(entry.key)) {
            const Status status =
                validate_custom_version_entry(*registered, entry.key, entry.version, container);
            if (!status) {
                return status;
            }
            continue;
        }
        diagnostics.warning(ErrorCategory::none,
                            "Unknown custom version GUID " + entry.key.to_string() + " version " +
                                std::to_string(entry.version),
                            "custom-versions", false, 0U, {}, {}, false,
                            make_custom_version_context(entry.key, entry.version, 0, false));
    }
    return {};
}

bool engine_version_is_compatible(const EngineVersion& compatible,
                                  const EngineVersion& engine) noexcept {
    if (compatible.is_empty() || engine.is_empty()) {
        return compatible.is_empty() && engine.is_empty();
    }
    if (compatible.major != engine.major || compatible.minor != engine.minor) {
        return false;
    }
    if (compatible.patch != 0U && compatible.patch != engine.patch) {
        return false;
    }
    return compatible.changelist <= engine.changelist;
}

bool VersionView::field_path_owner_serialized() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainFieldPathOwnerSerialization) ||
           custom_at_least(kReleaseObjectVersionKey,
                           custom_version::kReleaseFieldPathOwnerSerialization);
}

bool VersionView::soft_object_path_utf8_subpaths() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
}

bool VersionView::soft_object_path_trailing_nuls_maintained() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainSoftObjectPathTrailingNulsMaintained);
}

bool VersionView::add_dev_notes_to_ftext() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainAddDevNotesToFText);
}

std::int32_t VersionView::delegate_payload_version() const noexcept {
    const std::optional<std::int32_t> value = custom_version(kFortniteMainBranchObjectVersionKey);
    if (!value.has_value()) {
        return 0;
    }
    return *value;
}

} // namespace libuasset
