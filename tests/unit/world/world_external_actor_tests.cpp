// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_external_actor.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "support/schema/class_resolution_fixture.h"
#include "support/world/class_ancestry_fixture.h"
#include "support/world/world_external_actor_fixture.h"

namespace {

using namespace world_external_actor_fixture;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr const char* GActorPackagePath =
    "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* GObjectPackagePath =
    "/Game/__ExternalObjects__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* GContentBundlePath =
    "/Game/__ExternalActors__/ContentBundle/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* GEdlPath = "/Game/__ExternalActors__/EDL/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* GPlainPath = "/Game/Maps/MyMap";
constexpr const char* GExternalClassPath = "/Game/Ext";

struct InspectionOwner {
    uasset_external_actor_inspection* value = nullptr;
    ~InspectionOwner() {
        uasset_external_actor_inspection_release(value);
    }
};

std::string take_string(uasset_string& text) {
    if (text.data == nullptr) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

uasset_status inspect(const uasset_package* package,
                      const uasset_world_partition_versions* versions,
                      uasset_external_schema_context* context, InspectionOwner& owner,
                      uasset_error* error = nullptr) {
    uasset_external_actor_inspection_release(owner.value);
    owner.value = nullptr;
    return uasset_package_inspect_external_actor_package(package, versions, context, &owner.value,
                                                         error);
}

uasset_external_actor_inspection_info get_info(const InspectionOwner& owner) {
    uasset_external_actor_inspection_info info{};
    CHECK(uasset_external_actor_inspection_get_info(owner.value, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    return info;
}

std::string metadata_for_descriptor(const Bytes& descriptor) {
    const std::vector<libuasset::Guid> keys = {libuasset::kFortniteMainBranchObjectVersionKey};
    const std::vector<std::int32_t> versions = {273};
    return encode_metadata(keys, versions, descriptor);
}

void add_descriptor_tags(PackageBuilder& builder, const Bytes& descriptor,
                         const char* class_text = "/Script/Engine.Actor") {
    const std::string metadata = metadata_for_descriptor(descriptor);
    CHECK(add_registry_object(
        builder, {{"ActorMetaDataClass", class_text}, {"ActorMetaData", metadata.c_str()}}));
}

DescriptorSpec make_descriptor_spec(PackageBuilder& builder) {
    DescriptorSpec spec;
    spec.base_class_package = ensure_name(builder, "/Game/Base");
    spec.base_class_asset = ensure_name(builder, "BaseActor");
    spec.native_class_package = ensure_name(builder, "/Script/Engine");
    spec.native_class_asset = ensure_name(builder, "Actor");
    spec.guid[0] = 0x11111111U;
    spec.guid[1] = 0x22222222U;
    spec.guid[2] = 0x33333333U;
    spec.guid[3] = 0x44444444U;
    spec.label_name = ensure_name(builder, "ActorLabelText");
    spec.content_bundle_guid[0] = 0x55555555U;
    spec.content_bundle_guid[1] = 0x66666666U;
    spec.content_bundle_guid[2] = 0x77777777U;
    spec.content_bundle_guid[3] = 0x88888888U;
    spec.hlod_package = ensure_name(builder, "HLODPkg");
    spec.hlod_asset = ensure_name(builder, "HLODAsset");
    spec.folder_path = ensure_name(builder, "FolderA");
    return spec;
}

ActorFieldsSpec make_actor_fields(PackageBuilder& builder, bool with_guids) {
    ActorFieldsSpec fields;
    fields.include_root = true;
    fields.root_ref = -1;
    fields.include_parent = true;
    fields.parent_ref = 0;
    fields.include_folder = true;
    fields.folder_name = ensure_name(builder, "FolderA");
    fields.include_actor_guid = with_guids;
    fields.actor_guid[0] = 0x11111111U;
    fields.actor_guid[1] = 0x22222222U;
    fields.actor_guid[2] = 0x33333333U;
    fields.actor_guid[3] = 0x44444444U;
    fields.include_content_guid = with_guids;
    fields.content_guid[0] = 0x55555555U;
    fields.content_guid[1] = 0x66666666U;
    fields.content_guid[2] = 0x77777777U;
    fields.content_guid[3] = 0x88888888U;
    fields.include_tags = true;
    fields.tags = {ensure_name(builder, "TagA"), ensure_name(builder, "TagB")};
    return fields;
}

void test_external_actor_package_decoded(bool swapped) {
    ActorPackageFixture fixture(swapped);
    CHECK(fixture.initialize(GActorPackagePath));
    if (!fixture.builder.valid() || fixture.actor_class_ref == 0) {
        return;
    }
    const std::uint32_t actor_export =
        add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_1",
                         make_actor_fields(fixture.builder, true));
    CHECK(actor_export != UINT32_MAX);
    add_descriptor_tags(
        fixture.builder,
        make_descriptor_payload(fixture.builder, make_descriptor_spec(fixture.builder)));
    const uasset_world_partition_versions versions = descriptor_versions();
    InspectionOwner owner;
    CHECK(inspect(fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
    CHECK(owner.value != nullptr);
    if (owner.value == nullptr) {
        return;
    }
    const uasset_external_actor_inspection_info info = get_info(owner);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
    CHECK(info.path_kind == UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS && info.has_path_scheme == 1U &&
          info.path_scheme == 1U);
    CHECK(info.export_count == 1U && info.proved_actor_count == 1U &&
          info.proved_non_actor_count == 0U && info.unresolved_candidate_count == 0U &&
          info.unique_actor_export_index == actor_export);
    CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_DECODED &&
          info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_NONE);
    CHECK(info.has_actor_identity == 1U && info.has_ancestry_class_path == 1U &&
          info.has_metadata_class_text == 1U && info.has_descriptor_base_class == 1U &&
          info.has_descriptor_native_class == 1U);
    CHECK(info.has_reflected_actor_fields == 1U && info.has_reflected_actor_guid == 1U &&
          info.has_reflected_content_bundle_guid == 1U && info.has_actor_label == 1U);
    CHECK(info.has_descriptor_guid == 1U && info.has_descriptor_content_bundle_guid == 1U &&
          info.descriptor_content_bundle_guid_derived == 0U);
    CHECK(info.actor_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_BOTH_AGREE);
    CHECK(info.content_bundle_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_BOTH_AGREE);
    CHECK(info.ancestry_class_conflicts_metadata_class == 0U &&
          info.ancestry_class_conflicts_descriptor_base_class == 0U &&
          info.ancestry_class_conflicts_descriptor_native_class == 0U &&
          info.metadata_class_conflicts_descriptor_native_class == 0U);
    CHECK(info.level_association == UASSET_EXTERNAL_ACTOR_LEVEL_ASSOCIATION_NOT_STORED);

    uasset_string package_name{};
    CHECK(uasset_external_actor_inspection_get_package_name(owner.value, &package_name, nullptr) ==
          UASSET_OK);
    CHECK(take_string(package_name) == GActorPackagePath);
    uasset_string object_path{};
    uasset_string object_name{};
    uasset_string class_path{};
    CHECK(uasset_external_actor_inspection_get_actor_identity(
              owner.value, &object_path, &object_name, &class_path, nullptr) == UASSET_OK);
    CHECK(take_string(object_path) == std::string(GActorPackagePath) + ".Actor_1");
    CHECK(take_string(object_name) == "Actor_1");
    CHECK(take_string(class_path) == "/Script/Engine.Actor");
    uasset_string metadata_class{};
    uasset_string base_class{};
    uasset_string native_class{};
    CHECK(uasset_external_actor_inspection_get_class_evidence(
              owner.value, &metadata_class, &base_class, &native_class, nullptr) == UASSET_OK);
    CHECK(take_string(metadata_class) == "/Script/Engine.Actor");
    CHECK(take_string(base_class) == "/Game/Base.BaseActor");
    CHECK(take_string(native_class) == "/Script/Engine.Actor");
    uasset_string label{};
    CHECK(uasset_external_actor_inspection_get_actor_label(owner.value, &label, nullptr) ==
          UASSET_OK);
    CHECK(take_string(label) == "ActorLabelText");

    const uasset_wp_actor_descriptor* descriptor = nullptr;
    CHECK(uasset_external_actor_inspection_get_descriptor(owner.value, &descriptor, nullptr) ==
          UASSET_OK);
    CHECK(descriptor != nullptr);
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info descriptor_info{};
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &descriptor_info, nullptr) ==
              UASSET_OK);
        CHECK(descriptor_info.has_actor_label == 1U && descriptor_info.has_guid == 1U &&
              descriptor_info.guid_words[0] == 0x11111111U &&
              descriptor_info.has_content_bundle_guid == 1U &&
              descriptor_info.content_bundle_guid_words[0] == 0x55555555U);
        CHECK(descriptor_info.stopped_at == UASSET_WP_STOP_UNKNOWN_TAIL &&
              descriptor_info.opaque_tail_size == 4U);
        const uint8_t* tail = nullptr;
        std::size_t tail_size = 0U;
        CHECK(uasset_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  UASSET_OK &&
              tail_size == 4U && std::memcmp(tail, "TAIL", 4U) == 0);
    }
    const uasset_actor_fields* fields = nullptr;
    CHECK(uasset_external_actor_inspection_get_actor_fields(owner.value, &fields, nullptr) ==
          UASSET_OK);
    CHECK(fields != nullptr);
    if (fields != nullptr) {
        uasset_actor_fields_info fields_info{};
        CHECK(uasset_actor_fields_get_info(fields, &fields_info, nullptr) == UASSET_OK);
        CHECK(fields_info.has_root_component == 1U && fields_info.has_parent_component == 1U &&
              fields_info.has_folder_path == 1U && fields_info.has_actor_guid == 1U &&
              fields_info.has_content_bundle_guid == 1U && fields_info.has_tags == 1U &&
              fields_info.tag_count == 2U);
    }
}

void test_non_actor_external_objects_and_paths(bool swapped) {
    {
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GObjectPackagePath));
        const std::uint32_t non_actor_class = builder.add_class_export("PlainClass", 0);
        CHECK(non_actor_class != UINT32_MAX);
        CHECK(add_plain_export(builder, static_cast<std::int32_t>(non_actor_class) + 1,
                               "PlainObject") != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
        CHECK(info.path_kind == UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS);
        CHECK(info.proved_non_actor_count == 1U && info.proved_actor_count == 0U &&
              info.unresolved_candidate_count == 1U &&
              info.unique_actor_export_index == UINT32_MAX);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_ABSENT &&
              info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_TAGS);
        const uasset_wp_actor_descriptor* descriptor =
            reinterpret_cast<const uasset_wp_actor_descriptor*>(1);
        CHECK(uasset_external_actor_inspection_get_descriptor(owner.value, &descriptor, nullptr) ==
              UASSET_OK);
        CHECK(descriptor == nullptr);
        const uasset_actor_fields* fields = reinterpret_cast<const uasset_actor_fields*>(1);
        CHECK(uasset_external_actor_inspection_get_actor_fields(owner.value, &fields, nullptr) ==
              UASSET_OK);
        CHECK(fields == nullptr);
    }
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GContentBundlePath));
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "ActorBundle",
                               ActorFieldsSpec{}) != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
        CHECK(info.path_kind == UASSET_OFPA_PACKAGE_CONTENT_BUNDLE);
    }
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GEdlPath));
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "ActorEdl",
                               ActorFieldsSpec{}) != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
        CHECK(info.path_kind == UASSET_OFPA_PACKAGE_EDL);
    }
    {
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GPlainPath));
        const std::uint32_t non_actor_class = builder.add_class_export("PlainClass", 0);
        CHECK(add_plain_export(builder, static_cast<std::int32_t>(non_actor_class) + 1,
                               "PlainObject") != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_NOT_EXTERNAL_PACKAGE);
        CHECK(info.path_kind == UASSET_OFPA_PACKAGE_NONE && info.has_path_scheme == 0U);
    }
}

