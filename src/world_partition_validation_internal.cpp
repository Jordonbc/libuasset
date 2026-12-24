#include "world_partition_validation_internal.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <utility>

#include "c_api_internal.h"
#include "c_api_owned_string.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "package_object_class.h"
#include "world_partition_descriptor.h"
#include "world_partition_metadata.h"

namespace libuasset::c_api_detail {
namespace {

constexpr std::size_t GMaxClassChainDepth = 128U;

/** Owned discovery handle used while scanning actor registry matches. */
using DiscoveryOwner =
    std::unique_ptr<lu_actor_registry_discovery, void (*)(lu_actor_registry_discovery*)>;
/** Owned metadata handle for one matched actor entry. */
using MetadataOwner = std::unique_ptr<lu_actor_metadata, void (*)(lu_actor_metadata*)>;
/** Owned decoded actor descriptor handle. */
using DescriptorOwner = std::unique_ptr<lu_wp_actor_descriptor, void (*)(lu_wp_actor_descriptor*)>;

/** Copies one structured per-match error into the caller error output. */
lu_status propagate_match_error(lu_error* error, const lu_error& source, lu_status status) {
    if (error != nullptr) {
        *error = source;
        error->struct_size = static_cast<std::uint32_t>(sizeof(lu_error));
        error->code = status;
        error->severity = LU_SEVERITY_ERROR;
        if (error->category[0] == '\0') {
            copy_c_string(error->category, sizeof(error->category), lu_status_name(status));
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
bool next_super_reference(const lu_package* package, const lu_object_graph* graph,
                          std::int32_t current, std::int32_t& out) {
    if (current <= 0) {
        return false;
    }
    const std::size_t index = static_cast<std::size_t>(current - 1);
    if (graph != nullptr) {
        lu_object_graph_node_info node;
        std::memset(&node, 0, sizeof(node));
        if (lu_object_graph_get_export_node(graph, static_cast<std::uint32_t>(index), &node,
                                            nullptr) != LU_OK) {
            return false;
        }
        out = node.super_ref;
        return true;
    }
    if (index >= package->package.exports.entries().size()) {
        return false;
    }
    out = package->package.exports.entries()[index].super_index;
    return true;
}

} // namespace

std::string package_component_from_path(std::string_view path) {
    std::size_t cut = std::string::npos;
    const std::size_t dot = path.find('.');
    const std::size_t colon = path.find(':');
    if (dot != std::string::npos) {
        cut = dot;
    }
    if (colon != std::string::npos && (cut == std::string::npos || colon < cut)) {
        cut = colon;
    }
    return std::string(cut == std::string::npos ? path : path.substr(0U, cut));
}

bool has_descriptor_gate_streams(const lu_world_partition_versions& versions) noexcept {
    return versions.has_fortnite_main != 0U && versions.has_fortnite_season != 0U &&
           versions.has_ue5_release != 0U && versions.has_ue5_main != 0U;
}

lu_status resolve_name_text(const lu_package* package, lu_name_ref name, std::string& out,
                            lu_error* error) {
    OwnedLuString resolved;
    const lu_status status = lu_package_resolve_name(const_cast<lu_package*>(package), name,
                                                     resolved.out(), error);
    if (status != LU_OK) {
        return status;
    }
    const lu_string& value = resolved.value();
    out.clear();
    if (value.data != nullptr) {
        out.assign(value.data, value.length);
    }
    return LU_OK;
}

bool class_ref_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                             std::int32_t class_ref, const char* base_path) {
    if (package == nullptr || base_path == nullptr) {
        return false;
    }
    std::vector<std::int32_t> visited;
    std::int32_t current = class_ref;
    while (current != 0 && visited.size() < GMaxClassChainDepth) {
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
            return false;
        }
        visited.push_back(current);
        const ValueResult<std::string> path =
            resolve_object_path(package->package, current, {});
        if (path && package_ascii_name_equal(*path, base_path)) {
            return true;
        }
        if (!next_super_reference(package, graph, current, current)) {
            return false;
        }
    }
    return false;
}

bool export_class_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                                std::uint32_t export_index, const char* base_path) {
    if (package == nullptr ||
        export_index >= package->package.exports.entries().size()) {
        return false;
    }
    const ExportEntry& entry = package->package.exports.entries()[export_index];
    return class_ref_is_or_derives(package, graph, entry.class_index, base_path);
}

lu_status scan_package_actor_descriptors(const lu_package* package,
                                         const lu_world_partition_versions* versions,
                                         bool collect_data_layer_names,
                                         ActorDescriptorScan& out, lu_error* error) {
    out.match_count = 0U;
    out.skipped_count = 0U;
    out.decoded.clear();
    lu_actor_registry_discovery* raw_discovery = nullptr;
    lu_status status = lu_package_discover_actor_registry_metadata(package, &raw_discovery, error);
    if (status != LU_OK) {
        return status;
    }
    const DiscoveryOwner discovery(raw_discovery, &lu_actor_registry_discovery_release);
    out.match_count = lu_actor_registry_discovery_match_count(discovery.get());
    for (std::uint32_t match_index = 0U; match_index < out.match_count; ++match_index) {
        ActorDescriptorRecord record;
        std::memset(&record.match_info, 0, sizeof(record.match_info));
        lu_actor_metadata* raw_metadata = nullptr;
        lu_error match_error;
        std::memset(&match_error, 0, sizeof(match_error));
        status = lu_actor_registry_discovery_get_match(discovery.get(), match_index,
                                                       &record.match_info, nullptr,
                                                       &raw_metadata, &match_error, error);
        if (status != LU_OK) {
            return status;
        }
        if (record.match_info.status != LU_OK) {
            return propagate_match_error(error, match_error, record.match_info.status);
        }
        const MetadataOwner metadata(raw_metadata, &lu_actor_metadata_release);
        if (metadata == nullptr) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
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
        status = lu_actor_metadata_get_descriptor(metadata.get(), &descriptor_data,
                                                  &descriptor_size, error);
        if (status != LU_OK) {
            return status;
        }
        lu_world_partition_versions resolved;
        std::memset(&resolved, 0, sizeof(resolved));
        const lu_world_partition_versions* effective = versions;
        if (effective == nullptr) {
            std::uint8_t complete = 0U;
            status =
                lu_actor_metadata_resolve_wp_versions(metadata.get(), &resolved, &complete, error);
            if (status != LU_OK) {
                return status;
            }
            if (!has_descriptor_gate_streams(resolved)) {
                ++out.skipped_count;
                continue;
            }
            effective = &resolved;
        }
        lu_wp_actor_descriptor* raw_descriptor = nullptr;
        std::size_t consumed = 0U;
        status = lu_package_decode_world_partition_actor_descriptor(
            package, descriptor_data, descriptor_size, effective, &raw_descriptor, &consumed,
            error);
        if (status != LU_OK) {
            return status;
        }
        const DescriptorOwner descriptor(raw_descriptor, &lu_wp_actor_descriptor_release);
        std::memset(&record.info, 0, sizeof(record.info));
        status = lu_wp_actor_descriptor_get_info(descriptor.get(), &record.info, error);
        if (status != LU_OK) {
            return status;
        }
        if (collect_data_layer_names) {
            record.data_layers.reserve(record.info.data_layer_count);
            for (std::uint32_t index = 0U; index < record.info.data_layer_count; ++index) {
                lu_name_ref name{};
                status = lu_wp_actor_descriptor_get_data_layer(descriptor.get(), index, &name,
                                                               error);
                if (status != LU_OK) {
                    return status;
                }
                record.data_layers.push_back(name);
            }
        }
        out.decoded.push_back(std::move(record));
    }
    return LU_OK;
}

} // namespace libuasset::c_api_detail
