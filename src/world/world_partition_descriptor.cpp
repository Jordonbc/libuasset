// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_descriptor.h"

#include <array>
#include <bit>

#include "core/base64.h"
#include "core/versioning.h"
#include "package/package_object_class.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_validation.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-partition-descriptor";
constexpr std::size_t GVersionEntryBytes = 20U;
constexpr std::size_t GGuidBytes = 16U;
constexpr std::uint32_t GMaxVersionEntries = 1024U;

/** Highest documented gate ordinals for explicit World Partition streams. */
constexpr std::int32_t GFortniteMainMaxGate = custom_version::kFortniteMainLatest;
constexpr std::int32_t GFortniteSeasonMaxGate = custom_version::kFortniteSeasonLatest;
constexpr std::int32_t GUe5ReleaseMaxGate = custom_version::kUe5ReleaseLatest;
constexpr std::int32_t GUe5MainMaxGate = custom_version::kUe5MainLatest;

/** Known custom-version key and maximum numeric gate documented in spec 28. */
struct KnownVersionGate {
    Guid key;
    std::int32_t max_version;
};

constexpr std::array<KnownVersionGate, 11> GKnownGates = {{
    {kFortniteMainBranchObjectVersionKey, custom_version::kFortniteMainLatest},
    {kFortniteSeasonBranchObjectVersionKey, custom_version::kFortniteSeasonLatest},
    {kUe5MainStreamObjectVersionKey, custom_version::kUe5MainLatest},
    {kUe5ReleaseStreamObjectVersionKey, custom_version::kUe5ReleaseLatest},
    {kUe5SpecialProjectStreamObjectVersionKey, custom_version::kUe5SpecialProjectLatest},
    {kFortniteReleaseBranchCustomObjectVersionKey, 21},
    {kReleaseObjectVersionKey, custom_version::kReleaseLatest},
    {kBlueprintsObjectVersionKey, 10},
    {kEditorObjectVersionKey, custom_version::kEditorLatest},
    {kCoreObjectVersionKey, custom_version::kCoreLatest},
    {kWorldSettingVersionKey, custom_version::kWorldSettingLatest},
}};

/** Finds the principal known gate for a key. */
const KnownVersionGate* find_known_gate(const Guid& key) noexcept {
    for (const KnownVersionGate& gate : GKnownGates) {
        if (gate.key == key) {
            return &gate;
        }
    }
    return nullptr;
}

/** Reads a little-endian 32-bit word from bytes. */
std::uint32_t read_le32(const std::uint8_t* bytes) noexcept {
    std::uint32_t value = 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        value |= static_cast<std::uint32_t>(bytes[index]) << (index * 8U);
    }
    return value;
}

} // namespace

ValueResult<ActorMetaDataParsed> parse_actor_metadata_base64(std::string_view base64) {
    ValueResult<std::string> decoded = decode_base64(base64);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const std::uint8_t* bytes = reinterpret_cast<const std::uint8_t*>(decoded->data());
    if (decoded->size() < 4U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ActorMetaData is shorter than its version count",
                                          GSection));
    }
    const std::uint32_t raw_count = read_le32(bytes);
    const std::int32_t count = std::bit_cast<std::int32_t>(raw_count);
    if (count < 0 || static_cast<std::uint32_t>(count) > GMaxVersionEntries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ActorMetaData custom-version count is invalid", GSection,
                                          0U));
    }
    const std::uint64_t required = 4U + static_cast<std::uint64_t>(count) * GVersionEntryBytes;
    if (required > decoded->size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ActorMetaData custom-version container is truncated",
                                          GSection, 4U));
    }
    ActorMetaDataParsed parsed;
    parsed.versions.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t offset = 4U + static_cast<std::size_t>(index) * GVersionEntryBytes;
        ActorMetaDataVersion entry;
        entry.key.a = read_le32(bytes + offset);
        entry.key.b = read_le32(bytes + offset + 4U);
        entry.key.c = read_le32(bytes + offset + 8U);
        entry.key.d = read_le32(bytes + offset + 12U);
        const std::uint32_t raw_version = read_le32(bytes + offset + GGuidBytes);
        entry.version = std::bit_cast<std::int32_t>(raw_version);
        parsed.versions.push_back(entry);
    }
    parsed.descriptor.assign(bytes + required, bytes + decoded->size());
    return parsed;
}

Status inspect_actor_metadata_versions(const std::vector<ActorMetaDataVersion>& versions,
                                       ActorMetaDataVersionReport& out_report,
                                       std::string& out_opaque_reason) {
    out_report = {};
    bool seen[GKnownGates.size()] = {};
    for (std::size_t index = 0U; index < versions.size(); ++index) {
        const ActorMetaDataVersion& entry = versions[index];
        ++out_report.total_count;
        for (std::size_t prior = 0U; prior < index; ++prior) {
            if (versions[prior].key == entry.key) {
                out_report.duplicate_key = true;
                break;
            }
        }
        const KnownVersionGate* gate = find_known_gate(entry.key);
        if (gate == nullptr) {
            ++out_report.unknown_count;
            continue;
        }
        ++out_report.known_count;
        for (std::size_t gate_index = 0U; gate_index < GKnownGates.size(); ++gate_index) {
            if (GKnownGates[gate_index].key == entry.key) {
                seen[gate_index] = true;
                break;
            }
        }
        if (entry.version < 0) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              "ActorMetaData custom version is negative",
                                              GSection));
        }
        if (entry.version > gate->max_version) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_version,
                           "ActorMetaData custom version is newer than supported", GSection));
        }
        if (entry.version < gate->max_version) {
            ++out_report.historical_count;
        }
    }
    for (const bool present : seen) {
        if (!present) {
            ++out_report.missing_count;
        }
    }
    if (out_report.unknown_count != 0U) {
        out_opaque_reason =
            "Descriptor uses custom-version keys with no documented gate ordinal; payload "
            "preserved opaque";
    } else if (out_report.missing_count != 0U) {
        out_opaque_reason =
            "Descriptor custom-version container omits documented gate entries; payload "
            "preserved opaque";
    } else if (out_report.historical_count != 0U) {
        out_opaque_reason =
            "Descriptor uses older historical gate versions; payload preserved opaque";
    } else {
        out_opaque_reason =
            "Historical gate layouts are not completely covered; descriptor payload preserved "
            "opaque";
    }
    return {};
}

