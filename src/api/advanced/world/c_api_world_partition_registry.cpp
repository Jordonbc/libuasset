#include <libuasset/advanced/world/world_partition_registry.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_metadata.h"

namespace {

using libuasset::ActorMetaDataVersion;
using libuasset::RegistryObjectEntry;
using libuasset::RegistryTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-partition-registry";
constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";

/** One discovered package-local registry object record. */
struct MatchRecord {
    std::uint32_t object_index = 0U;
    uasset_status status = UASSET_OK;
    bool has_class_tag = false;
    bool has_metadata_tag = false;
    bool has_class_path = false;
    bool has_metadata = false;
    std::string class_path;
    std::vector<ActorMetaDataVersion> versions;
    std::vector<std::uint8_t> descriptor;
    uasset_error match_error{};
};

/** Builds a structured per-match error without aborting the discovery pass. */
uasset_status record_error(MatchRecord& record, uasset_status code, libuasset::ErrorCategory category,
                       const char* message) {
    record.status = libuasset::c_api_detail::make_error_status(&record.match_error, code, category,
                                                               message, GSection);
    record.match_error.no_output = 1U;
    return record.status;
}

/** Records one tagged registry object as a valid match or structured error entry. */
void inspect_tagged_object(std::uint32_t object_index, const RegistryObjectEntry& object,
                           MatchRecord& record) {
    record.object_index = object_index;
    std::uint32_t class_tag_count = 0U;
    std::uint32_t metadata_tag_count = 0U;
    std::string class_text;
    std::string metadata_text;
    for (const RegistryTag& tag : object.tags) {
        const std::string key = tag.key.to_utf8();
        if (key == GActorMetaDataClassKey) {
            ++class_tag_count;
            if (class_tag_count == 1U) {
                class_text = tag.value.to_utf8();
            }
        } else if (key == GActorMetaDataKey) {
            ++metadata_tag_count;
            if (metadata_tag_count == 1U) {
                metadata_text = tag.value.to_utf8();
            }
        }
    }
    record.has_class_tag = class_tag_count != 0U;
    record.has_metadata_tag = metadata_tag_count != 0U;
    if (!record.has_class_tag && !record.has_metadata_tag) {
        return;
    }
    if (class_tag_count == 1U) {
        record.has_class_path = true;
        record.class_path = std::move(class_text);
    }
    if (class_tag_count > 1U || metadata_tag_count > 1U) {
        (void)record_error(record, UASSET_ERROR_MALFORMED_STRUCTURE,
                           libuasset::ErrorCategory::malformed_structure,
                           "Actor registry metadata tag key is duplicated");
        return;
    }
    if (class_tag_count == 0U || metadata_tag_count == 0U) {
        const char* message =
            class_tag_count == 0U
                ? "ActorMetaDataClass tag is missing while ActorMetaData is present"
                : "ActorMetaData tag is missing while ActorMetaDataClass is present";
        (void)record_error(record, UASSET_ERROR_MALFORMED_STRUCTURE,
                           libuasset::ErrorCategory::malformed_structure, message);
        return;
    }
    ValueResult<libuasset::ActorMetaDataParsed> parsed =
        libuasset::parse_actor_metadata_base64(metadata_text);
    if (!parsed) {
        record.status = set_error(&record.match_error, parsed.error());
        record.match_error.no_output = 1U;
        return;
    }
    record.status = UASSET_OK;
    record.has_metadata = true;
    record.versions = std::move(parsed->versions);
    record.descriptor = std::move(parsed->descriptor);
}

/** Builds the public per-match info record from internal storage. */
uasset_actor_registry_match_info public_match_info(const MatchRecord& record) {
    uasset_actor_registry_match_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.object_index = record.object_index;
    info.status = record.status;
    info.version_count =
        record.has_metadata ? static_cast<std::uint32_t>(record.versions.size()) : 0U;
    info.descriptor_size =
        record.has_metadata ? static_cast<std::uint64_t>(record.descriptor.size()) : 0U;
    info.has_class_tag = record.has_class_tag ? 1U : 0U;
    info.has_metadata_tag = record.has_metadata_tag ? 1U : 0U;
    info.has_class_path = record.has_class_path ? 1U : 0U;
    info.has_metadata = record.has_metadata ? 1U : 0U;
    info.has_error = record.status != UASSET_OK ? 1U : 0U;
    return info;
}

} // namespace

