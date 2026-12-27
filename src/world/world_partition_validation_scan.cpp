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

} // namespace

void resolve_actor_metadata_wp_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        WorldPartitionVersions& out_versions) noexcept {
    out_versions = WorldPartitionVersions{};
    for (const ActorMetaDataVersion& entry : versions) {
        if (entry.key == kFortniteMainBranchObjectVersionKey) {
            out_versions.fortnite_main = entry.version;
            out_versions.has_fortnite_main = true;
        } else if (entry.key == kFortniteReleaseBranchCustomObjectVersionKey) {
            out_versions.fortnite_release = entry.version;
            out_versions.has_fortnite_release = true;
        } else if (entry.key == kReleaseObjectVersionKey) {
            out_versions.release = entry.version;
            out_versions.has_release = true;
        } else if (entry.key == kEditorObjectVersionKey) {
            out_versions.editor = entry.version;
            out_versions.has_editor = true;
        } else if (entry.key == kBlueprintsObjectVersionKey) {
            out_versions.blueprints = entry.version;
            out_versions.has_blueprints = true;
        } else if (entry.key == kCoreObjectVersionKey) {
            out_versions.core = entry.version;
            out_versions.has_core = true;
        } else if (entry.key == kWorldSettingVersionKey) {
            out_versions.world_setting = entry.version;
            out_versions.has_world_setting = true;
        }
    }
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
            resolve_actor_metadata_wp_versions(match.versions, resolved);
            if (!has_descriptor_gate_streams(resolved)) {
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
