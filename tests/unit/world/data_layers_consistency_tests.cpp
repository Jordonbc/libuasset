// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/data_layers.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_CLASS,
    N_ENGINE,
    N_WORLD_DATA_LAYERS,
    N_DATA_LAYER_INSTANCE,
    N_ACTOR,
    N_RUNTIME_CELL,
    N_EXPORT_WDL,
    N_EXPORT_DLA,
    N_EXPORT_DLB,
    N_EXPORT_ACTOR,
    N_EXPORT_CELL,
    N_SET_PROPERTY,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_SOFT_OBJECT_PROPERTY,
    N_STRUCT_PROPERTY,
    N_BOOL_PROPERTY,
    N_DATA_LAYER_INSTANCES,
    N_DATA_LAYERS,
    N_DATA_LAYER_ASSETS,
    N_DATA_LAYER_INSTANCE_NAMES,
    N_DATA_LAYER_A,
    N_DATA_LAYER_B,
    N_LAYERS_FROM_CELL,
    N_DL_PACKAGE,
    N_DL_ASSET,
    N_LOCAL_PACKAGE,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Class",
                                     "/Script/Engine",
                                     "WorldDataLayers",
                                     "DataLayerInstance",
                                     "Actor",
                                     "WorldPartitionRuntimeCell",
                                     "WDL",
                                     "DLI_A",
                                     "DLI_B",
                                     "ActorExport",
                                     "CellExport",
                                     "SetProperty",
                                     "ObjectProperty",
                                     "ArrayProperty",
                                     "SoftObjectProperty",
                                     "StructProperty",
                                     "BoolProperty",
                                     "DataLayerInstances",
                                     "DataLayers",
                                     "DataLayerAssets",
                                     "DataLayerInstanceNames",
                                     "DataLayerA",
                                     "DataLayerB",
                                     "LayerFromCell",
                                     "/Game/Other",
                                     "AssetA",
                                     "/Game/Map"};

constexpr const char* GActorMetaDataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetaDataKey = "ActorMetaData";
constexpr const char* GActorClassPath = "/Script/Engine.Actor";
constexpr const char* GPackageName = "/Game/Map";
constexpr std::size_t GDescriptorTransformDoubles = 10U;
constexpr std::size_t GDescriptorBoundsPairBytes = 168U;
constexpr std::size_t GBool32Bytes = 4U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

/** Appends one little- or big-endian 32-bit word to a synthetic byte stream. */
void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

/** Appends one single byte to a synthetic byte stream. */
void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

/** Appends one FName reference as two endian-adjusted 32-bit words. */
void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
              std::uint32_t number = 0U) {
    put_word(out, index, swapped);
    put_word(out, number, swapped);
}

/** Appends one serialized type-tree node with its declared child count. */
void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

/** Appends the terminating None FName reference for one tagged stream. */
void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

/** Appends one synthetic SetProperty payload containing object references. */
void put_set_object_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                             const std::vector<std::int32_t>& elements, bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_SET_PROPERTY, 1U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    const std::uint32_t size =
        static_cast<std::uint32_t>(GBool32Bytes + GBool32Bytes + elements.size() * GBool32Bytes);
    put_word(out, size, swapped);
    out.push_back(0U);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(elements.size()), swapped);
    for (const std::int32_t element : elements) {
        put_word(out, static_cast<std::uint32_t>(element), swapped);
    }
}

/** Appends one synthetic ArrayProperty tag and its child element payload. */
void put_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                        std::uint32_t child_type, const std::vector<std::uint8_t>& value,
                        bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, child_type, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

