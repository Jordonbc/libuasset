// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/level_property_access.h"

struct uasset_world_members {
    uasset_world_members_info info{};
    std::vector<std::int32_t> streaming_levels;
    std::vector<std::int32_t> extra_referenced_objects;
    std::vector<std::int32_t> layers;
};

struct uasset_actor_fields {
    uasset_actor_fields_info info{};
    std::vector<libuasset::NameRef> tags;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GWorldObjectsSection = "world-objects";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr std::size_t GGuidWords = 4U;

/** Extracts an object reference from one named property when present. */
uasset_status decode_object_ref_field(libuasset::LevelPropertyAccessor& accessor, const char* field,
                                      bool& found, std::int32_t& out, uasset_error* error) {
    found = false;
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    const libuasset::Status node_status = libuasset::value_root(*value, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    const libuasset::Status ref_status = libuasset::value_object_ref(*root, out);
    if (!ref_status) {
        return set_error(error, ref_status.error());
    }
    return UASSET_OK;
}

/** Extracts a Name/Enum reference from one named property when present. */
uasset_status decode_name_ref_field(libuasset::LevelPropertyAccessor& accessor, const char* field,
                                    bool& found, libuasset::NameRef& out, uasset_error* error) {
    found = false;
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    const libuasset::Status node_status = libuasset::value_root(*value, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (!libuasset::value_name_ref(*root, out)) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Expected Name/Enum property value", GWorldObjectsSection);
    }
    return UASSET_OK;
}

/** Extracts a boolean scalar from one named property when present. */
uasset_status decode_bool_field(libuasset::LevelPropertyAccessor& accessor, const char* field,
                                bool& found, bool& out, uasset_error* error) {
    found = false;
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::Status bool_status = libuasset::value_bool(*value, out);
    if (!bool_status) {
        return set_error(error, bool_status.error());
    }
    return UASSET_OK;
}

/** Decodes one 16-byte FGuid struct property value. */
uasset_status decode_guid_field(const uasset_package* package,
                                libuasset::LevelPropertyAccessor& accessor, const char* field,
                                bool& found, std::uint32_t out_words[4], uasset_error* error) {
    found = false;
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    const libuasset::Status node_status = libuasset::value_root(*value, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (root->value_offset > value->value_bytes.size() ||
        root->value_size > value->value_bytes.size() - root->value_offset) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FGuid struct value is not sixteen wire bytes", GWorldObjectsSection);
    }
    std::uint32_t words[GGuidWords] = {};
    const libuasset::Status guid_status = libuasset::decode_guid_wire(
        package->package,
        std::span<const std::uint8_t>(value->value_bytes.data() + root->value_offset,
                                      root->value_size),
        words);
    if (!guid_status) {
        if (guid_status.error().category == libuasset::ErrorCategory::malformed_property) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "FGuid struct value is not sixteen wire bytes",
                                GWorldObjectsSection);
        }
        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, "FGuid value is truncated",
                            GWorldObjectsSection);
    }
    for (std::size_t index = 0U; index < GGuidWords; ++index) {
        out_words[index] = words[index];
    }
    return UASSET_OK;
}

/** Decodes an ArrayProperty of object references into package indices. */
uasset_status decode_object_array_field(libuasset::LevelPropertyAccessor& accessor,
                                        const char* field, bool& found,
                                        std::vector<std::int32_t>& out, uasset_error* error) {
    found = false;
    out.clear();
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    libuasset::Status node_status = libuasset::value_root(*value, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (root->kind != libuasset::GValueKindArray) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Expected ArrayProperty of object references", GWorldObjectsSection);
    }
    node_status = libuasset::for_each_child(
        *value, *root, [&](std::uint32_t, const libuasset::DecodedValueNode& child) {
            std::int32_t ref = 0;
            const libuasset::Status ref_status = libuasset::value_object_ref(child, ref);
            if (!ref_status) {
                return ref_status;
            }
            out.push_back(ref);
            return libuasset::Status{};
        });
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    return UASSET_OK;
}

