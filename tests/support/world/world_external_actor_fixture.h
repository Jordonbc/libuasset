// SPDX-License-Identifier: MPL-2.0

#pragma once

// Synthetic fixtures for standalone external actor/object package inspection.
// Packages, tagged fields, registry tags and descriptors are programmatically
// created; no real assets are read.

#include <libuasset/advanced/world/world_external_actor.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
#include "core/versioning.h"
#include "support/world/world_scene_fixture.h"

namespace world_external_actor_fixture {

using Bytes = std::vector<std::uint8_t>;
using PackageBuilder = world_scene_fixture::PackageBuilder;

/** Ensures one name exists in builder and returns its name table index. */
inline std::uint32_t ensure_name(PackageBuilder& builder, const std::string& text) {
    for (std::size_t index = 0U; index < builder.names.size(); ++index) {
        if (builder.names[index] == text) {
            return static_cast<std::uint32_t>(index);
        }
    }
    return builder.add_name(text.c_str());
}

/** Appends one 16-byte swapped-aware FGuid value. */
inline void put_guid_words(Bytes& out, const std::uint32_t words[4], bool swapped) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        world_scene_fixture::put32(out, words[index], swapped);
    }
}

/** Appends one length-prefixed UTF-8 byte string. */
inline void put_utf8_string(Bytes& out, const std::string& text, bool swapped) {
    world_scene_fixture::put32(out, static_cast<std::uint32_t>(text.size()), swapped);
    out.insert(out.end(), text.begin(), text.end());
}

/** Builds a minimal modern tagged actor property frame for reflected fields. */
struct ActorFieldsSpec {
    bool include_root = false;
    std::int32_t root_ref = 0;
    bool include_parent = false;
    std::int32_t parent_ref = 0;
    bool include_folder = false;
    std::uint32_t folder_name = 0U;
    bool include_actor_guid = false;
    std::uint32_t actor_guid[4] = {0U, 0U, 0U, 0U};
    bool include_content_guid = false;
    std::uint32_t content_guid[4] = {0U, 0U, 0U, 0U};
    bool include_tags = false;
    std::vector<std::uint32_t> tags;
};

/** Builds exact modern tagged property bytes including the None terminator. */
inline Bytes make_actor_tags(PackageBuilder& builder, const ActorFieldsSpec& spec) {
    const std::uint32_t object_property = ensure_name(builder, "ObjectProperty");
    const std::uint32_t struct_property = ensure_name(builder, "StructProperty");
    const std::uint32_t name_property = ensure_name(builder, "NameProperty");
    const std::uint32_t array_property = ensure_name(builder, "ArrayProperty");
    const std::uint32_t guid_type = ensure_name(builder, "Guid");
    const std::uint32_t root_component = ensure_name(builder, "RootComponent");
    const std::uint32_t parent_component = ensure_name(builder, "ParentComponent");
    const std::uint32_t folder_path = ensure_name(builder, "FolderPath");
    const std::uint32_t actor_guid_name = ensure_name(builder, "ActorGuid");
    const std::uint32_t content_guid_name = ensure_name(builder, "ContentBundleGuid");
    const std::uint32_t tags_name = ensure_name(builder, "Tags");
    Bytes tags;
    if (spec.include_root) {
        world_scene_fixture::put_object_tag(tags, root_component, object_property, spec.root_ref,
                                            builder.swapped);
    }
    if (spec.include_parent) {
        world_scene_fixture::put_object_tag(tags, parent_component, object_property,
                                            spec.parent_ref, builder.swapped);
    }
    if (spec.include_folder) {
        world_scene_fixture::put_name_tag(tags, folder_path, name_property, spec.folder_name, 0U,
                                          builder.swapped);
    }
    if (spec.include_actor_guid) {
        Bytes value;
        put_guid_words(value, spec.actor_guid, builder.swapped);
        world_scene_fixture::put_struct_tag(tags, actor_guid_name, struct_property, guid_type,
                                            value, builder.swapped,
                                            world_scene_fixture::GTagFlagBinaryOrNative,
                                            world_scene_fixture::GCorePackageNameIndex);
    }
    if (spec.include_content_guid) {
        Bytes value;
        put_guid_words(value, spec.content_guid, builder.swapped);
        world_scene_fixture::put_struct_tag(tags, content_guid_name, struct_property, guid_type,
                                            value, builder.swapped,
                                            world_scene_fixture::GTagFlagBinaryOrNative,
                                            world_scene_fixture::GCorePackageNameIndex);
    }
    if (spec.include_tags) {
        Bytes array;
        world_scene_fixture::put32(array, static_cast<std::uint32_t>(spec.tags.size()),
                                   builder.swapped);
        for (const std::uint32_t tag_name : spec.tags) {
            world_scene_fixture::put_name(array, tag_name, builder.swapped);
        }
        world_scene_fixture::put_array_tag(tags, tags_name, array_property, name_property, array,
                                           builder.swapped);
    }
    world_scene_fixture::put_none_tag(tags, builder.swapped);
    return tags;
}