/** Appends one synthetic StructProperty tag with its struct type and payload. */
void put_struct_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                         std::uint32_t struct_type, const std::vector<std::uint8_t>& value,
                         bool swapped) {
    put_name(out, field, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, 1U, swapped);
    put_name(out, struct_type, swapped);
    put_word(out, 1U, swapped);
    put_name(out, N_ENGINE, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

/** Terminates a synthetic tagged property stream with a None marker. */
std::vector<std::uint8_t> finalize_stream_swapped(std::vector<std::uint8_t>& stream, bool swapped) {
    put_none(stream, swapped);
    return stream;
}

/** Appends the lazy-property serialization marker expected after script data. */
void append_lazy_marker(std::vector<std::uint8_t>& stream) {
    for (std::uint32_t index = 0U; index < GBool32Bytes; ++index) {
        stream.push_back(0U);
    }
}

/** Adds one synthetic export with a leading property stream and trailing marker. */
std::uint32_t add_export(uasset_package* package, std::uint32_t class_import_index,
                         std::uint32_t object_name_index, std::vector<std::uint8_t> stream) {
    const std::size_t script_end = stream.size();
    append_lazy_marker(stream);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<std::int32_t>(class_import_index) - 1;
    entry.object_name.index = static_cast<std::int32_t>(object_name_index);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &entry, stream.data(), stream.size(), &export_index,
                                    nullptr) == UASSET_OK);
    return export_index;
}

/** Adds one Engine class import for a local class name index. */
std::uint32_t add_class_import(uasset_package* package, std::uint32_t class_name_index) {
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(class_name_index);
    imported.package_name.index = static_cast<std::int32_t>(N_ENGINE);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package, &imported, &import_index, nullptr) == UASSET_OK);
    return import_index;
}

/** Parses ASCII text into one internal FString value. */
bool set_fstring(libuasset::FString& out, const char* text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed) {
        return false;
    }
    out = *parsed;
    return true;
}

/** Installs Base64 ActorMetaData registry tags carrying a descriptor payload. */
void set_registry_metadata(uasset_package* package, const std::vector<std::uint8_t>& descriptor) {
    std::vector<std::uint8_t> raw;
    put_word(raw, 0U, false);
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    const std::string metadata = libuasset::encode_base64(raw);
    package->package.asset_registry.present = true;
    package->package.asset_registry.objects.resize(1U);
    libuasset::RegistryObjectEntry& entry = package->package.asset_registry.objects[0];
    entry.tags.resize(2U);
    CHECK(set_fstring(entry.tags[0].key, GActorMetaDataClassKey));
    CHECK(set_fstring(entry.tags[0].value, GActorClassPath));
    CHECK(set_fstring(entry.tags[1].key, GActorMetaDataKey));
    CHECK(set_fstring(entry.tags[1].value, metadata.c_str()));
}

