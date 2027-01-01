// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_validation_scan.h"

#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <utility>

#include "core/error.h"
#include "core/versioning.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_registry.h"
#include "world/world_partition_validation.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-partition-registry";

/** One discovered package-local registry object record. */
struct DescriptorMatch {
    std::uint32_t object_index = 0U;
    bool is_match = false;
    bool valid = true;
    Error error;
    std::vector<ActorMetaDataVersion> versions;
    std::vector<std::uint8_t> descriptor;
};

/** Records one malformed registry metadata match without aborting discovery. */
void record_match_error(DescriptorMatch& record, ErrorCategory category, const char* message) {
    record.valid = false;
    record.error = make_error(category, message, GSection);
}

/** Inspects one tagged registry object as a valid or errored match. */
DescriptorMatch inspect_registry_object(std::uint32_t object_index,
                                        const RegistryObjectEntry& object) {
    DescriptorMatch record;
    record.object_index = object_index;
    RegistryMetadataClassification classification = classify_registry_metadata_tags(object.tags);
    if (classification.state == RegistryMetadataState::no_match) {
        return record;
    }
    record.is_match = true;
    if (classification.state == RegistryMetadataState::malformed) {
        record_match_error(record, ErrorCategory::malformed_structure,
                           classification.message.c_str());
        return record;
    }
    ValueResult<ActorMetaDataParsed> parsed =
        parse_actor_metadata_base64(classification.metadata_text);
    if (!parsed) {
        record.valid = false;
        record.error = parsed.error();
        return record;
    }
    record.versions = std::move(parsed->versions);
    record.descriptor = std::move(parsed->descriptor);
    return record;
}

/** Assigns one mapped stream, clearing it when a duplicate key is seen. */
bool assign_wp_stream(std::int32_t& value, bool& has, std::int32_t version) noexcept {
    if (has) {
        value = 0;
        has = false;
        return false;
    }
    value = version;
    has = true;
    return true;
}

/** Applies one mapped custom-version entry; false on duplicate mapped key. */
bool apply_wp_version_entry(const Guid& key, std::int32_t version,
                            WorldPartitionVersions& out_versions) noexcept {
    if (key == kFortniteMainBranchObjectVersionKey) {
        return assign_wp_stream(out_versions.fortnite_main, out_versions.has_fortnite_main,
                                version);
    }
    if (key == kFortniteSeasonBranchObjectVersionKey) {
        return assign_wp_stream(out_versions.fortnite_season, out_versions.has_fortnite_season,
                                version);
    }
    if (key == kUe5MainStreamObjectVersionKey) {
        return assign_wp_stream(out_versions.ue5_main, out_versions.has_ue5_main, version);
    }
    if (key == kUe5ReleaseStreamObjectVersionKey) {
        return assign_wp_stream(out_versions.ue5_release, out_versions.has_ue5_release, version);
    }
    if (key == kUe5SpecialProjectStreamObjectVersionKey) {
        return assign_wp_stream(out_versions.ue5_special, out_versions.has_ue5_special, version);
    }
    if (key == kFortniteReleaseBranchCustomObjectVersionKey) {
        return assign_wp_stream(out_versions.fortnite_release, out_versions.has_fortnite_release,
                                version);
    }
    if (key == kReleaseObjectVersionKey) {
        return assign_wp_stream(out_versions.release, out_versions.has_release, version);
    }
    if (key == kEditorObjectVersionKey) {
        return assign_wp_stream(out_versions.editor, out_versions.has_editor, version);
    }
    if (key == kBlueprintsObjectVersionKey) {
        return assign_wp_stream(out_versions.blueprints, out_versions.has_blueprints, version);
    }
    if (key == kCoreObjectVersionKey) {
        return assign_wp_stream(out_versions.core, out_versions.has_core, version);
    }
    if (key == kWorldSettingVersionKey) {
        return assign_wp_stream(out_versions.world_setting, out_versions.has_world_setting,
                                version);
    }
    return true;
}

} // namespace

bool resolve_package_wp_versions(const Package& package,
                                 WorldPartitionVersions& out_versions) noexcept {
    out_versions = WorldPartitionVersions{};
    bool valid = true;
    const std::vector<CustomVersionEntry>& entries = package.summary.custom_versions.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        for (std::size_t prior = 0U; prior < index; ++prior) {
            if (entries[prior].key == entries[index].key) {
                valid = false;
                break;
            }
        }
        if (!apply_wp_version_entry(entries[index].key, entries[index].version, out_versions)) {
            valid = false;
        }
    }
    return valid;
}

bool resolve_actor_metadata_wp_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        WorldPartitionVersions& out_versions) noexcept {
    out_versions = WorldPartitionVersions{};
    bool valid = true;
    for (std::size_t index = 0U; index < versions.size(); ++index) {
        for (std::size_t prior = 0U; prior < index; ++prior) {
            if (versions[prior].key == versions[index].key) {
                valid = false;
                break;
            }
        }
        if (!apply_wp_version_entry(versions[index].key, versions[index].version, out_versions)) {
            valid = false;
        }
    }
    return valid;
}

Status scan_package_actor_descriptors(const Package& package,
                                      const WorldPartitionVersions* versions,
                                      bool collect_data_layer_names, ActorDescriptorScan& out) {
    out.match_count = 0U;
    out.skipped_count = 0U;
    out.decoded.clear();
    const std::vector<RegistryObjectEntry>& objects = package.asset_registry.objects;
    if (objects.size() > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error,
                       "Package-local registry object count exceeds output bounds", GSection));
    }
    std::vector<DescriptorMatch> matches;
    matches.reserve(objects.size());
    for (std::uint32_t object_index = 0U; object_index < static_cast<std::uint32_t>(objects.size());
         ++object_index) {
        DescriptorMatch record = inspect_registry_object(object_index, objects[object_index]);
        if (!record.is_match) {
            continue;
        }
        matches.push_back(std::move(record));
    }
    out.match_count = static_cast<std::uint32_t>(matches.size());
    for (DescriptorMatch& match : matches) {
        if (!match.valid) {
            return std::unexpected(match.error);
        }
        std::string opaque_reason;
        const Status versions_status =
            validate_actor_metadata_versions(match.versions, opaque_reason);
        if (!versions_status) {
            return std::unexpected(versions_status.error());
        }
        WorldPartitionVersions resolved;
        const WorldPartitionVersions* effective = versions;
        if (effective == nullptr) {
            const bool resolved_ok = resolve_actor_metadata_wp_versions(match.versions, resolved);
            if (!resolved_ok || !has_descriptor_gate_streams(resolved)) {
                ++out.skipped_count;
                continue;
            }
            effective = &resolved;
        } else {
            const Status gate_status = validate_world_partition_gate_versions(*effective, true);
            if (!gate_status) {
                return std::unexpected(gate_status.error());
            }
        }
        const ValueResult<WpActorDescriptorState> decoded = decode_wp_actor_descriptor(
            package,
            std::span<const std::uint8_t>(match.descriptor.data(), match.descriptor.size()),
            *effective);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        ActorDescriptorRecord record;
        record.object_index = match.object_index;
        record.info = decoded->info;
        if (collect_data_layer_names) {
            record.data_layers = decoded->data_layers;
        }
        out.decoded.push_back(std::move(record));
    }
    return {};
}

} // namespace libuasset