/** Decodes an ArrayProperty of Names into FName references. */
uasset_status decode_name_array_field(libuasset::LevelPropertyAccessor& accessor, const char* field,
                                      bool& found, std::vector<libuasset::NameRef>& out,
                                      uasset_error* error) {
    found = false;
    out.clear();
    std::optional<libuasset::DecodedPropertyValue> value;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    libuasset::Status node_status = libuasset::value_root(*value, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (root->kind != libuasset::GValueKindArray) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Expected ArrayProperty of FName values", GWorldObjectsSection);
    }
    node_status = libuasset::for_each_child(
        *value, *root, [&](std::uint32_t, const libuasset::DecodedValueNode& child) {
            libuasset::NameRef name;
            if (!libuasset::value_name_ref(child, name)) {
                return libuasset::Status(std::unexpected(libuasset::make_error(
                    libuasset::ErrorCategory::malformed_property,
                    "Array element is not an FName value", GWorldObjectsSection)));
            }
            out.push_back(name);
            return libuasset::Status{};
        });
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    return UASSET_OK;
}

/** Validates export index and opens a property accessor. */
uasset_status open_accessor(const uasset_package* package, uint32_t export_index,
                            libuasset::LevelPropertyAccessor& accessor, uasset_error* error) {
    const libuasset::Package& source = package->package;
    if (export_index >= source.exports.entries().size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                            GWorldObjectsSection);
    }
    const libuasset::Status status = accessor.open();
    if (!status) {
        return set_error(error, status.error());
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_world_members(const uasset_package* package,
                                                  uint32_t export_index,
                                                  uasset_world_members** out_members,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_members == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GWorldObjectsSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GWorldClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.World",
                                    GWorldObjectsSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            const uasset_status open_status = open_accessor(package, export_index, accessor, error);
            if (open_status != UASSET_OK) {
                return open_status;
            }
            uasset_world_members decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            bool found = false;
            uasset_status status = decode_object_array_field(accessor, "StreamingLevels", found,
                                                             decoded.streaming_levels, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_streaming_levels = found ? 1U : 0U;
            decoded.info.streaming_level_count =
                static_cast<std::uint32_t>(decoded.streaming_levels.size());
            status = decode_object_array_field(accessor, "ExtraReferencedObjects", found,
                                               decoded.extra_referenced_objects, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_extra_referenced_objects = found ? 1U : 0U;
            decoded.info.extra_referenced_object_count =
                static_cast<std::uint32_t>(decoded.extra_referenced_objects.size());
            status = decode_object_array_field(accessor, "Layers", found, decoded.layers, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_layers = found ? 1U : 0U;
            decoded.info.layer_count = static_cast<std::uint32_t>(decoded.layers.size());
            std::unique_ptr<uasset_world_members> handle(
                new uasset_world_members(std::move(decoded)));
            *out_members = handle.release();
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected world members decode failure");
}

uasset_status uasset_world_members_get_info(const uasset_world_members* members,
                                            uasset_world_members_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (members == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWorldObjectsSection);
            }
            *out = members->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected world members info read failure");
}

uasset_status uasset_world_members_get_streaming_level(const uasset_world_members* members,
                                                       uint32_t index, int32_t* out_ref,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (members == nullptr || out_ref == nullptr ||
                index >= members->streaming_levels.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            *out_ref = members->streaming_levels[index];
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected StreamingLevels reference read failure");
}

uasset_status uasset_world_members_get_extra_referenced_object(const uasset_world_members* members,
                                                               uint32_t index, int32_t* out_ref,
                                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (members == nullptr || out_ref == nullptr ||
                index >= members->extra_referenced_objects.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            *out_ref = members->extra_referenced_objects[index];
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected ExtraReferencedObjects reference read failure");
}

uasset_status uasset_world_members_get_layer(const uasset_world_members* members, uint32_t index,
                                             int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (members == nullptr || out_ref == nullptr || index >= members->layers.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            *out_ref = members->layers[index];
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected Layers reference read failure");
}

void uasset_world_members_release(uasset_world_members* members) {
    delete members;
}

uasset_status uasset_package_discover_world_partition(
    const uasset_package* package, uint32_t level_export_index, uint8_t* out_has_world_settings,
    int32_t* out_world_settings_ref, uint8_t* out_is_local_world_settings,
    uint32_t* out_world_settings_export_index, uint8_t* out_has_world_partition,
    int32_t* out_world_partition_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_has_world_settings == nullptr ||
                out_world_settings_ref == nullptr || out_is_local_world_settings == nullptr ||
                out_world_settings_export_index == nullptr || out_has_world_partition == nullptr ||
                out_world_partition_ref == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GWorldObjectsSection);
            }
            libuasset::LevelPropertyAccessor level_accessor(package->package, level_export_index);
            uasset_status status =
                open_accessor(package, level_export_index, level_accessor, error);
            if (status != UASSET_OK) {
                return status;
            }
            bool found = false;
            std::int32_t settings_ref = 0;
            status = decode_object_ref_field(level_accessor, "WorldSettings", found, settings_ref,
                                             error);
            if (status != UASSET_OK) {
                return status;
            }
            uint8_t has_settings = found ? 1U : 0U;
            uint8_t is_local = 0U;
            uint32_t settings_export = 0U;
            uint8_t has_partition = 0U;
            std::int32_t partition_ref = 0;
            if (found) {
                const libuasset::Package& source = package->package;
                const libuasset::PackageIndexClassification classified =
                    libuasset::classify_package_index(
                        settings_ref, static_cast<std::int32_t>(source.exports.entries().size()),
                        static_cast<std::int32_t>(source.imports.entries().size()));
                if (!classified.valid) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "WorldSettings package index is out of range",
                                        GWorldObjectsSection);
                }
                if (classified.kind == libuasset::PackageIndexKind::local_export) {
                    is_local = 1U;
                    settings_export = static_cast<uint32_t>(classified.resolved_index);
                    libuasset::LevelPropertyAccessor settings_accessor(source, settings_export);
                    status = open_accessor(package, settings_export, settings_accessor, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    bool partition_found = false;
                    std::int32_t decoded_partition = 0;
                    status = decode_object_ref_field(settings_accessor, "WorldPartition",
                                                     partition_found, decoded_partition, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    has_partition = partition_found ? 1U : 0U;
                    partition_ref = decoded_partition;
                }
            }
            *out_has_world_settings = has_settings;
            *out_world_settings_ref = settings_ref;
            *out_is_local_world_settings = is_local;
            *out_world_settings_export_index = settings_export;
            *out_has_world_partition = has_partition;
            *out_world_partition_ref = partition_ref;
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected world partition discovery failure");
}

uasset_status uasset_package_decode_actor_fields(const uasset_package* package,
                                                 uint32_t export_index,
                                                 uasset_actor_fields** out_actor,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_actor == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            libuasset::LevelPropertyAccessor accessor(package->package, export_index);
            uasset_status status = open_accessor(package, export_index, accessor, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_actor_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            bool found = false;
            status = decode_object_ref_field(accessor, "RootComponent", found,
                                             decoded.info.root_component_ref, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_root_component = found ? 1U : 0U;
            status = decode_object_ref_field(accessor, "ParentComponent", found,
                                             decoded.info.parent_component_ref, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_parent_component = found ? 1U : 0U;
            libuasset::NameRef folder_path;
            status = decode_name_ref_field(accessor, "FolderPath", found, folder_path, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_folder_path = found ? 1U : 0U;
            if (found) {
                decoded.info.folder_path.index = folder_path.index;
                decoded.info.folder_path.number = folder_path.number;
            }
            status = decode_guid_field(package, accessor, "ActorGuid", found,
                                       decoded.info.actor_guid_words, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_actor_guid = found ? 1U : 0U;
            status = decode_guid_field(package, accessor, "ContentBundleGuid", found,
                                       decoded.info.content_bundle_guid_words, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_content_bundle_guid = found ? 1U : 0U;
            status = decode_name_array_field(accessor, "Tags", found, decoded.tags, error);
            if (status != UASSET_OK) {
                return status;
            }
            decoded.info.has_tags = found ? 1U : 0U;
            decoded.info.tag_count = static_cast<std::uint32_t>(decoded.tags.size());
            std::unique_ptr<uasset_actor_fields> handle(
                new uasset_actor_fields(std::move(decoded)));
            *out_actor = handle.release();
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected actor fields decode failure");
}

uasset_status uasset_actor_fields_get_info(const uasset_actor_fields* actor,
                                           uasset_actor_fields_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (actor == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWorldObjectsSection);
            }
            *out = actor->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected actor fields info read failure");
}

uasset_status uasset_actor_fields_get_tag(const uasset_actor_fields* actor, uint32_t index,
                                          uasset_name_ref* out_name, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (actor == nullptr || out_name == nullptr || index >= actor->tags.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            out_name->index = actor->tags[index].index;
            out_name->number = actor->tags[index].number;
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected actor tag read failure");
}

void uasset_actor_fields_release(uasset_actor_fields* actor) {
    delete actor;
}

uasset_status uasset_actor_is_main_package_actor(const uasset_package* package,
                                                 uint32_t export_index,
                                                 uint8_t is_external_package_actor,
                                                 uint8_t* out_is_main_package_actor,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_is_main_package_actor == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            libuasset::LevelPropertyAccessor accessor(package->package, export_index);
            const uasset_status open_status = open_accessor(package, export_index, accessor, error);
            if (open_status != UASSET_OK) {
                return open_status;
            }
            bool found = false;
            std::int32_t parent_ref = 0;
            const uasset_status status =
                decode_object_ref_field(accessor, "ParentComponent", found, parent_ref, error);
            if (status != UASSET_OK) {
                return status;
            }
            const bool has_explicit_parent = found && parent_ref != 0;
            *out_is_main_package_actor =
                (is_external_package_actor != 0U && !has_explicit_parent) ? 1U : 0U;
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected main package actor predicate failure");
}

uasset_status uasset_package_decode_actor_component_fields(const uasset_package* package,
                                                           uint32_t export_index,
                                                           uasset_actor_component_fields_info* out,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            libuasset::LevelPropertyAccessor accessor(package->package, export_index);
            uasset_status status = open_accessor(package, export_index, accessor, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_actor_component_fields_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            bool found = false;
            std::optional<libuasset::DecodedPropertyValue> value;
            libuasset::Status field_status = accessor.decode_field("CreationMethod", value, found);
            if (!field_status) {
                return set_error(error, field_status.error());
            }
            if (found) {
                result.has_creation_method = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                field_status = libuasset::value_root(*value, root);
                if (!field_status) {
                    return set_error(error, field_status.error());
                }
                libuasset::NameRef name;
                if (libuasset::value_name_ref(*root, name)) {
                    result.has_creation_method_name = 1U;
                    result.creation_method_name.index = name.index;
                    result.creation_method_name.number = name.number;
                } else {
                    std::int64_t numeric = 0;
                    field_status = libuasset::value_int(*value, numeric);
                    if (!field_status) {
                        return set_error(error, field_status.error());
                    }
                    result.has_creation_method_numeric = 1U;
                    result.creation_method_numeric = numeric;
                }
            }
            bool is_editor_only = false;
            status = decode_bool_field(accessor, "bIsEditorOnly", found, is_editor_only, error);
            if (status != UASSET_OK) {
                return status;
            }
            result.has_is_editor_only = found ? 1U : 0U;
            result.is_editor_only = is_editor_only ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        GWorldObjectsSection, "Unexpected actor component fields decode failure");
}