/** Copies and releases one owned uasset_string into std::string. */
std::string take_text(uasset_string& text) {
    if (text.data == nullptr) {
        return std::string();
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

/** Builds one minimal synthetic actor descriptor payload with DataLayers entry. */
std::vector<std::uint8_t> build_descriptor(bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word(bytes, 0U, swapped); /* bIsDefaultActorDesc */
    put_name(bytes, 0U, swapped); /* BaseClass */
    put_name(bytes, 0U, swapped); /* NativeClass */
    for (std::uint32_t index = 0U; index < 16U; ++index) {
        bytes.push_back(0U);
    }
    for (std::size_t index = 0U; index < GDescriptorTransformDoubles * sizeof(double); ++index) {
        bytes.push_back(0U);
    }
    for (std::size_t index = 0U; index < GDescriptorBoundsPairBytes; ++index) {
        bytes.push_back(0U);
    }
    put_u8(bytes, 0U);            /* bIsSpatiallyLoaded delta */
    put_u8(bytes, 0U);            /* RuntimeGrid delta */
    put_u8(bytes, 0U);            /* bActorIsEditorOnly delta */
    put_u8(bytes, 0U);            /* bActorIsRuntimeOnly delta */
    put_word(bytes, 0U, swapped); /* discarded bLevelBoundsRelevant */
    put_word(bytes, 0U, swapped); /* References count */
    put_word(bytes, 0U, swapped); /* EditorOnlyReferences count */
    put_u8(bytes, 0U);            /* Tags delta */
    put_name(bytes, 0U, swapped); /* ActorPackage */
    put_name(bytes, 0U, swapped); /* ActorPath */
    put_u8(bytes, 1U);            /* DataLayers delta present */
    put_word(bytes, 1U, swapped);
    put_name(bytes, N_DATA_LAYER_A, swapped);
    put_u8(bytes, 0U);            /* bIsUsingDataLayerAsset delta */
    put_u8(bytes, 0U);            /* bActorIsHLODRelevant delta */
    put_u8(bytes, 0U);            /* HLODLayer delta */
    put_name(bytes, 0U, swapped); /* FolderPath */
    for (std::uint32_t index = 0U; index < 16U; ++index) {
        bytes.push_back(0U); /* ParentActor GUID */
    }
    for (std::uint32_t index = 0U; index < 12U; ++index) {
        bytes.push_back(0U); /* absolute transform flags */
    }
    for (std::uint32_t index = 0U; index < 16U; ++index) {
        bytes.push_back(0U); /* FolderGuid */
    }
    return bytes;
}

/** Builds a fully present descriptor gate version set for synthetic decoding. */
uasset_world_partition_versions descriptor_versions() {
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    versions.has_fortnite_main = 1U;
    versions.has_fortnite_season = 1U;
    versions.has_ue5_release = 1U;
    versions.has_ue5_main = 1U;
    versions.fortnite_main = 273;
    versions.fortnite_season = 11;
    versions.ue5_release = 55;
    versions.ue5_main = 20;
    return versions;
}

/** Owning synthetic package plus its temporary import indices. */
struct PackageFixture {
    /** Package handle under test. */
    PackageOwner package{nullptr, uasset_package_release};
    /** Import index for WorldDataLayers class references. */
    std::uint32_t wdl_class_import = 0U;
    /** Import index for DataLayerInstance class references. */
    std::uint32_t dli_class_import = 0U;
    /** Import index for Actor class references. */
    std::uint32_t actor_class_import = 0U;
    /** Import index for WorldPartitionRuntimeCell class references. */
    std::uint32_t cell_class_import = 0U;
};

/**
 * Builds one synthetic package containing the four data-layer membership sources.
 *
 * @param swapped Encode the synthetic streams in big-endian order.
 * @param invalid_wdl_ref Append an out-of-range reference to DataLayerInstances.
 * @param wdl_elements Optional explicit DataLayerInstances reference list.
 * @param local_actor_soft_path Use the current package name for actor DataLayerAssets.
 * @return Owning fixture; package is null when creation fails.
 */
PackageFixture make_consistency_package(bool swapped, bool invalid_wdl_ref,
                                        const std::vector<std::int32_t>* wdl_elements = nullptr,
                                        bool local_actor_soft_path = false) {
    PackageFixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (fixture.package == nullptr) {
        return fixture;
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.package.get(), GNames[index], &added, nullptr) ==
              UASSET_OK);
    }
    fixture.package->package.summary.versions.ue4 = 522;
    fixture.package->package.summary.versions.ue5 = 1018;
    fixture.package->package.byte_swapped = swapped;
    fixture.package->package.summary.byte_swapped = swapped;
    CHECK(set_fstring(fixture.package->package.summary.package_name, GPackageName));
    fixture.wdl_class_import = add_class_import(fixture.package.get(), N_WORLD_DATA_LAYERS);
    fixture.dli_class_import = add_class_import(fixture.package.get(), N_DATA_LAYER_INSTANCE);
    fixture.actor_class_import = add_class_import(fixture.package.get(), N_ACTOR);
    fixture.cell_class_import = add_class_import(fixture.package.get(), N_RUNTIME_CELL);

    std::vector<std::uint8_t> wdl;
    put_u8(wdl, 0U);
    std::vector<std::int32_t> elements =
        wdl_elements != nullptr ? *wdl_elements : std::vector<std::int32_t>{2, 3};
    if (invalid_wdl_ref) {
        elements.push_back(99);
    }
    put_set_object_property(wdl, N_DATA_LAYER_INSTANCES, elements, swapped);
    std::vector<std::uint8_t> wdl_stream = finalize_stream_swapped(wdl, swapped);
    add_export(fixture.package.get(), fixture.wdl_class_import, N_EXPORT_WDL, wdl_stream);

    std::vector<std::uint8_t> empty;
    put_u8(empty, 0U);
    std::vector<std::uint8_t> dli_a_stream = finalize_stream_swapped(empty, swapped);
    add_export(fixture.package.get(), fixture.dli_class_import, N_EXPORT_DLA, dli_a_stream);
    std::vector<std::uint8_t> dli_b;
    put_u8(dli_b, 0U);
    std::vector<std::uint8_t> dli_b_stream = finalize_stream_swapped(dli_b, swapped);
    add_export(fixture.package.get(), fixture.dli_class_import, N_EXPORT_DLB, dli_b_stream);

    std::vector<std::uint8_t> actor;
    put_u8(actor, 0U);
    std::vector<std::uint8_t> soft_path;
    put_word(soft_path, 1U, swapped);
    put_name(soft_path, local_actor_soft_path ? N_LOCAL_PACKAGE : N_DL_PACKAGE, swapped);
    put_name(soft_path, N_DL_ASSET, swapped);
    put_word(soft_path, 0U, swapped);
    put_array_property(actor, N_DATA_LAYER_ASSETS, N_SOFT_OBJECT_PROPERTY, soft_path, swapped);
    std::vector<std::uint8_t> actor_stream = finalize_stream_swapped(actor, swapped);
    add_export(fixture.package.get(), fixture.actor_class_import, N_EXPORT_ACTOR, actor_stream);

    std::vector<std::uint8_t> cell;
    put_u8(cell, 0U);
    std::vector<std::uint8_t> names_value;
    put_word(names_value, 1U, swapped);
    put_word(names_value, 2U, swapped);
    put_name(names_value, N_LAYERS_FROM_CELL, swapped);
    put_name(names_value, N_DATA_LAYER_A, swapped);
    put_struct_property(cell, N_DATA_LAYERS, N_DATA_LAYER_INSTANCE_NAMES, names_value, swapped);
    std::vector<std::uint8_t> cell_stream = finalize_stream_swapped(cell, swapped);
    add_export(fixture.package.get(), fixture.cell_class_import, N_EXPORT_CELL, cell_stream);

    set_registry_metadata(fixture.package.get(), build_descriptor(swapped));
    return fixture;
}

