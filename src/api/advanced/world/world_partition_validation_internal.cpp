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
/** Owned decoded actor descriptor handle. */
using DescriptorOwner = std::unique_ptr<uasset_wp_actor_descriptor, void (*)(uasset_wp_actor_descriptor*)>;

/** Copies one structured per-match error into the caller error output. */
uasset_status propagate_match_error(uasset_error* error, const uasset_error& source, uasset_status status) {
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

uasset_status resolve_name_text(const uasset_package* package, uasset_name_ref name, std::string& out,
                                uasset_error* error) {
    OwnedUassetString resolved;
    const uasset_status status =
        uasset_package_resolve_name(const_cast<uasset_package*>(package), name, resolved.out(), error);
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
                                             const uasset_world_partition_versions* versions,
                                             bool collect_data_layer_names, ActorDescriptorScan& out,
                                             uasset_error* error) {
    out.match_count = 0U;
    out.skipped_count = 0U;
    out.decoded.clear();
    uasset_actor_registry_discovery* raw_discovery = nullptr;
    uasset_status status = uasset_package_discover_actor_registry_metadata(package, &raw_discovery, error);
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
        status =
            uasset_actor_registry_discovery_get_match(discovery.get(), match_index, &record.match_info,
                                                      nullptr, &raw_metadata, &match_error, error);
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
        uasset_world_partition_versions resolved;
        std::memset(&resolved, 0, sizeof(resolved));
        const uasset_world_partition_versions* effective = versions;
        if (effective == nullptr) {
            std::uint8_t complete = 0U;
            status =
                uasset_actor_metadata_resolve_wp_versions(metadata.get(), &resolved, &complete, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (!has_descriptor_gate_streams(resolved)) {
                ++out.skipped_count;
                continue;
            }
            effective = &resolved;
        }
        uasset_wp_actor_descriptor* raw_descriptor = nullptr;
        std::size_t consumed = 0U;
        status = uasset_package_decode_world_partition_actor_descriptor(
            package, descriptor_data, descriptor_size, effective, &raw_descriptor, &consumed,
            error);
        if (status != UASSET_OK) {
            return status;
        }
        const DescriptorOwner descriptor(raw_descriptor, &uasset_wp_actor_descriptor_release);
        std::memset(&record.info, 0, sizeof(record.info));
        status = uasset_wp_actor_descriptor_get_info(descriptor.get(), &record.info, error);
        if (status != UASSET_OK) {
            return status;
        }
        if (collect_data_layer_names) {
            record.data_layers.reserve(record.info.data_layer_count);
            for (std::uint32_t index = 0U; index < record.info.data_layer_count; ++index) {
                uasset_name_ref name{};
                status =
                    uasset_wp_actor_descriptor_get_data_layer(descriptor.get(), index, &name, error);
                if (status != UASSET_OK) {
                    return status;
                }
                record.data_layers.push_back(name);
            }
        }
        out.decoded.push_back(std::move(record));
    }
    return UASSET_OK;
}

} // namespace libuasset::c_api_detail
