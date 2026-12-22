#include <libuasset/libuasset_world_levels.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "level_property_access.h"
#include "package.h"
#include "package_tables.h"

struct lu_world_members {
    lu_world_members_info info{};
    std::vector<std::int32_t> streaming_levels;
    std::vector<std::int32_t> extra_referenced_objects;
};

struct lu_actor_fields {
    lu_actor_fields_info info{};
    std::vector<libuasset::NameRef> tags;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GWorldObjectsSection = "world-objects";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GIntVectorBytes = 12U;
constexpr std::uint32_t GGuidWordCount = 4U;
constexpr std::uint32_t GIntVectorComponentCount = 3U;

/** Owns a decoded property value for the duration of one field read. */
using PropertyValueOwner = std::unique_ptr<lu_property_value, void (*)(lu_property_value*)>;

/** Wraps a decoded value with the C release function. */
PropertyValueOwner own_value(lu_property_value* value) noexcept {
    return PropertyValueOwner(value, &lu_property_value_release);
}

/** Extracts an object reference from one named property when present. */
lu_status decode_object_ref_field(PropertyAccessor& accessor, const char* field, bool& found,
                                  std::int32_t& out, lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    const libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    const libuasset::Status ref_status = node_object_ref(info, out);
    if (!ref_status) {
        return set_error(error, ref_status.error());
    }
    return LU_OK;
}

/** Extracts a Name/Enum reference from one named property when present. */
lu_status decode_name_ref_field(PropertyAccessor& accessor, const char* field, bool& found,
                                libuasset::NameRef& out, lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    const libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (!node_name_ref(info, out)) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Expected Name/Enum property value", GWorldObjectsSection);
    }
    return LU_OK;
}

/** Extracts a numeric scalar from one named property when present. */
lu_status decode_number_field(PropertyAccessor& accessor, const char* field, bool& found,
                              double& out, lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    const libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    const libuasset::Status number_status = node_number(raw, info, out);
    if (!number_status) {
        return set_error(error, number_status.error());
    }
    return LU_OK;
}

/** Extracts a boolean scalar from one named property when present. */
lu_status decode_bool_field(PropertyAccessor& accessor, const char* field, bool& found, bool& out,
                            lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    const libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    const libuasset::Status bool_status = node_bool(raw, info, out);
    if (!bool_status) {
        return set_error(error, bool_status.error());
    }
    return LU_OK;
}

/** Decodes one 16-byte FGuid struct property value. */
lu_status decode_guid_field(const lu_package* package, PropertyAccessor& accessor,
                            const char* field, bool& found, std::uint32_t out_words[4],
                            lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_wire_view wire;
    std::memset(&wire, 0, sizeof(wire));
    if (lu_property_value_get_wire(raw, 0U, &wire, nullptr) != LU_OK ||
        wire.data == nullptr || wire.size != GGuidBytes) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "FGuid struct value is not sixteen wire bytes", GWorldObjectsSection);
    }
    libuasset::BinaryReader reader(
        std::span<const std::uint8_t>(wire.data, GGuidBytes), package->package.byte_swapped);
    libuasset::Guid guid;
    const libuasset::Status read = reader.read_guid(guid);
    if (!read) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE, "FGuid value is truncated",
                            GWorldObjectsSection);
    }
    out_words[0] = guid.a;
    out_words[1] = guid.b;
    out_words[2] = guid.c;
    out_words[3] = guid.d;
    return LU_OK;
}

/** Decodes one 12-byte FIntVector struct property value. */
lu_status decode_int_vector_field(const lu_package* package, PropertyAccessor& accessor,
                                  const char* field, bool& found, std::int32_t out_values[3],
                                  lu_error* error) {
    found = false;
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_wire_view wire;
    std::memset(&wire, 0, sizeof(wire));
    if (lu_property_value_get_wire(raw, 0U, &wire, nullptr) != LU_OK ||
        wire.data == nullptr || wire.size != GIntVectorBytes) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "FIntVector struct value is not twelve wire bytes",
                            GWorldObjectsSection);
    }
    libuasset::BinaryReader reader(
        std::span<const std::uint8_t>(wire.data, GIntVectorBytes), package->package.byte_swapped);
    for (std::uint32_t index = 0U; index < GIntVectorComponentCount; ++index) {
        if (!reader.read_i32(out_values[index])) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "FIntVector value is truncated", GWorldObjectsSection);
        }
    }
    return LU_OK;
}