/** Appends one actor export using its class reference and tagged fields. */
inline std::uint32_t add_actor_export(PackageBuilder& builder, std::int32_t actor_class_ref,
                                      const char* export_name, const ActorFieldsSpec& spec) {
    const Bytes tags = make_actor_tags(builder, spec);
    return builder.add_tagged_export(actor_class_ref, export_name, 0, tags, {});
}

/** Appends one non-actor object export with an empty tagged frame. */
inline std::uint32_t add_plain_export(PackageBuilder& builder, std::int32_t class_ref,
                                      const char* export_name) {
    Bytes tags;
    world_scene_fixture::put_none_tag(tags, builder.swapped);
    return builder.add_tagged_export(class_ref, export_name, 0, tags, {});
}

/** Appends one BlueprintGeneratedClass export whose super relation is super_ref. */
inline std::uint32_t add_blueprint_class_export(PackageBuilder& builder, const char* export_name,
                                                std::int32_t super_ref) {
    const std::int32_t metaclass =
        builder.add_class_import("/Script/Engine", "BlueprintGeneratedClass");
    if (metaclass == 0) {
        return UINT32_MAX;
    }
    const std::uint32_t name_index = ensure_name(builder, export_name);
    if (name_index == UINT32_MAX) {
        return UINT32_MAX;
    }
    return builder.add_export(metaclass, name_index, 0, {}, 0, super_ref);
}

/** Creates one synthetic external actor package and Actor import. */
struct ActorPackageFixture {
    PackageBuilder builder{false};
    std::int32_t actor_class_ref = 0;

    explicit ActorPackageFixture(bool swapped) : builder(swapped) {}
    ActorPackageFixture(const ActorPackageFixture&) = delete;
    ActorPackageFixture& operator=(const ActorPackageFixture&) = delete;
    ActorPackageFixture(ActorPackageFixture&&) = default;
    ActorPackageFixture& operator=(ActorPackageFixture&&) = default;

    bool initialize(const char* package_name) {
        if (!builder.valid() ||
            !world_scene_fixture::set_package_name(builder.package.get(), package_name)) {
            return false;
        }
        actor_class_ref = builder.add_engine_class_import("Actor");
        return actor_class_ref != 0;
    }
};

/** Appends one descriptor field payload matching modern version gates. */
struct DescriptorSpec {
    std::uint32_t base_class_package = 0U;
    std::uint32_t base_class_asset = 0U;
    std::uint32_t native_class_package = 0U;
    std::uint32_t native_class_asset = 0U;
    std::uint32_t guid[4] = {0U, 0U, 0U, 0U};
    bool include_label = true;
    std::uint32_t label_name = 0U;
    std::uint32_t content_bundle_guid[4] = {0U, 0U, 0U, 0U};
    std::uint32_t hlod_package = 0U;
    std::uint32_t hlod_asset = 0U;
    std::uint32_t folder_path = 0U;
    std::string tail = "TAIL";
};

/** Appends one relative bounds record. */
inline void put_relative_bounds(Bytes& out, double base, bool valid, bool swapped) {
    for (std::size_t index = 0U; index < 3U; ++index) {
        world_scene_fixture::put_f64(out, base + static_cast<double>(index), swapped);
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        world_scene_fixture::put_f64(out, base + 10.0 + static_cast<double>(index), swapped);
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        world_scene_fixture::put_f64(out, base + 20.0 + static_cast<double>(index), swapped);
    }
    world_scene_fixture::put32(out, valid ? 1U : 0U, swapped);
}

/**
 * Builds a modern descriptor payload exercising class, GUID, label, folder,
 * content-bundle GUID and opaque tail with FortniteSeason gate 6 (property map
 * inactive) and UE5Main gate 88.
 */