struct uasset_actor_registry_discovery {
    std::vector<MatchRecord> matches;
    uasset_actor_registry_discovery_info info{};
};

uasset_status uasset_package_discover_actor_registry_metadata(const uasset_package* package,
                                                      uasset_actor_registry_discovery** out_discovery,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_discovery == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and discovery output are required", GSection);
            }
            const std::vector<RegistryObjectEntry>& objects =
                package->package.asset_registry.objects;
            if (objects.size() > std::numeric_limits<std::uint32_t>::max()) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Package-local registry object count exceeds output bounds",
                                    GSection);
            }
            std::unique_ptr<uasset_actor_registry_discovery> discovery =
                std::make_unique<uasset_actor_registry_discovery>();
            discovery->info.struct_size = static_cast<std::uint32_t>(sizeof(discovery->info));
            discovery->matches.reserve(objects.size());
            std::uint32_t valid_count = 0U;
            std::uint32_t error_count = 0U;
            for (std::uint32_t object_index = 0U;
                 object_index < static_cast<std::uint32_t>(objects.size()); ++object_index) {
                MatchRecord record;
                inspect_tagged_object(object_index, objects[object_index], record);
                if (!record.has_class_tag && !record.has_metadata_tag) {
                    continue;
                }
                if (record.status == UASSET_OK) {
                    ++valid_count;
                } else {
                    ++error_count;
                }
                discovery->matches.push_back(std::move(record));
            }
            discovery->info.registry_object_count = static_cast<std::uint32_t>(objects.size());
            discovery->info.match_count = static_cast<std::uint32_t>(discovery->matches.size());
            discovery->info.valid_match_count = valid_count;
            discovery->info.error_count = error_count;
            discovery->info.ignored_object_count =
                discovery->info.registry_object_count - discovery->info.match_count;
            *out_discovery = discovery.release();
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry discovery failure");
}

uasset_status uasset_actor_registry_discovery_get_info(const uasset_actor_registry_discovery* discovery,
                                               uasset_actor_registry_discovery_info* out_info,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (discovery == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Discovery snapshot and info output are required", GSection);
            }
            *out_info = discovery->info;
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry discovery info read failure");
}

uint32_t uasset_actor_registry_discovery_match_count(const uasset_actor_registry_discovery* discovery) {
    return discovery == nullptr ? 0U : discovery->info.match_count;
}

uasset_status uasset_actor_registry_discovery_get_match(const uasset_actor_registry_discovery* discovery,
                                                std::uint32_t match_index,
                                                uasset_actor_registry_match_info* out_info,
                                                uasset_string* out_class_path,
                                                uasset_actor_metadata** out_metadata,
                                                uasset_error* out_match_error, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (discovery == nullptr || out_info == nullptr ||
                match_index >= discovery->matches.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Discovery snapshot, match index and info output are required",
                                    GSection);
            }
            const MatchRecord& record = discovery->matches[match_index];
            std::unique_ptr<uasset_actor_metadata> local_metadata;
            if (out_metadata != nullptr && record.has_metadata) {
                local_metadata = std::make_unique<uasset_actor_metadata>();
                local_metadata->versions = record.versions;
                local_metadata->descriptor = record.descriptor;
            }
            uasset_string local_text{};
            if (out_class_path != nullptr) {
                const uasset_status text_status = make_uasset_string(record.class_path, &local_text, error);
                if (text_status != UASSET_OK) {
                    return text_status;
                }
            }
            *out_info = public_match_info(record);
            if (out_class_path != nullptr) {
                *out_class_path = local_text;
            }
            if (out_metadata != nullptr) {
                *out_metadata = local_metadata.release();
            }
            if (out_match_error != nullptr) {
                if (record.status == UASSET_OK) {
                    uasset_error_clear(out_match_error);
                } else {
                    *out_match_error = record.match_error;
                }
            }
            return UASSET_OK;
        },
        GSection, "Unexpected actor registry match read failure");
}

void uasset_actor_registry_discovery_release(uasset_actor_registry_discovery* discovery) {
    delete discovery;
}