/** Exercises successful cross-export collection and report accessors. */
void test_consistency_collection(bool swapped) {
    PackageFixture fixture = make_consistency_package(swapped, false);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    const uasset_world_partition_versions versions = descriptor_versions();
    uasset_world_data_layers_consistency_report* report = nullptr;
    CHECK(uasset_package_validate_data_layer_membership_consistency(
              fixture.package.get(), &versions, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_world_data_layers_consistency_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_world_data_layers_consistency_report_get_info(report, &info, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.export_count == 5U &&
          info.world_data_layers_export_count == 1U &&
          info.data_layer_instance_export_count == 2U && info.actor_export_count == 1U &&
          info.runtime_cell_export_count == 1U && info.actor_registry_match_count == 1U &&
          info.descriptor_decoded_count == 1U && info.descriptor_skipped_count == 0U &&
          info.entry_count == 6U && info.world_data_layers_instance_entry_count == 2U &&
          info.actor_data_layer_asset_entry_count == 1U &&
          info.actor_descriptor_entry_count == 1U && info.runtime_cell_entry_count == 2U &&
          info.unresolved_entry_count == 4U && info.external_unresolved_entry_count == 1U &&
          info.has_world_data_layers_export == 1U && info.has_data_layer_instance_export == 1U &&
          info.has_actor_data_layer_assets == 1U && info.has_actor_descriptor_entries == 1U &&
          info.has_runtime_cell_entries == 1U && info.correlation_rules_specified == 0U);
    CHECK(uasset_world_data_layers_consistency_report_entry_count(report) == 6U);
    CHECK(uasset_world_data_layers_consistency_report_entry_count(nullptr) == 0U);

    uasset_data_layer_membership_entry_info entry;
    std::memset(&entry, 0, sizeof(entry));
    uasset_string text{nullptr, 0U};
    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 0U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.struct_size == sizeof(entry) &&
          entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE &&
          entry.source_export_index == 0U && entry.source_ordinal == 0U &&
          entry.stored_package_index == 2 && entry.reference_kind == UASSET_REFERENCE_EXPORT &&
          entry.resolved_export_index == 1U &&
          entry.local_class_matches_data_layer_instance == 1U &&
          entry.text_is_local_export_name == 1U && entry.unresolved_flags == 0U &&
          text.data != nullptr && std::string(text.data, text.length) == "DLI_A");
    uasset_string_release(&text);

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 2U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET &&
          entry.source_export_index == 3U && entry.has_soft_path_names == 1U &&
          entry.soft_package_name.index == static_cast<int32_t>(N_DL_PACKAGE) &&
          entry.soft_asset_name.index == static_cast<int32_t>(N_DL_ASSET) &&
          (entry.unresolved_flags &
           UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED) != 0U &&
          (entry.unresolved_flags & UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE) !=
              0U &&
          text.data != nullptr && text.length != 0U);
    uasset_string_release(&text);

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 3U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL &&
          entry.source_export_index == 4U && entry.source_ordinal == 0U &&
          entry.stored_name.index == static_cast<int32_t>(N_LAYERS_FROM_CELL) &&
          entry.unresolved_flags ==
              UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED &&
          text.data != nullptr && std::string(text.data, text.length) == "LayerFromCell");
    uasset_string_release(&text);

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 5U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR &&
          entry.source_export_index == 0xFFFFFFFFU && entry.source_object_index == 0U &&
          entry.stored_name.index == static_cast<int32_t>(N_DATA_LAYER_A) &&
          entry.unresolved_flags ==
              UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED &&
          text.data != nullptr && std::string(text.data, text.length) == "DataLayerA");
    uasset_string_release(&text);

    CHECK(uasset_world_data_layers_consistency_report_get_entry(
              report, 6U, &entry, &text, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_data_layers_consistency_report_release(report);

    uasset_world_data_layers_consistency_report* skipped_report = nullptr;
    CHECK(uasset_package_validate_data_layer_membership_consistency(
              fixture.package.get(), nullptr, &skipped_report, nullptr) == UASSET_OK);
    CHECK(skipped_report != nullptr);
    if (skipped_report != nullptr) {
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_world_data_layers_consistency_report_get_info(skipped_report, &info,
                                                                   nullptr) == UASSET_OK);
        CHECK(info.descriptor_decoded_count == 0U && info.descriptor_skipped_count == 1U &&
              info.actor_descriptor_entry_count == 0U && info.entry_count == 5U);
        uasset_world_data_layers_consistency_report_release(skipped_report);
    }
}