void test_unresolved_and_context(bool swapped) {
    class_ancestry_fixture::Fixture external =
        class_ancestry_fixture::create_fixture(swapped, GExternalClassPath);
    CHECK(external.package != nullptr);
    if (external.package == nullptr) {
        return;
    }
    std::int32_t actor_import = 0;
    CHECK(class_ancestry_fixture::add_object_import(external, "/Script/Engine", "Actor", false,
                                                    actor_import));
    std::uint32_t bp_index = 0U;
    CHECK(class_ancestry_fixture::add_blueprint_class_export(external, "BP_Actor", "/Script/Engine",
                                                             "BlueprintGeneratedClass",
                                                             actor_import, actor_import, bp_index));
    CHECK(bp_index != UINT32_MAX);

    ActorPackageFixture local(swapped);
    CHECK(local.initialize(GActorPackagePath));
    const std::int32_t external_bp = local.builder.add_class_import(GExternalClassPath, "BP_Actor");
    CHECK(external_bp != 0);
    CHECK(add_actor_export(local.builder, external_bp, "Actor_1", ActorFieldsSpec{}) != UINT32_MAX);

    InspectionOwner unresolved;
    CHECK(inspect(local.builder.package.get(), nullptr, nullptr, unresolved) == UASSET_OK);
    uasset_external_actor_inspection_info info = get_info(unresolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
    CHECK(info.proved_actor_count == 0U && info.unresolved_candidate_count == 1U &&
          info.unsupported_candidate_count == 0U && info.unique_actor_export_index == UINT32_MAX);
    CHECK(uasset_external_actor_inspection_unresolved_candidate_count(unresolved.value) == 1U);
    uasset_external_actor_candidate_info candidate{};
    CHECK(uasset_external_actor_inspection_get_unresolved_candidate(
              unresolved.value, 0U, &candidate, nullptr) == UASSET_OK);
    CHECK(candidate.struct_size == sizeof(candidate) && candidate.export_index == 0U &&
          candidate.ancestry_state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
          candidate.ancestry_reason == UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);

    class_res_fixture::ContextOwner context_owner;
    CHECK(uasset_external_schema_context_create(nullptr, &context_owner.context, nullptr) ==
          UASSET_OK);
    if (context_owner.context == nullptr) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context_owner.context, GExternalClassPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    InspectionOwner resolved;
    CHECK(inspect(local.builder.package.get(), nullptr, context_owner.context, resolved) ==
          UASSET_OK);
    info = get_info(resolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
    CHECK(info.proved_actor_count == 1U && info.unresolved_candidate_count == 0U &&
          info.unique_actor_export_index == 0U && info.has_actor_identity == 1U);
    uasset_string class_path{};
    CHECK(uasset_external_actor_inspection_get_actor_identity(resolved.value, nullptr, nullptr,
                                                              &class_path, nullptr) == UASSET_OK);
    CHECK(take_string(class_path) == "/Game/Ext.BP_Actor");

    // Registration changes are observed immediately with no stale inspection result.
    CHECK(uasset_external_schema_context_remove_package(context_owner.context, GExternalClassPath,
                                                        nullptr) == UASSET_OK);
    CHECK(inspect(local.builder.package.get(), nullptr, context_owner.context, resolved) ==
          UASSET_OK);
    info = get_info(resolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED &&
          info.proved_actor_count == 0U && info.unresolved_candidate_count == 1U);
    CHECK(uasset_external_schema_context_add_package(context_owner.context, GExternalClassPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    CHECK(inspect(local.builder.package.get(), nullptr, context_owner.context, resolved) ==
          UASSET_OK);
    info = get_info(resolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
    CHECK(uasset_external_schema_context_clear(context_owner.context, nullptr) == UASSET_OK);
    CHECK(inspect(local.builder.package.get(), nullptr, context_owner.context, resolved) ==
          UASSET_OK);
    info = get_info(resolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
    CHECK(uasset_external_schema_context_add_package(context_owner.context, GExternalClassPath,
                                                     external.package.get(), nullptr) == UASSET_OK);
    CHECK(inspect(local.builder.package.get(), nullptr, context_owner.context, resolved) ==
          UASSET_OK);
    info = get_info(resolved);
    CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
}

void test_contradictions(bool swapped) {
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_A",
                               ActorFieldsSpec{}) != UINT32_MAX);
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_B",
                               ActorFieldsSpec{}) != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_CONTRADICTORY);
        CHECK(info.proved_actor_count == 2U && info.unique_actor_export_index == UINT32_MAX);
    }
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        const std::uint32_t non_actor_class = fixture.builder.add_class_export("PlainClass", 0);
        CHECK(add_plain_export(fixture.builder, static_cast<std::int32_t>(non_actor_class) + 1,
                               "PlainObject") != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
        CHECK(info.proved_non_actor_count == 1U && info.unresolved_candidate_count == 1U);
    }
    {
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GObjectPackagePath));
        const std::int32_t actor_class = builder.add_engine_class_import("Actor");
        CHECK(add_actor_export(builder, actor_class, "ActorInObjects", ActorFieldsSpec{}) !=
              UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_CONTRADICTORY);
        CHECK(info.path_kind == UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS &&
              info.proved_actor_count == 1U && info.unique_actor_export_index == 0U);
    }
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED &&
              info.export_count == 0U);
    }
    {
        // Actor with subobject whose class needs an unregistered context package.
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        const std::uint32_t actor_export = add_actor_export(
            fixture.builder, fixture.actor_class_ref, "Actor_WithComponent", ActorFieldsSpec{});
        CHECK(actor_export != UINT32_MAX);
        const std::int32_t component_class =
            fixture.builder.add_engine_class_import("SceneComponent");
        CHECK(add_plain_export(fixture.builder, component_class, "Component_0") != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
        CHECK(info.proved_actor_count == 1U && info.unresolved_candidate_count == 1U &&
              info.unique_actor_export_index == actor_export);
        CHECK(uasset_external_actor_inspection_unresolved_candidate_count(owner.value) == 1U);
        uasset_external_actor_candidate_info candidate{};
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(owner.value, 0U, &candidate,
                                                                        nullptr) == UASSET_OK);
        CHECK(candidate.export_index == 1U &&
              candidate.ancestry_state == UASSET_CLASS_ANCESTRY_UNRESOLVED &&
              candidate.ancestry_reason ==
                  UASSET_CLASS_ANCESTRY_REASON_IMPORT_PACKAGE_UNREGISTERED);
    }
}

