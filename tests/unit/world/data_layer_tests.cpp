// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/world/data_layers.h>
#include <libuasset/advanced/world/level_fields.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
#include "core/versioning.h"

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
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ENGINE,
    N_WORLD_DATA_LAYERS,
    N_DATA_LAYER_INSTANCE,
    N_DATA_LAYER_A,
    N_DATA_LAYER_B,
    N_USE_EXTERNAL,
    N_ALLOW_RUNTIME,
    N_DATA_LAYER_INSTANCES,
    N_ROOT_EXTERNAL,
    N_BOOL_PROPERTY,
    N_SET_PROPERTY,
    N_OBJECT_PROPERTY,
    N_NAME_PROPERTY,
    N_BYTE_PROPERTY,
    N_INITIAL_RUNTIME_STATE,
    N_OVERRIDE_CVAR_NAME,
    N_ELOADED,
    N_MYCVAR,
    N_EXPORT,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "/Script/Engine",
                                     "WorldDataLayers",
                                     "DataLayerInstance",
                                     "DataLayerA",
                                     "DataLayerB",
                                     "bUseExternalPackageDataLayerInstances",
                                     "bAllowRuntimeDataLayerEditing",
                                     "DataLayerInstances",
                                     "RootExternalDataLayerInstance",
                                     "BoolProperty",
                                     "SetProperty",
                                     "ObjectProperty",
                                     "NameProperty",
                                     "ByteProperty",
                                     "InitialRuntimeState",
                                     "InitialRuntimeStateOverrideCVarName",
                                     "ELoaded",
                                     "MyCVar",
                                     "WorldLayersExport"};

enum : std::uint8_t { GFlagBoolTrue = 0x10U };

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
              bool swapped) {
    put_word(out, index, swapped);
    put_word(out, number, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, 0U, swapped);
    put_word(out, children, swapped);
}

void tag_bool(std::vector<std::uint8_t>& out, std::uint32_t field, bool value, bool swapped) {
    put_name(out, field, 0U, swapped);
    put_type_node(out, N_BOOL_PROPERTY, 0U, swapped);
    put_word(out, 0U, swapped);
    out.push_back(value ? static_cast<std::uint8_t>(GFlagBoolTrue) : std::uint8_t{0U});
}

void tag_name_property(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t value,
                       bool swapped) {
    put_name(out, field, 0U, swapped);
    put_type_node(out, N_NAME_PROPERTY, 0U, swapped);
    put_word(out, 8U, swapped);
    out.push_back(0U);
    put_name(out, value, 0U, swapped);
}

void tag_byte_property(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint8_t value,
                       bool swapped) {
    put_name(out, field, 0U, swapped);
    put_type_node(out, N_BYTE_PROPERTY, 0U, swapped);
    put_word(out, 1U, swapped);
    out.push_back(0U);
    out.push_back(value);
}

void tag_object_property(std::vector<std::uint8_t>& out, std::uint32_t field, std::int32_t ref,
                         bool swapped) {
    put_name(out, field, 0U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, 4U, swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(ref), swapped);
}

void tag_set_object_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                             const std::int32_t* removals, std::size_t removal_count,
                             const std::int32_t* elements, std::size_t element_count,
                             bool swapped) {
    put_name(out, field, 0U, swapped);
    put_type_node(out, N_SET_PROPERTY, 1U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    const std::uint32_t size =
        static_cast<std::uint32_t>(4U + (removal_count + element_count) * 4U + 4U);
    put_word(out, size, swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(removal_count), swapped);
    for (std::size_t index = 0U; index < removal_count; ++index)
        put_word(out, static_cast<std::uint32_t>(removals[index]), swapped);
    put_word(out, static_cast<std::uint32_t>(element_count), swapped);
    for (std::size_t index = 0U; index < element_count; ++index)
        put_word(out, static_cast<std::uint32_t>(elements[index]), swapped);
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, 0U, swapped);
}

