#include "api/advanced/world/world_partition_validation_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_metadata.h"
#include "world/world_partition_validation.h"

namespace libuasset::c_api_detail {
namespace {

/** Owned discovery handle used while scanning actor registry matches. */
using DiscoveryOwner =
    std::unique_ptr<uasset_actor_registry_discovery, void (*)(uasset_actor_registry_discovery*)>;
/** Owned metadata handle for one matched actor entry. */
using MetadataOwner = std::unique_ptr<uasset_actor_metadata, void (*)(uasset_actor_metadata*)>;

/** Copies one structured per-match error into the caller error output. */
uasset_status propagate_match_error(uasset_error* error, const uasset_error& source,
                                    uasset_status status) {
    if (error != nullptr) {
        *error = source;
        error->struct_size = static_cast<std::uint32_t>(sizeof(uasset_error));
        error->code = status;
        error->severity = UASSET_SEVERITY_ERROR;
        if (error->category[0] == '\0') {
            copy_c_string(error->category, sizeof(error->category), uasset_status_name(status));
        }
        if (error->message[0] == '\0') {
            copy_c_string(error->message, sizeof(error->message),
                          "Actor registry metadata match failed");
        }
        if (error->section[0] == '\0') {
            copy_c_string(error->section, sizeof(error->section), "world-partition-registry");
        }
        error->no_output = 1U;
    }
    return status;
}

/** Returns the next export super reference for a class chain walk. */
std::optional<std::int32_t> next_super_reference(const uasset_package* package,
                                                 const uasset_object_graph* graph,
                                                 std::int32_t current) {
    if (current <= 0) {
        return std::nullopt;
    }
    const std::size_t index = static_cast<std::size_t>(current - 1);
    if (graph != nullptr) {
        uasset_object_graph_node_info node;
        std::memset(&node, 0, sizeof(node));
        if (uasset_object_graph_get_export_node(graph, static_cast<std::uint32_t>(index), &node,
                                                nullptr) != UASSET_OK) {
            return std::nullopt;
        }
        return node.super_ref;
    }
    if (index >= package->package.exports.entries().size()) {
        return std::nullopt;
    }
    return package->package.exports.entries()[index].super_index;
}

} // namespace

WorldPartitionVersions
translate_world_partition_versions(const uasset_world_partition_versions& versions) noexcept {
    WorldPartitionVersions result;
    result.has_fortnite_main = versions.has_fortnite_main != 0U;
    result.has_fortnite_season = versions.has_fortnite_season != 0U;
    result.has_ue5_release = versions.has_ue5_release != 0U;
    result.has_ue5_main = versions.has_ue5_main != 0U;
    result.has_ue5_special = versions.has_ue5_special != 0U;
    result.has_fortnite_release = versions.has_fortnite_release != 0U;
    result.has_release = versions.has_release != 0U;
    result.has_editor = versions.has_editor != 0U;
    result.has_blueprints = versions.has_blueprints != 0U;
    result.has_core = versions.has_core != 0U;
    result.has_world_setting = versions.has_world_setting != 0U;
    result.fortnite_main = versions.fortnite_main;
    result.fortnite_season = versions.fortnite_season;
    result.ue5_release = versions.ue5_release;
    result.ue5_main = versions.ue5_main;
    result.ue5_special = versions.ue5_special;
    result.fortnite_release = versions.fortnite_release;
    result.release = versions.release;
    result.editor = versions.editor;
    result.blueprints = versions.blueprints;
    result.core = versions.core;
    result.world_setting = versions.world_setting;
    return result;
}

uasset_status resolve_name_text(const uasset_package* package, uasset_name_ref name,
                                std::string& out, uasset_error* error) {
    OwnedUassetString resolved;
    const uasset_status status = uasset_package_resolve_name(const_cast<uasset_package*>(package),
                                                             name, resolved.out(), error);
    if (status != UASSET_OK) {
        return status;
    }
    const uasset_string& value = resolved.value();
    out.clear();
    if (value.data != nullptr) {
        out.assign(value.data, value.length);
    }
    return UASSET_OK;
}

bool class_ref_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
                             std::int32_t class_ref, const char* base_path) {
    if (package == nullptr || base_path == nullptr) {
        return false;
    }
    const ClassSuperResolver resolver = [package, graph](std::int32_t current) {
        return next_super_reference(package, graph, current);
    };
    return libuasset::class_ref_is_or_derives(package->package, class_ref, base_path, resolver);
}