void test_descriptor_states_and_label(bool swapped) {
    ActorPackageFixture fixture(swapped);
    CHECK(fixture.initialize(GActorPackagePath));
    CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "ExportNameIsNotLabel",
                           make_actor_fields(fixture.builder, true)) != UINT32_MAX);
    const Bytes descriptor =
        make_descriptor_payload(fixture.builder, make_descriptor_spec(fixture.builder));
    const uasset_world_partition_versions versions = descriptor_versions();

    {
        // No tags: ABSENT and label never derived from export name.
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_ABSENT &&
              info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_TAGS);
        CHECK(info.has_actor_label == 0U &&
              info.actor_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_REFLECTED_ONLY &&
              info.content_bundle_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_REFLECTED_ONLY);
        uasset_string label{};
        CHECK(uasset_external_actor_inspection_get_actor_label(owner.value, &label, nullptr) ==
              UASSET_OK);
        CHECK(take_string(label).empty());
    }
    {
        // Valid tags with no explicit versions: required spec gate keys absent.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        const std::int32_t actor_class = builder.add_engine_class_import("Actor");
        CHECK(add_actor_export(builder, actor_class, "Actor_1", ActorFieldsSpec{}) != UINT32_MAX);
        add_descriptor_tags(builder, descriptor);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_UNAVAILABLE &&
              info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_GATES);
        const uasset_wp_actor_descriptor* borrowed =
            reinterpret_cast<const uasset_wp_actor_descriptor*>(1);
        CHECK(uasset_external_actor_inspection_get_descriptor(owner.value, &borrowed, nullptr) ==
              UASSET_OK);
        CHECK(borrowed == nullptr);
    }
    {
        // Unpaired tag.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        CHECK(add_registry_object(builder, {{"ActorMetaDataClass", "/Game/Base.BaseActor"}}));
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED &&
              info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNPAIRED_TAGS);
        CHECK(info.has_metadata_class_text == 1U);
    }
    {
        // Duplicate exact tag key.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        const std::string metadata = metadata_for_descriptor(descriptor);
        CHECK(add_registry_object(builder, {{"ActorMetaDataClass", "/Game/Base.BaseActor"},
                                            {"ActorMetaData", metadata.c_str()},
                                            {"ActorMetaData", metadata.c_str()}}));
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED &&
              info.descriptor_blockers == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DUPLICATE_TAGS);
    }
    {
        // Duplicated class tag with missing metadata counterpart reports both blockers.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        CHECK(add_registry_object(builder, {{"ActorMetaDataClass", "/Game/Base.ClassA"},
                                            {"ActorMetaDataClass", "/Game/Base.ClassB"}}));
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED);
        CHECK(info.descriptor_blockers == (UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DUPLICATE_TAGS |
                                           UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNPAIRED_TAGS));
        CHECK(info.has_metadata_class_text == 0U);
    }
    {
        // Invalid Base64.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        CHECK(add_registry_object(builder, {{"ActorMetaDataClass", "/Game/Base.BaseActor"},
                                            {"ActorMetaData", "not-base64!"}}));
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED &&
              info.descriptor_blockers ==
                  UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA);
    }
    {
        // Malformed descriptor payload with valid tags and explicit complete gates.
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        add_descriptor_tags(builder, Bytes{1U, 2U, 3U});
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED &&
              info.descriptor_blockers ==
                  UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DESCRIPTOR_DECODE_FAILURE);
    }
    {
        // Label gate not emitted: never fall back to export name.
        ActorPackageFixture label_fixture(swapped);
        CHECK(label_fixture.initialize(GActorPackagePath));
        CHECK(add_actor_export(label_fixture.builder, label_fixture.actor_class_ref,
                               "ExportNameIsNotLabel", ActorFieldsSpec{}) != UINT32_MAX);
        DescriptorSpec spec = make_descriptor_spec(label_fixture.builder);
        spec.include_label = false;
        add_descriptor_tags(label_fixture.builder,
                            make_descriptor_payload(label_fixture.builder, spec));
        InspectionOwner owner;
        CHECK(inspect(label_fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_DECODED &&
              info.has_actor_label == 0U);
        uasset_string label{};
        CHECK(uasset_external_actor_inspection_get_actor_label(owner.value, &label, nullptr) ==
              UASSET_OK);
        CHECK(take_string(label).empty());
    }
}