/** Exercises malformed-reference and invalid-argument error handling. */
void test_consistency_errors(bool swapped) {
    PackageFixture fixture = make_consistency_package(swapped, true);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_world_partition_versions versions = descriptor_versions();
        versions.struct_size = 2U;
        uasset_world_data_layers_consistency_report* report = nullptr;
        CHECK(uasset_package_validate_data_layer_membership_consistency(
                  fixture.package.get(), &versions, &report, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(report == nullptr);
        CHECK(uasset_package_validate_data_layer_membership_consistency(
                  fixture.package.get(), &versions, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_validate_data_layer_membership_consistency(
                  nullptr, &versions, &report, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        report = reinterpret_cast<uasset_world_data_layers_consistency_report*>(
            static_cast<std::uintptr_t>(1U));
        const uasset_world_data_layers_consistency_report* sentinel = report;
        CHECK(uasset_package_validate_data_layer_membership_consistency(
                  fixture.package.get(), nullptr, &report, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(report == sentinel);
    }
    CHECK(uasset_world_data_layers_consistency_report_get_info(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_data_layers_consistency_report_release(nullptr);
}

/** Exercises imported/null WorldDataLayers references and local actor soft paths. */
void test_reference_classification(bool swapped) {
    const std::vector<std::int32_t> wdl_elements = {-1, 0, 2};
    PackageFixture fixture = make_consistency_package(swapped, false, &wdl_elements, true);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    const uasset_world_partition_versions versions = descriptor_versions();
    uasset_world_data_layers_consistency_report* report = nullptr;
    CHECK(uasset_package_validate_data_layer_membership_consistency(
              fixture.package.get(), &versions, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    uasset_world_data_layers_consistency_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_world_data_layers_consistency_report_get_info(report, &info, nullptr) ==
          UASSET_OK);
    CHECK(info.entry_count == 7U && info.world_data_layers_instance_entry_count == 3U &&
          info.actor_data_layer_asset_entry_count == 1U &&
          info.actor_descriptor_entry_count == 1U && info.runtime_cell_entry_count == 2U &&
          info.unresolved_entry_count == 5U && info.external_unresolved_entry_count == 1U);

    uasset_data_layer_membership_entry_info entry;
    std::memset(&entry, 0, sizeof(entry));
    uasset_string text{nullptr, 0U};
    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 0U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE &&
          entry.source_ordinal == 0U && entry.stored_package_index == -1 &&
          entry.reference_kind == UASSET_REFERENCE_IMPORT &&
          entry.resolved_export_index == 0xFFFFFFFFU && entry.has_text == 0U &&
          entry.local_class_matches_data_layer_instance == 0U &&
          entry.unresolved_flags == UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE);
    CHECK(take_text(text).empty());

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 1U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_ordinal == 1U && entry.stored_package_index == 0 &&
          entry.reference_kind == UASSET_REFERENCE_NULL &&
          entry.resolved_export_index == 0xFFFFFFFFU && entry.has_text == 0U &&
          entry.local_class_matches_data_layer_instance == 0U && entry.unresolved_flags == 0U);
    CHECK(take_text(text).empty());

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 2U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_ordinal == 2U && entry.stored_package_index == 2 &&
          entry.reference_kind == UASSET_REFERENCE_EXPORT && entry.resolved_export_index == 1U &&
          entry.local_class_matches_data_layer_instance == 1U &&
          entry.text_is_local_export_name == 1U && entry.unresolved_flags == 0U);
    CHECK(take_text(text) == "DLI_A");

    CHECK(uasset_world_data_layers_consistency_report_get_entry(report, 3U, &entry, &text,
                                                                nullptr) == UASSET_OK);
    CHECK(entry.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET &&
          entry.source_export_index == 3U && entry.source_ordinal == 0U &&
          entry.has_soft_path_names == 1U &&
          entry.soft_package_name.index == static_cast<std::int32_t>(N_LOCAL_PACKAGE) &&
          entry.soft_asset_name.index == static_cast<std::int32_t>(N_DL_ASSET) &&
          entry.has_text == 1U &&
          entry.unresolved_flags ==
              UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED);
    CHECK(take_text(text) == "/Game/Map.AssetA");
    uasset_world_data_layers_consistency_report_release(report);
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_consistency_collection(is_swapped);
        test_consistency_errors(is_swapped);
        test_reference_classification(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