Fixture make_fixture(std::uint32_t primary_class_name, std::vector<std::uint8_t> stream,
                     bool swapped) {
    Fixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (fixture.package == nullptr)
        return fixture;
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(fixture.package.get(), GNames[name], &index, nullptr) !=
            UASSET_OK)
            return Fixture{};
    }
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(primary_class_name);
    imported.package_name.index = static_cast<std::int32_t>(N_ENGINE);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK)
        return Fixture{};
    imported.object_name.index = static_cast<std::int32_t>(N_DATA_LAYER_INSTANCE);
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK)
        return Fixture{};

    fixture.package->package.summary.versions.ue4 = 522;
    fixture.package->package.summary.versions.ue5 = 1018;
    fixture.package->package.byte_swapped = swapped;
    fixture.package->package.summary.byte_swapped = swapped;

    const std::size_t stream_length = stream.size();
    stream.insert(stream.end(), 4U, 0U); /* absent lazy GUID marker */
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_EXPORT);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.package.get(), &entry, stream.data(), stream.size(),
                                  &index, nullptr) != UASSET_OK)
        return Fixture{};

    const std::vector<std::uint8_t> dummy(1U, 0U);
    const std::uint32_t extra_names[2] = {N_DATA_LAYER_A, N_DATA_LAYER_B};
    for (std::uint32_t extra = 0U; extra < 2U; ++extra) {
        std::memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = static_cast<std::int32_t>(extra_names[extra]);
        entry.first_export_dependency = -1;
        if (uasset_package_add_export(fixture.package.get(), &entry, dummy.data(), dummy.size(),
                                      &index, nullptr) != UASSET_OK)
            return Fixture{};
    }
    return fixture;
}