bool export_class_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
                                std::uint32_t export_index, const char* base_path) {
    if (package == nullptr || base_path == nullptr) {
        return false;
    }
    const ClassSuperResolver resolver = [package, graph](std::int32_t current) {
        return next_super_reference(package, graph, current);
    };
    return libuasset::export_class_is_or_derives(package->package, export_index, base_path,
                                                 resolver);
}

uasset_status scan_package_actor_descriptors(const uasset_package* package,
                                             const libuasset::WorldPartitionVersions* versions,
                                             bool collect_data_layer_names,
                                             ActorDescriptorScan& out, uasset_error* error) {
    out.match_count = 0U;
    out.skipped_count = 0U;
    out.decoded.clear();
    uasset_actor_registry_discovery* raw_discovery = nullptr;
    uasset_status status =
        uasset_package_discover_actor_registry_metadata(package, &raw_discovery, error);
    if (status != UASSET_OK) {
        return status;
    }
    const DiscoveryOwner discovery(raw_discovery, &uasset_actor_registry_discovery_release);
    out.match_count = uasset_actor_registry_discovery_match_count(discovery.get());
    for (std::uint32_t match_index = 0U; match_index < out.match_count; ++match_index) {
        ActorDescriptorRecord record;
        std::memset(&record.match_info, 0, sizeof(record.match_info));
        uasset_actor_metadata* raw_metadata = nullptr;
        uasset_error match_error;
        std::memset(&match_error, 0, sizeof(match_error));
        status = uasset_actor_registry_discovery_get_match(discovery.get(), match_index,
                                                           &record.match_info, nullptr,
                                                           &raw_metadata, &match_error, error);
        if (status != UASSET_OK) {
            return status;
        }
        if (record.match_info.status != UASSET_OK) {
            return propagate_match_error(error, match_error, record.match_info.status);
        }
        const MetadataOwner metadata(raw_metadata, &uasset_actor_metadata_release);
        if (metadata == nullptr) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                "Actor registry metadata entry has no decoded metadata payload",
                                "world-partition-registry");
        }
        std::string opaque_reason;
        const libuasset::Status versions_status =
            libuasset::validate_actor_metadata_versions(metadata->versions, opaque_reason);
        if (!versions_status) {
            return set_error(error, versions_status.error());
        }
        const std::uint8_t* descriptor_data = nullptr;
        std::size_t descriptor_size = 0U;
        status = uasset_actor_metadata_get_descriptor(metadata.get(), &descriptor_data,
                                                      &descriptor_size, error);
        if (status != UASSET_OK) {
            return status;
        }
        libuasset::WorldPartitionVersions resolved;
        const libuasset::WorldPartitionVersions* effective = versions;
        if (effective == nullptr) {
            uasset_world_partition_versions resolved_public;
            std::memset(&resolved_public, 0, sizeof(resolved_public));
            std::uint8_t complete = 0U;
            status = uasset_actor_metadata_resolve_wp_versions(metadata.get(), &resolved_public,
                                                               &complete, error);
            if (status != UASSET_OK) {
                return status;
            }
            resolved = translate_world_partition_versions(resolved_public);
            if (!has_descriptor_gate_streams(resolved)) {
                ++out.skipped_count;
                continue;
            }
            effective = &resolved;
        } else {
            const libuasset::Status gate_status =
                libuasset::validate_world_partition_gate_versions(*effective, true);
            if (!gate_status) {
                return set_error(error, gate_status.error());
            }
        }
        const libuasset::ValueResult<libuasset::WpActorDescriptorState> decoded =
            libuasset::decode_wp_actor_descriptor(
                package->package, std::span<const std::uint8_t>(descriptor_data, descriptor_size),
                *effective);
        if (!decoded) {
            return set_error(error, decoded.error());
        }
        record.info = decoded->info;
        if (collect_data_layer_names) {
            record.data_layers = decoded->data_layers;
        }
        out.decoded.push_back(std::move(record));
    }
    return UASSET_OK;
}

} // namespace libuasset::c_api_detail