/** Decodes an ArrayProperty of object references into package indices. */
lu_status decode_object_array_field(PropertyAccessor& accessor, const char* field, bool& found,
                                    std::vector<std::int32_t>& out, lu_error* error) {
    found = false;
    out.clear();
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (info.kind != LU_VALUE_ARRAY) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Expected ArrayProperty of object references", GWorldObjectsSection);
    }
    node_status = for_each_child(raw, info, [&](std::uint32_t,
                                                 const lu_value_node_info& child) {
        std::int32_t ref = 0;
        const libuasset::Status ref_status = node_object_ref(child, ref);
        if (!ref_status) {
            return ref_status;
        }
        out.push_back(ref);
        return libuasset::Status{};
    });
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    return LU_OK;
}

/** Decodes an ArrayProperty of Names into FName references. */
lu_status decode_name_array_field(PropertyAccessor& accessor, const char* field, bool& found,
                                  std::vector<libuasset::NameRef>& out, lu_error* error) {
    found = false;
    out.clear();
    lu_property_value* raw = nullptr;
    const lu_status status = accessor.decode(field, &raw, found, error);
    if (status != LU_OK || !found) {
        return status;
    }
    const PropertyValueOwner value = own_value(raw);
    lu_value_node_info info;
    libuasset::Status node_status = node_info(raw, 0U, info);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    if (info.kind != LU_VALUE_ARRAY) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Expected ArrayProperty of FName values", GWorldObjectsSection);
    }
    node_status = for_each_child(raw, info, [&](std::uint32_t,
                                                 const lu_value_node_info& child) {
        libuasset::NameRef name;
        if (!node_name_ref(child, name)) {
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
    return LU_OK;
}

/** Validates export index and opens a property accessor. */
lu_status open_accessor(const lu_package* package, uint32_t export_index,
                        PropertyAccessor& accessor, lu_error* error) {
    const libuasset::Package& source = package->package;
    if (export_index >= source.exports.entries().size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                            GWorldObjectsSection);
    }
    return accessor.open(package, error);
}

} // namespace

lu_status lu_package_decode_world_members(const lu_package* package, uint32_t export_index,
                                          lu_world_members** out_members, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_members == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GWorldObjectsSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GWorldClassPath) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.World",
                                    GWorldObjectsSection);
            }
            PropertyAccessor accessor(source, export_index);
            const lu_status open_status = accessor.open(package, error);
            if (open_status != LU_OK) {
                return open_status;
            }
            lu_world_members decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            bool found = false;
            lu_status status = decode_object_array_field(accessor, "StreamingLevels", found,
                                                         decoded.streaming_levels, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_streaming_levels = found ? 1U : 0U;
            decoded.info.streaming_level_count =
                static_cast<std::uint32_t>(decoded.streaming_levels.size());
            status = decode_object_array_field(accessor, "ExtraReferencedObjects", found,
                                               decoded.extra_referenced_objects, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_extra_referenced_objects = found ? 1U : 0U;
            decoded.info.extra_referenced_object_count =
                static_cast<std::uint32_t>(decoded.extra_referenced_objects.size());
            std::unique_ptr<lu_world_members> handle(new lu_world_members(std::move(decoded)));
            *out_members = handle.release();
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected world members decode failure");
}

lu_status lu_world_members_get_info(const lu_world_members* members,
                                    lu_world_members_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (members == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWorldObjectsSection);
            }
            *out = members->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected world members info read failure");
}