inline Bytes make_descriptor_payload(PackageBuilder& builder, const DescriptorSpec& spec) {
    const bool swapped = builder.swapped;
    Bytes data;
    world_scene_fixture::put32(data, 0U, swapped); // bIsDefaultActorDesc false.
    world_scene_fixture::put_name(data, spec.base_class_package, swapped);
    world_scene_fixture::put_name(data, spec.base_class_asset, swapped);
    world_scene_fixture::put_name(data, spec.native_class_package, swapped);
    world_scene_fixture::put_name(data, spec.native_class_asset, swapped);
    put_guid_words(data, spec.guid, swapped);
    put_relative_bounds(data, 100.0, true, swapped);
    put_relative_bounds(data, 200.0, false, swapped);
    data.push_back(1U); // bIsSpatiallyLoaded delta.
    world_scene_fixture::put32(data, 1U, swapped);
    data.push_back(1U); // RuntimeGrid delta.
    world_scene_fixture::put_name(data, ensure_name(builder, "RuntimeGrid"), swapped);
    data.push_back(1U); // bActorIsEditorOnly delta.
    world_scene_fixture::put32(data, 1U, swapped);
    data.push_back(1U); // bActorIsRuntimeOnly delta.
    world_scene_fixture::put32(data, 0U, swapped);
    world_scene_fixture::put32(data, 0U, swapped); // References count.
    world_scene_fixture::put32(data, 0U, swapped); // EditorOnlyReferences count.
    data.push_back(0U);                            // Tags delta absent.
    data.push_back(0U);                            // DataLayers delta absent.
    data.push_back(1U);                            // bIsUsingDataLayerAsset delta.
    world_scene_fixture::put32(data, 0U, swapped);
    if (spec.include_label) {
        data.push_back(1U);
        world_scene_fixture::put_name(data, spec.label_name, swapped);
    } else {
        data.push_back(0U);
    }
    data.push_back(1U); // bActorIsHLODRelevant delta.
    world_scene_fixture::put32(data, 0U, swapped);
    data.push_back(1U); // HLODLayer soft path delta.
    world_scene_fixture::put_name(data, spec.hlod_package, swapped);
    world_scene_fixture::put_name(data, spec.hlod_asset, swapped);
    put_utf8_string(data, "hlod", swapped);
    world_scene_fixture::put_name(data, spec.folder_path, swapped); // FolderPath.
    put_guid_words(data, std::array<std::uint32_t, 4>{0U, 1U, 2U, 3U}.data(), swapped);
    world_scene_fixture::put32(data, 1U, swapped); // AbsoluteLocation.
    world_scene_fixture::put32(data, 0U, swapped); // AbsoluteRotation.
    world_scene_fixture::put32(data, 1U, swapped); // AbsoluteScale.
    put_guid_words(data, std::array<std::uint32_t, 4>{1U, 2U, 3U, 4U}.data(), swapped);
    data.push_back(1U);
    put_guid_words(data, spec.content_bundle_guid, swapped);
    data.push_back(1U); // MainWorldOnly delta.
    world_scene_fixture::put32(data, 1U, swapped);
    data.push_back(1U); // SceneOutliner delta.
    world_scene_fixture::put32(data, 0U, swapped);
    data.push_back(0U);                            // ExternalDataLayerAsset delta absent.
    world_scene_fixture::put32(data, 0U, swapped); // Component count.
    data.insert(data.end(), spec.tail.begin(), spec.tail.end());
    return data;
}

/** Builds complete descriptor gate versions used by decoded tests. */
inline uasset_world_partition_versions descriptor_versions() {
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    versions.has_fortnite_main = 1U;
    versions.fortnite_main = 273;
    versions.has_fortnite_season = 1U;
    versions.fortnite_season = 6;
    versions.has_ue5_release = 1U;
    versions.ue5_release = 55;
    versions.has_ue5_main = 1U;
    versions.ue5_main = 88;
    return versions;
}

/** Encodes one ActorMetaData Base64 wrapper with little-endian version entries. */
inline std::string encode_metadata(const std::vector<libuasset::Guid>& keys,
                                   const std::vector<std::int32_t>& versions,
                                   const Bytes& descriptor) {
    Bytes raw;
    auto append_u32 = [&raw](std::uint32_t value) {
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            raw.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
        }
    };
    append_u32(static_cast<std::uint32_t>(keys.size()));
    for (std::size_t index = 0U; index < keys.size(); ++index) {
        append_u32(keys[index].a);
        append_u32(keys[index].b);
        append_u32(keys[index].c);
        append_u32(keys[index].d);
        append_u32(static_cast<std::uint32_t>(versions[index]));
    }
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    return libuasset::encode_base64(raw);
}

/** One synthetic exact registry tag key/value pair. */
struct RegistryTagSpec {
    const char* key;
    const char* value;
};

/** Appends one synthetic package-local asset-registry object. */
inline bool add_registry_object(PackageBuilder& builder, const std::vector<RegistryTagSpec>& tags) {
    if (builder.package == nullptr) {
        return false;
    }
    libuasset::RegistryObjectEntry entry;
    entry.tags.resize(tags.size());
    for (std::size_t index = 0U; index < tags.size(); ++index) {
        libuasset::ValueResult<libuasset::FString> key =
            libuasset::FString::from_ascii(tags[index].key);
        libuasset::ValueResult<libuasset::FString> value =
            libuasset::FString::from_ascii(tags[index].value);
        if (!key || !value) {
            return false;
        }
        entry.tags[index].key = std::move(*key);
        entry.tags[index].value = std::move(*value);
    }
    builder.package->package.asset_registry.present = true;
    builder.package->package.asset_registry.objects.push_back(std::move(entry));
    return true;
}

} // namespace world_external_actor_fixture