void test_world_data_layers_positive(bool swapped) {
    const std::int32_t removals[] = {-1};
    const std::int32_t elements[] = {1, 2};
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    tag_bool(stream, N_USE_EXTERNAL, true, swapped);
    tag_bool(stream, N_ALLOW_RUNTIME, false, swapped);
    tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, removals, 1U, elements, 2U, swapped);
    tag_object_property(stream, N_ROOT_EXTERNAL, 1, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;

    uasset_world_data_layers_fields* fields = nullptr;
    CHECK(uasset_package_decode_world_data_layers(fixture.package.get(), 0U, &fields, nullptr) ==
          UASSET_OK);
    CHECK(fields != nullptr);
    if (fields != nullptr) {
        uasset_world_data_layers_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_world_data_layers_get_info(fields, &info, nullptr) == UASSET_OK);
        CHECK(info.has_use_external_package == 1U && info.use_external_package == 1U &&
              info.has_allow_runtime_editing == 1U && info.allow_runtime_editing == 0U &&
              info.has_data_layer_instances == 1U && info.data_layer_instance_count == 2U &&
              info.has_root_external_data_layer == 1U && info.root_external_data_layer_ref == 1);
        std::int32_t ref = 0;
        CHECK(uasset_world_data_layers_get_data_layer_instance(fields, 0U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == 1);
        CHECK(uasset_world_data_layers_get_data_layer_instance(fields, 1U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == 2);
        CHECK(uasset_world_data_layers_get_data_layer_instance(fields, 2U, &ref, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_data_layers_release(fields);
    }

    uasset_world_data_layers_validation report;
    std::memset(&report, 0x5A, sizeof(report));
    CHECK(uasset_package_validate_world_data_layers_membership(fixture.package.get(), 0U, &report,
                                                               nullptr) == UASSET_OK);
    CHECK(report.struct_size == sizeof(report) && report.issue_flags == 0U);
    CHECK(report.instance_count == 2U && report.unique_instance_count == 2U &&
          report.export_instance_ref_count == 2U && report.import_instance_ref_count == 0U &&
          report.null_instance_ref_count == 0U && report.duplicate_instance_ref_count == 0U);
    CHECK(report.has_data_layer_instances == 1U && report.has_root_external_data_layer == 1U &&
          report.root_external_data_layer_ref == 1 &&
          report.root_reference_kind == UASSET_REFERENCE_EXPORT && report.root_is_valid == 1U &&
          report.root_is_null == 0U && report.root_in_instances == 1U);
}

void test_world_data_layers_issues(bool swapped) {
    // Duplicate set reference.
    {
        const std::int32_t elements[] = {1, 1};
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, nullptr, 0U, elements, 2U, swapped);
        tag_object_property(stream, N_ROOT_EXTERNAL, 1, swapped);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_world_data_layers_membership(
                      fixture.package.get(), 0U, &report, nullptr) == UASSET_OK);
            CHECK(report.issue_flags == UASSET_WORLD_DATA_LAYERS_ISSUE_DUPLICATE_INSTANCE_REF &&
                  report.instance_count == 2U && report.unique_instance_count == 1U &&
                  report.duplicate_instance_ref_count == 1U && report.root_in_instances == 1U);
        }
    }
    // Invalid retained reference is rejected by reflected value decoding.
    {
        const std::int32_t elements[] = {1, 99};
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, nullptr, 0U, elements, 2U, swapped);
        tag_object_property(stream, N_ROOT_EXTERNAL, 1, swapped);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            const uasset_world_data_layers_validation sentinel = report;
            CHECK(uasset_package_validate_world_data_layers_membership(fixture.package.get(), 0U,
                                                                       &report, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::memcmp(&report, &sentinel, sizeof(report)) == 0);
        }
    }
    // Valid root missing from the instances set.
    {
        const std::int32_t elements[] = {1};
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, nullptr, 0U, elements, 1U, swapped);
        tag_object_property(stream, N_ROOT_EXTERNAL, 2, swapped);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_world_data_layers_membership(
                      fixture.package.get(), 0U, &report, nullptr) == UASSET_OK);
            CHECK(report.issue_flags == UASSET_WORLD_DATA_LAYERS_ISSUE_ROOT_NOT_IN_INSTANCES &&
                  report.root_reference_kind == UASSET_REFERENCE_EXPORT &&
                  report.root_is_valid == 1U && report.root_in_instances == 0U);
        }
    }
    // Invalid root reference is rejected by reflected value decoding.
    {
        const std::int32_t elements[] = {1};
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, nullptr, 0U, elements, 1U, swapped);
        tag_object_property(stream, N_ROOT_EXTERNAL, 99, swapped);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            const uasset_world_data_layers_validation sentinel = report;
            CHECK(uasset_package_validate_world_data_layers_membership(fixture.package.get(), 0U,
                                                                       &report, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::memcmp(&report, &sentinel, sizeof(report)) == 0);
        }
    }
    // Null set entry and null root classify as valid NULL.
    {
        const std::int32_t elements[] = {0, 1};
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        tag_set_object_property(stream, N_DATA_LAYER_INSTANCES, nullptr, 0U, elements, 2U, swapped);
        tag_object_property(stream, N_ROOT_EXTERNAL, 0, swapped);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_world_data_layers_membership(
                      fixture.package.get(), 0U, &report, nullptr) == UASSET_OK);
            CHECK(report.issue_flags == 0U && report.null_instance_ref_count == 1U &&
                  report.root_reference_kind == UASSET_REFERENCE_NULL &&
                  report.root_is_valid == 1U && report.root_is_null == 1U &&
                  report.root_in_instances == 1U);
        }
    }
    // Missing fields and class/argument failure invariants.
    {
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_WORLD_DATA_LAYERS, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            CHECK(uasset_package_validate_world_data_layers_membership(
                      fixture.package.get(), 0U, &report, nullptr) == UASSET_OK);
            CHECK(report.has_data_layer_instances == 0U &&
                  report.has_root_external_data_layer == 0U && report.issue_flags == 0U &&
                  report.instance_count == 0U &&
                  report.root_reference_kind == UASSET_REFERENCE_NULL);
        }
    }
    {
        std::vector<std::uint8_t> stream;
        stream.push_back(0U);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(N_DATA_LAYER_INSTANCE, std::move(stream), swapped);
        if (fixture.package != nullptr) {
            uasset_world_data_layers_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            const uasset_world_data_layers_validation sentinel = report;
            CHECK(uasset_package_validate_world_data_layers_membership(fixture.package.get(), 0U,
                                                                       &report, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::memcmp(&report, &sentinel, sizeof(report)) == 0);
            CHECK(uasset_package_validate_world_data_layers_membership(
                      NULL, 0U, &report, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_validate_world_data_layers_membership(
                      fixture.package.get(), 0U, NULL, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_validate_world_data_layers_membership(fixture.package.get(), 9U,
                                                                       &report, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_data_layer_instance_decode(bool swapped) {
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    tag_name_property(stream, N_INITIAL_RUNTIME_STATE, N_ELOADED, swapped);
    tag_name_property(stream, N_OVERRIDE_CVAR_NAME, N_MYCVAR, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_DATA_LAYER_INSTANCE, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_data_layer_instance_info info;
    std::memset(&info, 0x5A, sizeof(info));
    uasset_string state = {nullptr, 0U};
    uasset_string cvar = {nullptr, 0U};
    CHECK(uasset_package_decode_data_layer_instance(fixture.package.get(), 0U, &info, &state, &cvar,
                                                    nullptr) == UASSET_OK);
    CHECK(info.has_initial_runtime_state == 1U && info.has_state_numeric == 0U &&
          info.initial_runtime_state_name.index == static_cast<std::int32_t>(N_ELOADED) &&
          info.initial_runtime_state_name.number == 0);
    CHECK(info.has_override_cvar_name == 1U &&
          info.override_cvar_name.index == static_cast<std::int32_t>(N_MYCVAR) &&
          info.override_cvar_name.number == 0);
    CHECK(state.data != nullptr && std::string(state.data, state.length) == "ELoaded");
    CHECK(cvar.data != nullptr && std::string(cvar.data, cvar.length) == "MyCVar");
    uasset_string_release(&state);
    uasset_string_release(&cvar);

    std::vector<std::uint8_t> numeric_stream;
    numeric_stream.push_back(0U);
    tag_byte_property(numeric_stream, N_INITIAL_RUNTIME_STATE, 1U, swapped);
    put_none(numeric_stream, swapped);
    Fixture numeric_fixture =
        make_fixture(N_DATA_LAYER_INSTANCE, std::move(numeric_stream), swapped);
    if (numeric_fixture.package != nullptr) {
        std::memset(&info, 0, sizeof(info));
        state = {nullptr, 0U};
        cvar = {nullptr, 0U};
        CHECK(uasset_package_decode_data_layer_instance(numeric_fixture.package.get(), 0U, &info,
                                                        &state, &cvar, nullptr) == UASSET_OK);
        CHECK(info.has_initial_runtime_state == 1U && info.has_state_numeric == 1U &&
              info.state_numeric == 1 && info.has_override_cvar_name == 0U);
        CHECK(state.data != nullptr && state.length == 0U);
        CHECK(cvar.data != nullptr && cvar.length == 0U);
        uasset_string_release(&state);
        uasset_string_release(&cvar);
    }
}

void test_cvar_mapping() {
    std::uint32_t state = 99U;
    CHECK(uasset_data_layer_runtime_state_from_cvar(0, &state, nullptr) == UASSET_OK &&
          state == UASSET_DATA_LAYER_RUNTIME_UNLOADED);
    CHECK(uasset_data_layer_runtime_state_from_cvar(1, &state, nullptr) == UASSET_OK &&
          state == UASSET_DATA_LAYER_RUNTIME_LOADED);
    CHECK(uasset_data_layer_runtime_state_from_cvar(2, &state, nullptr) == UASSET_OK &&
          state == UASSET_DATA_LAYER_RUNTIME_ACTIVATED);
    state = 77U;
    CHECK(uasset_data_layer_runtime_state_from_cvar(3, &state, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          state == 77U);
    CHECK(uasset_data_layer_runtime_state_from_cvar(-1, &state, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          state == 77U);
    CHECK(uasset_data_layer_runtime_state_from_cvar(0, NULL, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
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

constexpr const char* GActorMetadataClassKey = "ActorMetaDataClass";
constexpr const char* GActorMetadataKey = "ActorMetaData";
constexpr const char* GActorMetadataClassPath = "/Script/Engine.Actor";

/** One custom-version entry serialized inside an ActorMetaData wrapper. */
struct MetadataVersionEntry {
    /** Stored custom-version key GUID. */
    libuasset::Guid key;
    /** Stored signed version value. */
    std::int32_t version;
};

/** Installs arbitrary registry tag key/value pairs into one registry object. */
void set_registry_tags(uasset_package* package,
                       const std::vector<std::pair<std::string, std::string>>& tags) {
    package->package.asset_registry.present = true;
    package->package.asset_registry.objects.resize(1U);
    libuasset::RegistryObjectEntry& entry = package->package.asset_registry.objects[0];
    entry.tags.resize(tags.size());
    for (std::size_t index = 0U; index < tags.size(); ++index) {
        CHECK(set_fstring(entry.tags[index].key, tags[index].first.c_str()));
        CHECK(set_fstring(entry.tags[index].value, tags[index].second.c_str()));
    }
}

/** Installs the documented actor metadata registry tag pair. */
void set_actor_metadata(uasset_package* package, const std::string& metadata) {
    set_registry_tags(package, {{GActorMetadataClassKey, GActorMetadataClassPath},
                                {GActorMetadataKey, metadata}});
}

/** Encodes an ActorMetaData Base64 wrapper with supplied custom versions. */
std::string encode_metadata_versions(const std::vector<MetadataVersionEntry>& versions,
                                     const std::vector<std::uint8_t>& descriptor) {
    std::vector<std::uint8_t> raw;
    put_word(raw, static_cast<std::uint32_t>(versions.size()), false);
    for (const MetadataVersionEntry& entry : versions) {
        put_word(raw, entry.key.a, false);
        put_word(raw, entry.key.b, false);
        put_word(raw, entry.key.c, false);
        put_word(raw, entry.key.d, false);
        put_word(raw, static_cast<std::uint32_t>(entry.version), false);
    }
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    return libuasset::encode_base64(raw);
}

/** Malformed actor-registry metadata variants exercised through consistency validation. */
enum class MalformedMetadata : std::uint8_t {
    base64,
    duplicate_class_tag,
    duplicate_metadata_tag,
    missing_class_tag,
    missing_metadata_tag,
    negative_version,
    newer_version,
    duplicate_version,
    truncated_wrapper
};

/** Applies one malformed metadata mutation to a synthetic package. */
void apply_malformed_metadata(uasset_package* package, MalformedMetadata kind) {
    const std::string valid = encode_metadata_versions({}, {0x11U});
    switch (kind) {
    case MalformedMetadata::base64:
        set_actor_metadata(package, "not-base64!");
        break;
    case MalformedMetadata::duplicate_class_tag:
        set_registry_tags(package, {{GActorMetadataClassKey, GActorMetadataClassPath},
                                    {GActorMetadataClassKey, GActorMetadataClassPath},
                                    {GActorMetadataKey, valid}});
        break;
    case MalformedMetadata::duplicate_metadata_tag:
        set_registry_tags(package, {{GActorMetadataClassKey, GActorMetadataClassPath},
                                    {GActorMetadataKey, valid},
                                    {GActorMetadataKey, valid}});
        break;
    case MalformedMetadata::missing_class_tag:
        set_registry_tags(package, {{GActorMetadataKey, valid}});
        break;
    case MalformedMetadata::missing_metadata_tag:
        set_registry_tags(package, {{GActorMetadataClassKey, GActorMetadataClassPath}});
        break;
    case MalformedMetadata::negative_version:
        set_actor_metadata(package,
                           encode_metadata_versions(
                               {{libuasset::kFortniteMainBranchObjectVersionKey, -1}}, {0x11U}));
        break;
    case MalformedMetadata::newer_version:
        set_actor_metadata(package,
                           encode_metadata_versions(
                               {{libuasset::kFortniteMainBranchObjectVersionKey, 274}}, {0x11U}));
        break;
    case MalformedMetadata::duplicate_version:
        set_actor_metadata(package, encode_metadata_versions(
                                        {{libuasset::kFortniteMainBranchObjectVersionKey, 273},
                                         {libuasset::kFortniteMainBranchObjectVersionKey, 273}},
                                        {0x11U}));
        break;
    case MalformedMetadata::truncated_wrapper: {
        std::vector<std::uint8_t> raw;
        put_word(raw, 1U, false);
        set_actor_metadata(package, libuasset::encode_base64(raw));
        break;
    }
    }
}

/** Checks structured metadata error fields and output preservation. */
void check_metadata_error(const uasset_error& error, uasset_status expected) {
    CHECK(error.struct_size == sizeof(error));
    CHECK(error.code == expected);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.section[0] != '\0');
    CHECK(error.no_output == 1U);
}

/** Exercises fail-closed malformed actor-registry metadata for both version forms. */
void test_malformed_registry_metadata() {
    struct MalformedExpectation {
        MalformedMetadata kind;
        uasset_status expected;
    };
    const MalformedExpectation cases[] = {
        {MalformedMetadata::base64, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::duplicate_class_tag, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::duplicate_metadata_tag, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::missing_class_tag, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::missing_metadata_tag, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::negative_version, UASSET_ERROR_UNSUPPORTED_VERSION},
        {MalformedMetadata::newer_version, UASSET_ERROR_UNSUPPORTED_VERSION},
        {MalformedMetadata::duplicate_version, UASSET_ERROR_MALFORMED_STRUCTURE},
        {MalformedMetadata::truncated_wrapper, UASSET_ERROR_MALFORMED_STRUCTURE},
    };
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    for (const MalformedExpectation& test_case : cases) {
        for (std::uint8_t variant = 0U; variant < 2U; ++variant) {
            PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
            CHECK(package != nullptr);
            if (package == nullptr) {
                continue;
            }
            apply_malformed_metadata(package.get(), test_case.kind);
            const uasset_world_partition_versions* caller_versions =
                variant == 0U ? &versions : nullptr;
            uasset_world_data_layers_consistency_report* report =
                reinterpret_cast<uasset_world_data_layers_consistency_report*>(
                    static_cast<std::uintptr_t>(1U));
            const uasset_world_data_layers_consistency_report* sentinel = report;
            uasset_error error;
            std::memset(&error, 0x5A, sizeof(error));
            const uasset_status status = uasset_package_validate_data_layer_membership_consistency(
                package.get(), caller_versions, &report, &error);
            CHECK(status == test_case.expected);
            CHECK(report == sentinel);
            if (status != UASSET_OK) {
                check_metadata_error(error, status);
            }
        }
    }
}

/** Verifies documented known wrapper keys still skip descriptors without caller versions. */
void test_descriptor_version_skip() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::string metadata =
        encode_metadata_versions({{libuasset::kFortniteMainBranchObjectVersionKey, 273},
                                  {libuasset::kReleaseObjectVersionKey, 32},
                                  {libuasset::kBlueprintsObjectVersionKey, 6},
                                  {libuasset::kEditorObjectVersionKey, 32},
                                  {libuasset::kCoreObjectVersionKey, 4},
                                  {libuasset::kWorldSettingVersionKey, 1}},
                                 {0x11U});
    set_actor_metadata(package.get(), metadata);
    uasset_world_data_layers_consistency_report* report = nullptr;
    CHECK(uasset_package_validate_data_layer_membership_consistency(package.get(), nullptr, &report,
                                                                    nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_world_data_layers_consistency_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_world_data_layers_consistency_report_get_info(report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.actor_registry_match_count == 1U && info.descriptor_decoded_count == 0U &&
              info.descriptor_skipped_count == 1U && info.entry_count == 0U);
        uasset_world_data_layers_consistency_report_release(report);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_world_data_layers_positive(is_swapped);
        test_world_data_layers_issues(is_swapped);
        test_data_layer_instance_decode(is_swapped);
    }
    test_cvar_mapping();
    test_malformed_registry_metadata();
    test_descriptor_version_skip();
    return GFailures == 0 ? 0 : 1;
}