void test_guid_and_class_conflicts(bool swapped) {
    // GUID conflict plus role-appropriate ancestry conflicts.
    class_ancestry_fixture::Fixture engine =
        class_ancestry_fixture::create_fixture(swapped, "/Script/Engine");
    CHECK(engine.package != nullptr);
    if (engine.package == nullptr) {
        return;
    }
    std::uint32_t engine_actor = 0U;
    CHECK(class_ancestry_fixture::add_uclass_export(engine, "Actor", 0, 0, engine_actor));
    class_res_fixture::ContextOwner context_owner;
    CHECK(uasset_external_schema_context_create(nullptr, &context_owner.context, nullptr) ==
          UASSET_OK);
    if (context_owner.context == nullptr) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context_owner.context, "/Script/Engine",
                                                     engine.package.get(), nullptr) == UASSET_OK);
    ActorPackageFixture fixture(swapped);
    CHECK(fixture.initialize(GActorPackagePath));
    ActorFieldsSpec fields = make_actor_fields(fixture.builder, true);
    fields.actor_guid[0] = 0xAAAAAAAAU;
    fields.content_guid[0] = 0xBBBBBBBBU;
    const std::uint32_t actor_export =
        add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_1", fields);
    CHECK(actor_export != UINT32_MAX);
    DescriptorSpec spec = make_descriptor_spec(fixture.builder);
    spec.base_class_package = ensure_name(fixture.builder, "/Game/Other");
    spec.base_class_asset = ensure_name(fixture.builder, "BaseActor");
    spec.native_class_package = ensure_name(fixture.builder, "/Game/Other");
    spec.native_class_asset = ensure_name(fixture.builder, "MetaActor");
    const Bytes descriptor = make_descriptor_payload(fixture.builder, spec);
    add_descriptor_tags(fixture.builder, descriptor, "/Game/Other.MetaActor");
    const uasset_world_partition_versions versions = descriptor_versions();
    InspectionOwner owner;
    CHECK(inspect(fixture.builder.package.get(), &versions, context_owner.context, owner) ==
          UASSET_OK);
    const uasset_external_actor_inspection_info info = get_info(owner);
    CHECK(info.actor_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_CONFLICT);
    CHECK(info.content_bundle_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_CONFLICT);
    CHECK(info.ancestry_class_conflicts_metadata_class == 1U);
    CHECK(info.ancestry_class_conflicts_descriptor_base_class == 1U);
    CHECK(info.ancestry_class_conflicts_descriptor_native_class == 1U);
    CHECK(info.metadata_class_conflicts_descriptor_native_class == 0U);

    // Same-role metadata/native conflict is reported without ancestry conflicts.
    ActorPackageFixture role_fixture(swapped);
    CHECK(role_fixture.initialize(GActorPackagePath));
    CHECK(add_actor_export(role_fixture.builder, role_fixture.actor_class_ref, "Actor_1",
                           ActorFieldsSpec{}) != UINT32_MAX);
    DescriptorSpec role_spec = make_descriptor_spec(role_fixture.builder);
    role_spec.native_class_package = ensure_name(role_fixture.builder, "/Script/Engine");
    role_spec.native_class_asset = ensure_name(role_fixture.builder, "Actor");
    add_descriptor_tags(role_fixture.builder,
                        make_descriptor_payload(role_fixture.builder, role_spec),
                        "/Game/Other.MetaActor");
    InspectionOwner role_owner;
    CHECK(inspect(role_fixture.builder.package.get(), &versions, context_owner.context,
                  role_owner) == UASSET_OK);
    const uasset_external_actor_inspection_info role_info = get_info(role_owner);
    CHECK(role_info.metadata_class_conflicts_descriptor_native_class == 1U);

    // Descriptor-only GUID evidence.
    ActorPackageFixture descriptor_only(swapped);
    CHECK(descriptor_only.initialize(GActorPackagePath));
    CHECK(add_actor_export(descriptor_only.builder, descriptor_only.actor_class_ref, "Actor_1",
                           ActorFieldsSpec{}) != UINT32_MAX);
    add_descriptor_tags(descriptor_only.builder,
                        make_descriptor_payload(descriptor_only.builder,
                                                make_descriptor_spec(descriptor_only.builder)));
    InspectionOwner second;
    CHECK(inspect(descriptor_only.builder.package.get(), &versions, nullptr, second) == UASSET_OK);
    const uasset_external_actor_inspection_info second_info = get_info(second);
    CHECK(second_info.actor_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_DESCRIPTOR_ONLY);
    CHECK(second_info.content_bundle_guid_agreement == UASSET_EXTERNAL_ACTOR_GUID_DESCRIPTOR_ONLY);

    // Normal subclass chain: concrete BPGC-like actor class with native parent.
    ActorPackageFixture subclass(swapped);
    CHECK(subclass.initialize(GActorPackagePath));
    const std::uint32_t local_class =
        subclass.builder.add_class_export("BP_SubActor", subclass.actor_class_ref);
    CHECK(local_class != UINT32_MAX);
    const std::int32_t local_class_ref = static_cast<std::int32_t>(local_class) + 1;
    CHECK(add_actor_export(subclass.builder, local_class_ref, "Actor_Subclass",
                           ActorFieldsSpec{}) != UINT32_MAX);
    DescriptorSpec subclass_spec = make_descriptor_spec(subclass.builder);
    subclass_spec.base_class_package = ensure_name(subclass.builder, GActorPackagePath);
    subclass_spec.base_class_asset = ensure_name(subclass.builder, "BP_SubActor");
    subclass_spec.native_class_package = ensure_name(subclass.builder, "/Script/Engine");
    subclass_spec.native_class_asset = ensure_name(subclass.builder, "Actor");
    add_descriptor_tags(subclass.builder, make_descriptor_payload(subclass.builder, subclass_spec),
                        "/Script/Engine.Actor");
    InspectionOwner subclass_owner;
    CHECK(inspect(subclass.builder.package.get(), &versions, nullptr, subclass_owner) == UASSET_OK);
    const uasset_external_actor_inspection_info subclass_info = get_info(subclass_owner);
    CHECK(subclass_info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE);
    CHECK(subclass_info.ancestry_class_conflicts_metadata_class == 0U);
    CHECK(subclass_info.ancestry_class_conflicts_descriptor_base_class == 0U);
    CHECK(subclass_info.ancestry_class_conflicts_descriptor_native_class == 0U);
    CHECK(subclass_info.metadata_class_conflicts_descriptor_native_class == 0U);
}