Status validate_actor_metadata_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        std::string& out_opaque_reason) {
    ActorMetaDataVersionReport report;
    const Status status = inspect_actor_metadata_versions(versions, report, out_opaque_reason);
    if (!status) {
        return status;
    }
    if (report.duplicate_key) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ActorMetaData custom version key is duplicated",
                                          GSection));
    }
    return {};
}

ValueResult<ActorMetaDataConsistency>
check_actor_metadata_consistency(const Package& package, std::string_view class_path,
                                 const ActorMetaDataParsed& descriptor,
                                 const WorldPartitionVersions& versions) {
    ActorMetaDataConsistency result;
    result.has_class_path = !class_path.empty();
    const Status gates = validate_world_partition_gate_versions(versions, true);
    if (!gates || !has_descriptor_gate_streams(versions)) {
        return result;
    }
    const std::span<const std::uint8_t> payload(descriptor.descriptor.data(),
                                                descriptor.descriptor.size());
    const ValueResult<WpActorDescriptorState> decoded =
        decode_wp_actor_descriptor(package, payload, versions);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    result.descriptor_decoded = true;
    const WpActorDescriptorInfo& info = decoded->info;
    result.has_descriptor_base_class = info.has_base_class;
    result.has_descriptor_native_class = info.has_native_class;
    const auto matches = [&package, &class_path](const WpAssetPathRef& ref) {
        const ValueResult<std::string> asset = resolve_name_ref(package, ref.asset_name);
        if (!asset) {
            return false;
        }
        std::string path;
        if (ref.has_package_name) {
            const ValueResult<std::string> package_text =
                resolve_name_ref(package, ref.package_name);
            if (!package_text) {
                return false;
            }
            path = *package_text;
            path.push_back('.');
            path += *asset;
        } else {
            path = *asset;
        }
        return package_ascii_name_equal(class_path, path);
    };
    if (info.has_base_class) {
        result.class_matches_base_class = matches(info.base_class);
    }
    if (info.has_native_class) {
        result.class_matches_native_class = matches(info.native_class);
    }
    return result;
}

Status validate_world_partition_gate_versions(const WorldPartitionVersions& versions,
                                              bool require_descriptor_streams) {
    struct GateStream {
        const char* name;
        bool present;
        const std::int32_t* value;
        bool descriptor_stream;
        std::int32_t maximum;
    };
    const GateStream streams[] = {
        {"FFortniteMainBranchObjectVersion", versions.has_fortnite_main, &versions.fortnite_main,
         true, GFortniteMainMaxGate},
        {"FFortniteSeasonBranchObjectVersion", versions.has_fortnite_season,
         &versions.fortnite_season, true, GFortniteSeasonMaxGate},
        {"FUE5ReleaseStreamObjectVersion", versions.has_ue5_release, &versions.ue5_release, true,
         GUe5ReleaseMaxGate},
        {"FUE5MainStreamObjectVersion", versions.has_ue5_main, &versions.ue5_main, true,
         GUe5MainMaxGate},
        {"FUE5SpecialProjectStreamObjectVersion", versions.has_ue5_special, &versions.ue5_special,
         false, 0},
        {"FFortniteReleaseBranchCustomObjectVersion", versions.has_fortnite_release,
         &versions.fortnite_release, false, 0},
        {"FReleaseObjectVersion", versions.has_release, &versions.release, false, 0},
        {"FEditorObjectVersion", versions.has_editor, &versions.editor, false, 0},
        {"FBlueprintsObjectVersion", versions.has_blueprints, &versions.blueprints, false, 0},
        {"FCoreObjectVersion", versions.has_core, &versions.core, false, 0},
        {"WorldSettingVer", versions.has_world_setting, &versions.world_setting, false, 0},
    };
    for (const GateStream& stream : streams) {
        if (!stream.present) {
            if (require_descriptor_streams && stream.descriptor_stream) {
                return std::unexpected(make_error(
                    ErrorCategory::unsupported_version,
                    std::string("World Partition descriptor gate stream ") + stream.name +
                        " is missing; refusing to guess an older descriptor branch without a "
                        "stored gate value",
                    GSection));
            }
            continue;
        }
        const std::int32_t value = *stream.value;
        if (value < 0) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              std::string("World Partition gate stream ") +
                                                  stream.name + " has a negative stored value " +
                                                  std::to_string(value),
                                              GSection));
        }
        if (stream.descriptor_stream && value > stream.maximum) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              std::string("World Partition gate stream ") +
                                                  stream.name + " value " + std::to_string(value) +
                                                  " exceeds the highest documented gate " +
                                                  std::to_string(stream.maximum),
                                              GSection));
        }
    }
    return {};
}

} // namespace libuasset