lu_status lu_world_members_get_streaming_level(const lu_world_members* members, uint32_t index,
                                               int32_t* out_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (members == nullptr || out_ref == nullptr ||
                index >= members->streaming_levels.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            *out_ref = members->streaming_levels[index];
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected StreamingLevels reference read failure");
}

lu_status lu_world_members_get_extra_referenced_object(const lu_world_members* members,
                                                       uint32_t index, int32_t* out_ref,
                                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (members == nullptr || out_ref == nullptr ||
                index >= members->extra_referenced_objects.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            *out_ref = members->extra_referenced_objects[index];
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected ExtraReferencedObjects reference read failure");
}

void lu_world_members_release(lu_world_members* members) {
    delete members;
}

lu_status lu_package_decode_level_reflected(const lu_package* package, uint32_t export_index,
                                            lu_level_reflected_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            PropertyAccessor accessor(package->package, export_index);
            lu_status status = open_accessor(package, export_index, accessor, error);
            if (status != LU_OK) {
                return status;
            }
            lu_level_reflected_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            bool found = false;
            status = decode_object_ref_field(accessor, "LevelScriptActor", found,
                                             result.level_script_actor_ref, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_level_script_actor = found ? 1U : 0U;
            status = decode_object_ref_field(accessor, "WorldSettings", found,
                                             result.world_settings_ref, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_world_settings = found ? 1U : 0U;
            status = decode_object_ref_field(accessor, "WorldDataLayers", found,
                                             result.world_data_layers_ref, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_world_data_layers = found ? 1U : 0U;
            status = decode_guid_field(package, accessor, "LevelBuildDataId", found,
                                       result.level_build_data_id_words, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_level_build_data_id = found ? 1U : 0U;
            status = decode_int_vector_field(package, accessor, "LightBuildLevelOffset", found,
                                             result.light_build_level_offset, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_light_build_level_offset = found ? 1U : 0U;
            status = decode_number_field(accessor, "LightmapTotalSize", found,
                                         result.lightmap_total_size, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_lightmap_total_size = found ? 1U : 0U;
            status = decode_number_field(accessor, "ShadowmapTotalSize", found,
                                         result.shadowmap_total_size, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_shadowmap_total_size = found ? 1U : 0U;
            *out = result;
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected level reflected fields decode failure");
}

lu_status lu_package_discover_world_partition(
    const lu_package* package, uint32_t level_export_index, uint8_t* out_has_world_settings,
    int32_t* out_world_settings_ref, uint8_t* out_is_local_world_settings,
    uint32_t* out_world_settings_export_index, uint8_t* out_has_world_partition,
    int32_t* out_world_partition_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_has_world_settings == nullptr ||
                out_world_settings_ref == nullptr || out_is_local_world_settings == nullptr ||
                out_world_settings_export_index == nullptr ||
                out_has_world_partition == nullptr || out_world_partition_ref == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GWorldObjectsSection);
            }
            PropertyAccessor level_accessor(package->package, level_export_index);
            lu_status status =
                open_accessor(package, level_export_index, level_accessor, error);
            if (status != LU_OK) {
                return status;
            }
            bool found = false;
            std::int32_t settings_ref = 0;
            status = decode_object_ref_field(level_accessor, "WorldSettings", found, settings_ref,
                                             error);
            if (status != LU_OK) {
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
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "WorldSettings package index is out of range",
                                        GWorldObjectsSection);
                }
                if (classified.kind == libuasset::PackageIndexKind::local_export) {
                    is_local = 1U;
                    settings_export = static_cast<uint32_t>(classified.resolved_index);
                    PropertyAccessor settings_accessor(source, settings_export);
                    status = open_accessor(package, settings_export, settings_accessor, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    bool partition_found = false;
                    std::int32_t decoded_partition = 0;
                    status = decode_object_ref_field(settings_accessor, "WorldPartition",
                                                     partition_found, decoded_partition, error);
                    if (status != LU_OK) {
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
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected world partition discovery failure");
}

lu_status lu_package_decode_actor_fields(const lu_package* package, uint32_t export_index,
                                         lu_actor_fields** out_actor, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_actor == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            PropertyAccessor accessor(package->package, export_index);
            lu_status status = open_accessor(package, export_index, accessor, error);
            if (status != LU_OK) {
                return status;
            }
            lu_actor_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            bool found = false;
            status = decode_object_ref_field(accessor, "RootComponent", found,
                                             decoded.info.root_component_ref, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_root_component = found ? 1U : 0U;
            status = decode_object_ref_field(accessor, "ParentComponent", found,
                                             decoded.info.parent_component_ref, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_parent_component = found ? 1U : 0U;
            libuasset::NameRef folder_path;
            status = decode_name_ref_field(accessor, "FolderPath", found, folder_path, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_folder_path = found ? 1U : 0U;
            if (found) {
                decoded.info.folder_path.index = folder_path.index;
                decoded.info.folder_path.number = folder_path.number;
            }
            status = decode_guid_field(package, accessor, "ActorGuid", found,
                                       decoded.info.actor_guid_words, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_actor_guid = found ? 1U : 0U;
            status = decode_guid_field(package, accessor, "ContentBundleGuid", found,
                                       decoded.info.content_bundle_guid_words, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_content_bundle_guid = found ? 1U : 0U;
            status = decode_name_array_field(accessor, "Tags", found, decoded.tags, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.has_tags = found ? 1U : 0U;
            decoded.info.tag_count = static_cast<std::uint32_t>(decoded.tags.size());
            std::unique_ptr<lu_actor_fields> handle(new lu_actor_fields(std::move(decoded)));
            *out_actor = handle.release();
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected actor fields decode failure");
}

lu_status lu_actor_fields_get_info(const lu_actor_fields* actor, lu_actor_fields_info* out,
                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (actor == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWorldObjectsSection);
            }
            *out = actor->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected actor fields info read failure");
}

lu_status lu_actor_fields_get_tag(const lu_actor_fields* actor, uint32_t index,
                                  lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (actor == nullptr || out_name == nullptr || index >= actor->tags.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWorldObjectsSection);
            }
            out_name->index = actor->tags[index].index;
            out_name->number = actor->tags[index].number;
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected actor tag read failure");
}

void lu_actor_fields_release(lu_actor_fields* actor) {
    delete actor;
}

lu_status lu_package_decode_actor_component_fields(
    const lu_package* package, uint32_t export_index, lu_actor_component_fields_info* out,
    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWorldObjectsSection);
            }
            PropertyAccessor accessor(package->package, export_index);
            lu_status status = open_accessor(package, export_index, accessor, error);
            if (status != LU_OK) {
                return status;
            }
            lu_actor_component_fields_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            bool found = false;
            lu_property_value* raw = nullptr;
            status = accessor.decode("CreationMethod", &raw, found, error);
            if (status != LU_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_value(raw);
                result.has_creation_method = 1U;
                lu_value_node_info info;
                libuasset::Status node_status = node_info(raw, 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                libuasset::NameRef name;
                if (node_name_ref(info, name)) {
                    result.has_creation_method_name = 1U;
                    result.creation_method_name.index = name.index;
                    result.creation_method_name.number = name.number;
                } else {
                    std::int64_t numeric = 0;
                    node_status = node_int(raw, info, numeric);
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    result.has_creation_method_numeric = 1U;
                    result.creation_method_numeric = numeric;
                }
            }
            bool is_editor_only = false;
            status = decode_bool_field(accessor, "bIsEditorOnly", found, is_editor_only, error);
            if (status != LU_OK) {
                return status;
            }
            result.has_is_editor_only = found ? 1U : 0U;
            result.is_editor_only = is_editor_only ? 1U : 0U;
            *out = result;
            return LU_OK;
        },
        GWorldObjectsSection, "Unexpected actor component fields decode failure");
}