void test_versions_errors_and_validation(bool swapped) {
    ActorPackageFixture fixture(swapped);
    CHECK(fixture.initialize(GActorPackagePath));
    CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_1",
                           ActorFieldsSpec{}) != UINT32_MAX);
    add_descriptor_tags(
        fixture.builder,
        make_descriptor_payload(fixture.builder, make_descriptor_spec(fixture.builder)));
    const std::int32_t missing_class =
        fixture.builder.add_class_import("/Game/Missing", "MissingActor");
    CHECK(add_plain_export(fixture.builder, missing_class, "Unresolved_0") != UINT32_MAX);
    {
        uasset_world_partition_versions versions = descriptor_versions();
        versions.has_ue5_main = 0U;
        uasset_external_actor_inspection* sentinel =
            reinterpret_cast<uasset_external_actor_inspection*>(static_cast<std::uintptr_t>(1U));
        uasset_error error{};
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_inspect_external_actor_package(
                  fixture.builder.package.get(), &versions, nullptr, &sentinel, &error) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(sentinel ==
              reinterpret_cast<uasset_external_actor_inspection*>(static_cast<std::uintptr_t>(1U)));
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION && error.no_output == 1U);
    }
    {
        uasset_world_partition_versions versions = descriptor_versions();
        versions.fortnite_main = -1;
        uasset_external_actor_inspection* out = nullptr;
        CHECK(uasset_package_inspect_external_actor_package(fixture.builder.package.get(),
                                                            &versions, nullptr, &out, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(out == nullptr);
    }
    {
        uasset_world_partition_versions versions = descriptor_versions();
        versions.struct_size = 4U;
        uasset_external_actor_inspection* out = nullptr;
        CHECK(uasset_package_inspect_external_actor_package(fixture.builder.package.get(),
                                                            &versions, nullptr, &out, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(out == nullptr);
    }
    {
        uasset_external_actor_inspection* out = nullptr;
        CHECK(uasset_package_inspect_external_actor_package(
                  nullptr, nullptr, nullptr, &out, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_inspect_external_actor_package(fixture.builder.package.get(), nullptr,
                                                            nullptr, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_external_actor_inspection_release(nullptr);
    }
    {
        const uasset_world_partition_versions versions = descriptor_versions();
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        uasset_string label{};
        uasset_external_actor_inspection_info info{};
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = sizeof(info) - 1U;
        const uasset_external_actor_inspection_info sentinel = info;
        CHECK(uasset_external_actor_inspection_get_info(owner.value, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
        uasset_external_actor_candidate_info candidate{};
        std::memset(&candidate, 0x5A, sizeof(candidate));
        candidate.struct_size = sizeof(candidate);
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(owner.value, 0U, &candidate,
                                                                        nullptr) == UASSET_OK);
        CHECK(candidate.struct_size == sizeof(candidate));
        candidate.struct_size = sizeof(candidate) - 1U;
        const uasset_external_actor_candidate_info small_candidate_sentinel = candidate;
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(
                  owner.value, 0U, &candidate, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&candidate, &small_candidate_sentinel, sizeof(candidate)) == 0);
        CHECK(uasset_external_actor_inspection_get_actor_identity(owner.value, nullptr, nullptr,
                                                                  nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_class_evidence(owner.value, nullptr, nullptr,
                                                                  nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_info(nullptr, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_package_name(owner.value, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_unresolved_candidate_count(nullptr) == 0U);

        // Aliased multi-string destinations are rejected before allocation and remain unchanged.
        uasset_string aliased{};
        const uasset_string aliased_sentinel = aliased;
        CHECK(uasset_external_actor_inspection_get_actor_identity(owner.value, &aliased, &aliased,
                                                                  nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(aliased.data == aliased_sentinel.data && aliased.length == aliased_sentinel.length);
        CHECK(uasset_external_actor_inspection_get_actor_identity(owner.value, &aliased, nullptr,
                                                                  &aliased, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(aliased.data == aliased_sentinel.data && aliased.length == aliased_sentinel.length);
        CHECK(uasset_external_actor_inspection_get_class_evidence(owner.value, &aliased, &aliased,
                                                                  nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(aliased.data == aliased_sentinel.data && aliased.length == aliased_sentinel.length);
        CHECK(uasset_external_actor_inspection_get_class_evidence(owner.value, nullptr, &aliased,
                                                                  &aliased, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(aliased.data == aliased_sentinel.data && aliased.length == aliased_sentinel.length);

        // Zero struct_size is accepted for fixed info and candidate records.
        info.struct_size = 0U;
        CHECK(uasset_external_actor_inspection_get_info(owner.value, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.reserved[0] == 0U &&
              info.reserved[1] == 0U && info.reserved[2] == 0U);
        candidate.struct_size = 0U;
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(owner.value, 0U, &candidate,
                                                                        nullptr) == UASSET_OK);
        CHECK(candidate.struct_size == sizeof(candidate));
        uasset_external_actor_candidate_info extra{};
        extra.struct_size = sizeof(extra);
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(
                  owner.value, 1U, &extra, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_unresolved_candidate(
                  nullptr, 0U, &candidate, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_descriptor(owner.value, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_actor_fields(owner.value, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_actor_label(nullptr, &label, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_external_actor_inspection_get_package_name(owner.value, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_malformed_reflected_fields_and_descriptor_paths(bool swapped) {
    {
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        const std::uint32_t int_property = ensure_name(fixture.builder, "IntProperty");
        const std::uint32_t root_component = ensure_name(fixture.builder, "RootComponent");
        Bytes bad_tags;
        world_scene_fixture::put_leaf_tag(bad_tags, root_component, int_property, swapped,
                                          Bytes{1U, 0U, 0U, 0U});
        world_scene_fixture::put_none_tag(bad_tags, swapped);
        CHECK(fixture.builder.add_tagged_export(fixture.actor_class_ref, "Actor_1", 0, bad_tags,
                                                {}) != UINT32_MAX);
        uasset_external_actor_inspection* sentinel =
            reinterpret_cast<uasset_external_actor_inspection*>(static_cast<std::uintptr_t>(1U));
        uasset_error error{};
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_inspect_external_actor_package(fixture.builder.package.get(), nullptr,
                                                            nullptr, &sentinel, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(sentinel ==
              reinterpret_cast<uasset_external_actor_inspection*>(static_cast<std::uintptr_t>(1U)));
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY && error.no_output == 1U);
    }
    {
        // Descriptor BaseClass references an out-of-range name index.
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_1",
                               ActorFieldsSpec{}) != UINT32_MAX);
        DescriptorSpec spec = make_descriptor_spec(fixture.builder);
        const std::uint32_t base_name_index = spec.base_class_asset;
        add_descriptor_tags(fixture.builder, make_descriptor_payload(fixture.builder, spec));
        // Decoder name validation succeeds; later evidence resolution fails on empty text.
        fixture.builder.package->package.names.entries()[base_name_index].name =
            libuasset::FString{};
        const uasset_world_partition_versions versions = descriptor_versions();
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED);
        CHECK((info.descriptor_blockers &
               UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA) != 0U);
        CHECK(info.has_descriptor_base_class == 0U);
        const uasset_wp_actor_descriptor* descriptor =
            reinterpret_cast<const uasset_wp_actor_descriptor*>(1);
        CHECK(uasset_external_actor_inspection_get_descriptor(owner.value, &descriptor, nullptr) ==
              UASSET_OK);
        CHECK(descriptor == nullptr);
    }
    {
        // Descriptor NativeClass evidence resolves to empty name text.
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        CHECK(add_actor_export(fixture.builder, fixture.actor_class_ref, "Actor_1",
                               ActorFieldsSpec{}) != UINT32_MAX);
        DescriptorSpec spec = make_descriptor_spec(fixture.builder);
        const std::uint32_t native_name_index = spec.native_class_asset;
        add_descriptor_tags(fixture.builder, make_descriptor_payload(fixture.builder, spec));
        fixture.builder.package->package.names.entries()[native_name_index].name =
            libuasset::FString{};
        const uasset_world_partition_versions versions = descriptor_versions();
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), &versions, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.descriptor_state == UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED);
        CHECK((info.descriptor_blockers &
               UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA) != 0U);
        CHECK(info.has_descriptor_native_class == 0U);
    }
}

void test_export_kind_does_not_prove_actor_instance(bool swapped) {
    // A BlueprintGeneratedClass export with Actor super is a class object, not an actor instance.
    {
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GActorPackagePath));
        const std::int32_t actor_class = builder.add_engine_class_import("Actor");
        const std::uint32_t bp_index =
            add_blueprint_class_export(builder, "BP_ClassOnly", actor_class);
        CHECK(bp_index != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.proved_actor_count == 0U && info.unique_actor_export_index == UINT32_MAX);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
        CHECK(info.export_count == 1U && info.proved_non_actor_count == 0U &&
              info.unresolved_candidate_count == 1U);
    }
    {
        PackageBuilder builder(swapped);
        CHECK(world_scene_fixture::set_package_name(builder.package.get(), GObjectPackagePath));
        const std::int32_t actor_class = builder.add_engine_class_import("Actor");
        CHECK(add_blueprint_class_export(builder, "BP_ClassOnly", actor_class) != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
        CHECK(info.proved_actor_count == 0U && info.unique_actor_export_index == UINT32_MAX &&
              info.unresolved_candidate_count == 1U);
    }
    {
        // Local UClass export whose super chain reaches Actor is not an actor instance.
        ActorPackageFixture fixture(swapped);
        CHECK(fixture.initialize(GActorPackagePath));
        const std::uint32_t class_export =
            fixture.builder.add_class_export("LocalActorSubclass", fixture.actor_class_ref);
        CHECK(class_export != UINT32_MAX);
        InspectionOwner owner;
        CHECK(inspect(fixture.builder.package.get(), nullptr, nullptr, owner) == UASSET_OK);
        const uasset_external_actor_inspection_info info = get_info(owner);
        CHECK(info.proved_actor_count == 0U && info.unique_actor_export_index == UINT32_MAX);
        CHECK(info.package_state == UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_external_actor_package_decoded(is_swapped);
        test_non_actor_external_objects_and_paths(is_swapped);
        test_unresolved_and_context(is_swapped);
        test_contradictions(is_swapped);
        test_descriptor_states_and_label(is_swapped);
        test_guid_and_class_conflicts(is_swapped);
        test_versions_errors_and_validation(is_swapped);
        test_malformed_reflected_fields_and_descriptor_paths(is_swapped);
        test_export_kind_does_not_prove_actor_instance(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
