// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_class_ancestry.h>
#include <libuasset/advanced/world/world_external_actor.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "support/world/class_ancestry_fixture.h"
#include "support/world/world_external_actor_fixture.h"
#include "support/world/world_scene_attachment_fixture.h"
#include "support/world/world_scene_fixture.h"
#include "support/world/world_semantics_context_fixture.h"
// The scene fixtures define their own CHECK macro; select the allocation harness one.
#undef CHECK
#include "support/world/world_allocation_sweep_support.h"

using world_allocation::check_zero_alloc;
using world_allocation::NoopCleanup;
using world_allocation::sweep_checked_case_with;

namespace {

using world_scene_attachment_test::child_spec;
using world_scene_attachment_test::Context;
using world_scene_attachment_test::parent_spec;
using world_scene_attachment_test::root_spec;
using world_scene_attachment_test::ScenePackage;
using world_scene_fixture::Bytes;
using world_scene_fixture::PackageBuilder;
using world_scene_semantics_test::add_engine_classes;
using world_scene_semantics_test::add_world_names;
using world_scene_semantics_test::EngineClasses;
using world_scene_semantics_test::WorldNames;
using world_semantics_context_test::add_context_package;
using world_semantics_context_test::add_local_class;
using world_semantics_context_test::ContextOwner;
using world_semantics_context_test::create_context;
using world_semantics_context_test::export_ref;
using world_semantics_context_test::set_package_path;

constexpr const char* GActorPath = "/Script/Engine.Actor";
constexpr const char* GExtPath = "/Game/Ext";
constexpr const char* GActorPackagePath =
    "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* GActorObjectPath =
    "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7.Actor_1";

bool string_equals(const uasset_string& text, std::string_view expected) {
    return text.length == expected.size() &&
           (expected.empty() ||
            (text.data != nullptr && std::memcmp(text.data, expected.data(), text.length) == 0));
}

bool same_string(const uasset_string& left, const uasset_string& right) {
    return left.length == right.length &&
           (left.length == 0U || (left.data != nullptr && right.data != nullptr &&
                                  std::memcmp(left.data, right.data, left.length) == 0));
}

/**
 * Invokes an allocation-free string getter twice under zero-allocation checks.
 *
 * The first call validates the expected text; the second call verifies the
 * handle state is unchanged and returns identical text. Both owned result
 * buffers are released before the live-allocation count is checked.
 */
template <typename Getter>
void check_string_getter(const char* label, std::string_view expected, Getter getter) {
    check_zero_alloc(label, [expected, getter](uasset_error* error) {
        uasset_string first{};
        const uasset_status status = getter(&first, error);
        CHECK(status == UASSET_OK);
        if (status == UASSET_OK) {
            CHECK(string_equals(first, expected));
            uasset_string second{};
            uasset_error second_error{};
            const uasset_status second_status = getter(&second, &second_error);
            CHECK(second_status == UASSET_OK);
            CHECK(second_error.code == UASSET_OK);
            CHECK(same_string(first, second));
            CHECK(string_equals(second, expected));
            uasset_string_release(&second);
        }
        uasset_string_release(&first);
        return status;
    });
}

/** Adds a Level export carrying a reflected Actors object-reference array. */
std::uint32_t add_actors_level(PackageBuilder& builder, const WorldNames& names,
                               std::int32_t level_class, const std::vector<std::int32_t>& refs,
                               const char* object_name) {
    Bytes tags;
    Bytes array;
    world_scene_fixture::put_object_ref_array(array, refs, builder.swapped);
    world_scene_fixture::put_array_tag(tags, names.actors, names.array_property,
                                       names.object_property, array, builder.swapped);
    world_scene_fixture::put_none_tag(tags, builder.swapped);
    return builder.add_tagged_export(level_class, object_name, 0, tags);
}

struct AncestryFixture {
    class_ancestry_fixture::Fixture local;
    std::int32_t actor_import = 0;
    std::uint32_t derived_class = UINT32_MAX;

    bool valid() const noexcept {
        return local.package != nullptr && derived_class != UINT32_MAX;
    }
};

AncestryFixture make_ancestry_fixture() {
    AncestryFixture fixture;
    fixture.local = class_ancestry_fixture::create_fixture(false, "/Game/Ancestry");
    if (fixture.local.package == nullptr) {
        return fixture;
    }
    if (!class_ancestry_fixture::add_object_import(fixture.local, "/Script/Engine", "Actor", false,
                                                   fixture.actor_import)) {
        return AncestryFixture{};
    }
    if (!class_ancestry_fixture::add_uclass_export(fixture.local, "DerivedActor",
                                                   fixture.actor_import, fixture.actor_import,
                                                   fixture.derived_class)) {
        return AncestryFixture{};
    }
    return fixture;
}

void test_swept_ancestry(const AncestryFixture& fixture) {
    struct AncestryInfoOutput {
        uasset_class_ancestry_info info{};
    };
    sweep_checked_case_with<AncestryInfoOutput>(
        "uasset_package_resolve_class_ancestry", AncestryInfoOutput{},
        [&fixture](AncestryInfoOutput& outputs, uasset_error* error) {
            return uasset_package_resolve_class_ancestry(fixture.local.package.get(),
                                                         fixture.actor_import, GActorPath, nullptr,
                                                         &outputs.info, error);
        },
        [](const AncestryInfoOutput& outputs) {
            CHECK(outputs.info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE &&
                  outputs.info.reason == UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH);
        },
        NoopCleanup{});

    sweep_checked_case_with<AncestryInfoOutput>(
        "uasset_package_resolve_export_class_ancestry", AncestryInfoOutput{},
        [&fixture](AncestryInfoOutput& outputs, uasset_error* error) {
            return uasset_package_resolve_export_class_ancestry(fixture.local.package.get(),
                                                                fixture.derived_class, GActorPath,
                                                                nullptr, &outputs.info, error);
        },
        [](const AncestryInfoOutput& outputs) {
            CHECK(outputs.info.state == UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE &&
                  outputs.info.depth == 1U);
        },
        NoopCleanup{});
}

/** Context-aware world ownership and membership fixture. */
struct ContextSemanticsFixture {
    PackageBuilder external{false};
    PackageBuilder local{false};
    ContextOwner context;
    WorldNames names{};
    EngineClasses engine{};
    std::uint32_t level_export = UINT32_MAX;
    std::uint32_t actor_export = UINT32_MAX;
    std::uint32_t component_export = UINT32_MAX;
    std::uint32_t scene_export = UINT32_MAX;

    bool valid() const noexcept {
        return external.package != nullptr && local.package != nullptr &&
               context.context != nullptr && level_export != UINT32_MAX &&
               actor_export != UINT32_MAX && component_export != UINT32_MAX &&
               scene_export != UINT32_MAX;
    }
};

ContextSemanticsFixture make_context_semantics_fixture() {
    ContextSemanticsFixture fixture;
    set_package_path(fixture.external, GExtPath);
    std::int32_t ext_actor = fixture.external.add_class_import("/Script/Engine", "Actor");
    const std::uint32_t ext_actor_class =
        add_local_class(fixture.external, "ExternalActor", ext_actor, ext_actor);
    if (ext_actor_class == UINT32_MAX) {
        return fixture;
    }

    fixture.names = add_world_names(fixture.local);
    fixture.engine = add_engine_classes(fixture.local);
    std::int32_t imported_actor = fixture.local.add_class_import(GExtPath, "ExternalActor");
    const std::uint32_t local_actor_class =
        add_local_class(fixture.local, "DerivedActor", imported_actor, imported_actor);
    const std::uint32_t local_level_class =
        add_local_class(fixture.local, "DerivedLevel", fixture.engine.level, fixture.engine.level);
    const std::uint32_t local_component_class =
        add_local_class(fixture.local, "DerivedActorComponent", fixture.engine.actor_component,
                        fixture.engine.actor_component);
    const std::uint32_t local_scene_class =
        add_local_class(fixture.local, "DerivedSceneComponent", fixture.engine.scene_component,
                        fixture.engine.scene_component);
    if (local_actor_class == UINT32_MAX || local_level_class == UINT32_MAX ||
        local_component_class == UINT32_MAX || local_scene_class == UINT32_MAX) {
        return fixture;
    }

    fixture.level_export = add_actors_level(
        fixture.local, fixture.names, export_ref(local_level_class), {}, "DerivedLevelExport");
    if (fixture.level_export == UINT32_MAX) {
        return fixture;
    }
    fixture.actor_export = fixture.local.add_tagged_export(
        export_ref(local_actor_class), "DerivedActorExport", export_ref(fixture.level_export), {});
    fixture.scene_export = fixture.local.add_tagged_export(
        export_ref(local_scene_class), "DerivedRootScene", export_ref(fixture.actor_export), {});
    fixture.component_export =
        fixture.local.add_tagged_export(export_ref(local_component_class), "DerivedComponent",
                                        export_ref(fixture.actor_export), {});
    // The Actor's RootComponent points at its owned SceneComponent.
    Bytes actor_tags;
    world_scene_fixture::put_object_tag(actor_tags, fixture.names.root_component,
                                        fixture.names.object_property,
                                        export_ref(fixture.scene_export), fixture.local.swapped);
    world_scene_fixture::put_none_tag(actor_tags, fixture.local.swapped);
    fixture.actor_export =
        fixture.local.add_tagged_export(export_ref(local_actor_class), "OwnedActorExport",
                                        export_ref(fixture.level_export), actor_tags);
    fixture.local.package->package.exports.entries()[fixture.scene_export].outer_index =
        export_ref(fixture.actor_export);
    fixture.local.package->package.exports.entries()[fixture.component_export].outer_index =
        export_ref(fixture.actor_export);

    if (!create_context(fixture.context) ||
        !add_context_package(fixture.context, GExtPath, fixture.external.package.get())) {
        return ContextSemanticsFixture{};
    }
    return fixture;
}

void test_swept_context_queries(const ContextSemanticsFixture& fixture) {
    {
        struct ContainmentOutput {
            uasset_actor_containment_info info{};
        };
        sweep_checked_case_with<ContainmentOutput>(
            "uasset_package_query_actor_containment_with_context", ContainmentOutput{},
            [&fixture](ContainmentOutput& outputs, uasset_error* error) {
                return uasset_package_query_actor_containment_with_context(
                    fixture.local.package.get(), fixture.actor_export, fixture.context.context,
                    &outputs.info, error);
            },
            [&fixture](const ContainmentOutput& outputs) {
                CHECK(outputs.info.state == UASSET_ACTOR_CONTAINMENT_LOCAL_LEVEL &&
                      outputs.info.outer_export_index == fixture.level_export);
            },
            NoopCleanup{});
    }
    {
        struct OwnerOutput {
            uasset_component_owner_info info{};
        };
        sweep_checked_case_with<OwnerOutput>(
            "uasset_package_query_component_owner_with_context", OwnerOutput{},
            [&fixture](OwnerOutput& outputs, uasset_error* error) {
                return uasset_package_query_component_owner_with_context(
                    fixture.local.package.get(), fixture.component_export, fixture.context.context,
                    &outputs.info, error);
            },
            [&fixture](const OwnerOutput& outputs) {
                CHECK(outputs.info.state == UASSET_COMPONENT_OWNER_LOCAL_ACTOR &&
                      outputs.info.actor_export_index == fixture.actor_export);
            },
            NoopCleanup{});
    }
    {
        struct RootOutput {
            uasset_actor_root_info info{};
        };
        sweep_checked_case_with<RootOutput>(
            "uasset_package_resolve_actor_root_component_with_context", RootOutput{},
            [&fixture](RootOutput& outputs, uasset_error* error) {
                return uasset_package_resolve_actor_root_component_with_context(
                    fixture.local.package.get(), fixture.actor_export, fixture.context.context,
                    &outputs.info, error);
            },
            [&fixture](const RootOutput& outputs) {
                CHECK(outputs.info.state == UASSET_ACTOR_ROOT_CONFIRMED &&
                      outputs.info.root_export_index == fixture.scene_export);
            },
            NoopCleanup{});
    }
    {
        struct LevelActorsOutput {
            uasset_level_actor_list* list = nullptr;
        };
        sweep_checked_case_with<LevelActorsOutput>(
            "uasset_package_decode_level_reflected_actors_with_context", LevelActorsOutput{},
            [&fixture](LevelActorsOutput& outputs, uasset_error* error) {
                return uasset_package_decode_level_reflected_actors_with_context(
                    fixture.local.package.get(), fixture.level_export, fixture.context.context,
                    &outputs.list, error);
            },
            [](const LevelActorsOutput& outputs) { CHECK(outputs.list != nullptr); },
            [](LevelActorsOutput& outputs) { uasset_level_actor_list_release(outputs.list); });
    }
    {
        struct MembershipOutput {
            uasset_level_actor_membership_info info{};
        };
        sweep_checked_case_with<MembershipOutput>(
            "uasset_package_query_level_actor_membership", MembershipOutput{},
            [&fixture](MembershipOutput& outputs, uasset_error* error) {
                return uasset_package_query_level_actor_membership(
                    fixture.local.package.get(), fixture.level_export, fixture.context.context,
                    &outputs.info, error);
            },
            [](const MembershipOutput& outputs) {
                CHECK(outputs.info.reflected_state == UASSET_LEVEL_ACTOR_LIST_STORED);
            },
            NoopCleanup{});
    }
}

/** Local scene fixture used for attachment and context transform sweeps. */
struct AttachmentSweepFixture {
    ScenePackage local{false, "/Game/LocalAttach"};
    ScenePackage external{false, "/Game/ExtAttach"};
    std::uint32_t root = UINT32_MAX;
    std::uint32_t child = UINT32_MAX;

    bool valid() const noexcept {
        return local.valid() && external.valid() && root != UINT32_MAX && child != UINT32_MAX;
    }
};

AttachmentSweepFixture make_attachment_fixture() {
    AttachmentSweepFixture fixture;
    if (!fixture.local.valid() || !fixture.external.valid()) {
        return AttachmentSweepFixture{};
    }
    fixture.root = fixture.local.add_scene("LocalParent", parent_spec());
    if (fixture.root == UINT32_MAX) {
        return AttachmentSweepFixture{};
    }
    fixture.child = fixture.local.add_scene(
        "LocalChild", child_spec(static_cast<std::int32_t>(fixture.root) + 1));
    if (fixture.child == UINT32_MAX) {
        return AttachmentSweepFixture{};
    }
    return fixture;
}

void test_swept_attachment_and_transform(const AttachmentSweepFixture& fixture) {
    struct ChainOutput {
        uasset_scene_attachment_chain* chain = nullptr;
    };
    // Build a live chain once for the getter sweeps.
    uasset_scene_attachment_chain* live_chain = nullptr;
    if (uasset_package_query_scene_component_attachment_chain(
            fixture.local.handle(), fixture.child, nullptr, &live_chain, nullptr) != UASSET_OK) {
        CHECK(false);
        return;
    }
    sweep_checked_case_with<ChainOutput>(
        "uasset_package_query_scene_component_attachment_chain", ChainOutput{},
        [&fixture](ChainOutput& outputs, uasset_error* error) {
            return uasset_package_query_scene_component_attachment_chain(
                fixture.local.handle(), fixture.child, nullptr, &outputs.chain, error);
        },
        [](const ChainOutput& outputs) { CHECK(outputs.chain != nullptr); },
        [](ChainOutput& outputs) { uasset_scene_attachment_chain_release(outputs.chain); });

    check_string_getter("uasset_scene_attachment_chain_get_edge_socket_name", "None",
                        [live_chain](uasset_string* out, uasset_error* error) {
                            return uasset_scene_attachment_chain_get_edge_socket_name(
                                live_chain, 0U, out, error);
                        });

    check_string_getter("uasset_scene_attachment_chain_get_edge_parent_package_path",
                        "/Game/LocalAttach", [live_chain](uasset_string* out, uasset_error* error) {
                            return uasset_scene_attachment_chain_get_edge_parent_package_path(
                                live_chain, 0U, out, error);
                        });

    check_string_getter("uasset_scene_attachment_chain_get_edge_parent_object_path",
                        "/Game/LocalAttach.LocalParent",
                        [live_chain](uasset_string* out, uasset_error* error) {
                            return uasset_scene_attachment_chain_get_edge_parent_object_path(
                                live_chain, 0U, out, error);
                        });

    struct TransformResultOutput {
        uasset_scene_component_world_transform_result* result = nullptr;
    };
    uasset_scene_component_world_transform_result* live_result = nullptr;
    if (uasset_package_resolve_scene_component_world_transform_with_context(
            fixture.local.handle(), fixture.child, nullptr, nullptr, 0U, &live_result, nullptr) !=
        UASSET_OK) {
        CHECK(false);
        uasset_scene_attachment_chain_release(live_chain);
        return;
    }
    sweep_checked_case_with<TransformResultOutput>(
        "uasset_package_resolve_scene_component_world_transform_with_context",
        TransformResultOutput{},
        [&fixture](TransformResultOutput& outputs, uasset_error* error) {
            return uasset_package_resolve_scene_component_world_transform_with_context(
                fixture.local.handle(), fixture.child, nullptr, nullptr, 0U, &outputs.result,
                error);
        },
        [](const TransformResultOutput& outputs) { CHECK(outputs.result != nullptr); },
        [](TransformResultOutput& outputs) {
            uasset_scene_component_world_transform_result_release(outputs.result);
        });

    check_string_getter("uasset_scene_component_world_transform_result_get_node_path",
                        "/Game/LocalAttach",
                        [live_result](uasset_string* out, uasset_error* error) {
                            return uasset_scene_component_world_transform_result_get_node_path(
                                live_result, 0U, out, error);
                        });

    check_zero_alloc("uasset_scene_component_world_transform_result_node_count",
                     [live_result](uasset_error* error) {
                         const uint32_t count =
                             uasset_scene_component_world_transform_result_node_count(live_result);
                         CHECK(count == 2U);
                         uasset_error_clear(error);
                         return UASSET_OK;
                     });

    // Allocation-free probes for the fixed-struct and pointer getters.
    check_zero_alloc("uasset_scene_attachment_chain_get_info", [live_chain](uasset_error* error) {
        uasset_scene_attachment_chain_info info{};
        return uasset_scene_attachment_chain_get_info(live_chain, &info, error);
    });
    check_zero_alloc("uasset_scene_attachment_chain_get_edge", [live_chain](uasset_error* error) {
        uasset_scene_attachment_edge_info info{};
        return uasset_scene_attachment_chain_get_edge(live_chain, 0U, &info, error);
    });
    check_zero_alloc("uasset_scene_component_world_transform_result_get_info",
                     [live_result](uasset_error* error) {
                         uasset_scene_component_world_transform_info info{};
                         return uasset_scene_component_world_transform_result_get_info(
                             live_result, &info, error);
                     });
    check_zero_alloc("uasset_scene_component_world_transform_result_get_node",
                     [live_result](uasset_error* error) {
                         uasset_scene_transform_node_info node{};
                         return uasset_scene_component_world_transform_result_get_node(
                             live_result, 0U, &node, error);
                     });
    check_zero_alloc("uasset_scene_component_world_transform_result_get_blocker_node",
                     [live_result](uasset_error* error) {
                         std::uint32_t blocker = 0U;
                         return uasset_scene_component_world_transform_result_get_blocker_node(
                             live_result, &blocker, error);
                     });

    uasset_scene_component_world_transform_result_release(live_result);
    uasset_scene_attachment_chain_release(live_chain);

    check_zero_alloc("uasset_scene_attachment_chain_release", [](uasset_error* error) {
        uasset_scene_attachment_chain_release(nullptr);
        uasset_error_clear(error);
        return UASSET_OK;
    });
    check_zero_alloc("uasset_scene_component_world_transform_result_release",
                     [](uasset_error* error) {
                         uasset_scene_component_world_transform_result_release(nullptr);
                         uasset_error_clear(error);
                         return UASSET_OK;
                     });
}

/** External actor inspection fixture with reflected fields and descriptor tags. */
struct ExternalActorSweepFixture {
    world_external_actor_fixture::ActorPackageFixture actor{false};
    world_semantics_context_test::ContextOwner context;
    uasset_world_partition_versions versions{};
    bool valid = false;
};

ExternalActorSweepFixture make_external_actor_fixture() {
    using namespace world_external_actor_fixture;
    ExternalActorSweepFixture fixture;
    fixture.versions = descriptor_versions();
    if (!fixture.actor.initialize(GActorPackagePath)) {
        return fixture;
    }
    ActorFieldsSpec fields;
    fields.include_actor_guid = true;
    fields.actor_guid[0] = 0x11111111U;
    fields.include_content_guid = true;
    fields.content_guid[0] = 0x55555555U;
    if (add_actor_export(fixture.actor.builder, fixture.actor.actor_class_ref, "Actor_1", fields) ==
        UINT32_MAX) {
        return fixture;
    }
    // Add one unresolved candidate so get_unresolved_candidate is exercisable.
    const std::int32_t missing_class =
        fixture.actor.builder.add_class_import("/Game/Missing", "MissingActor");
    if (add_plain_export(fixture.actor.builder, missing_class, "Other_0") == UINT32_MAX) {
        return fixture;
    }
    DescriptorSpec spec;
    spec.base_class_package = ensure_name(fixture.actor.builder, "/Game/Base");
    spec.base_class_asset = ensure_name(fixture.actor.builder, "BaseActor");
    spec.native_class_package = ensure_name(fixture.actor.builder, "/Script/Engine");
    spec.native_class_asset = ensure_name(fixture.actor.builder, "Actor");
    spec.label_name = ensure_name(fixture.actor.builder, "ActorLabelText");
    spec.hlod_package = ensure_name(fixture.actor.builder, "HLODPkg");
    spec.hlod_asset = ensure_name(fixture.actor.builder, "HLODAsset");
    spec.folder_path = ensure_name(fixture.actor.builder, "FolderA");
    const Bytes descriptor = make_descriptor_payload(fixture.actor.builder, spec);
    const std::vector<libuasset::Guid> keys = {libuasset::kFortniteMainBranchObjectVersionKey};
    const std::vector<std::int32_t> versions = {273};
    const std::string metadata = encode_metadata(keys, versions, descriptor);
    if (!add_registry_object(fixture.actor.builder, {{"ActorMetaDataClass", "/Game/Base.BaseActor"},
                                                     {"ActorMetaData", metadata.c_str()}})) {
        return fixture;
    }
    fixture.valid = true;
    return fixture;
}

void test_swept_external_actor(const ExternalActorSweepFixture& fixture) {
    struct InspectionOutput {
        uasset_external_actor_inspection* inspection = nullptr;
    };
    sweep_checked_case_with<InspectionOutput>(
        "uasset_package_inspect_external_actor_package", InspectionOutput{},
        [&fixture](InspectionOutput& outputs, uasset_error* error) {
            return uasset_package_inspect_external_actor_package(
                fixture.actor.builder.package.get(), &fixture.versions, nullptr,
                &outputs.inspection, error);
        },
        [](const InspectionOutput& outputs) { CHECK(outputs.inspection != nullptr); },
        [](InspectionOutput& outputs) {
            uasset_external_actor_inspection_release(outputs.inspection);
        });

    uasset_external_actor_inspection* live = nullptr;
    if (uasset_package_inspect_external_actor_package(fixture.actor.builder.package.get(),
                                                      &fixture.versions, nullptr, &live,
                                                      nullptr) != UASSET_OK) {
        CHECK(false);
        return;
    }

    check_string_getter("uasset_external_actor_inspection_get_package_name", GActorPackagePath,
                        [live](uasset_string* out, uasset_error* error) {
                            return uasset_external_actor_inspection_get_package_name(live, out,
                                                                                     error);
                        });

    check_zero_alloc(
        "uasset_external_actor_inspection_get_actor_identity", [live](uasset_error* error) {
            uasset_string path{};
            uasset_string name{};
            uasset_string class_path{};
            const uasset_status status = uasset_external_actor_inspection_get_actor_identity(
                live, &path, &name, &class_path, error);
            CHECK(status == UASSET_OK);
            if (status == UASSET_OK) {
                CHECK(string_equals(path, GActorObjectPath));
                CHECK(string_equals(name, "Actor_1"));
                CHECK(string_equals(class_path, "/Script/Engine.Actor"));
                uasset_string again_path{};
                uasset_string again_name{};
                uasset_string again_class_path{};
                uasset_error again_error{};
                const uasset_status again_status =
                    uasset_external_actor_inspection_get_actor_identity(
                        live, &again_path, &again_name, &again_class_path, &again_error);
                CHECK(again_status == UASSET_OK);
                CHECK(again_error.code == UASSET_OK);
                CHECK(same_string(path, again_path));
                CHECK(same_string(name, again_name));
                CHECK(same_string(class_path, again_class_path));
                uasset_string_release(&again_path);
                uasset_string_release(&again_name);
                uasset_string_release(&again_class_path);
            }
            uasset_string_release(&path);
            uasset_string_release(&name);
            uasset_string_release(&class_path);
            return status;
        });

    check_zero_alloc(
        "uasset_external_actor_inspection_get_class_evidence", [live](uasset_error* error) {
            uasset_string metadata{};
            uasset_string base{};
            uasset_string native{};
            const uasset_status status = uasset_external_actor_inspection_get_class_evidence(
                live, &metadata, &base, &native, error);
            CHECK(status == UASSET_OK);
            if (status == UASSET_OK) {
                CHECK(string_equals(metadata, "/Game/Base.BaseActor"));
                CHECK(string_equals(base, "/Game/Base.BaseActor"));
                CHECK(string_equals(native, "/Script/Engine.Actor"));
                uasset_string again_metadata{};
                uasset_string again_base{};
                uasset_string again_native{};
                uasset_error again_error{};
                const uasset_status again_status =
                    uasset_external_actor_inspection_get_class_evidence(
                        live, &again_metadata, &again_base, &again_native, &again_error);
                CHECK(again_status == UASSET_OK);
                CHECK(again_error.code == UASSET_OK);
                CHECK(same_string(metadata, again_metadata));
                CHECK(same_string(base, again_base));
                CHECK(same_string(native, again_native));
                uasset_string_release(&again_metadata);
                uasset_string_release(&again_base);
                uasset_string_release(&again_native);
            }
            uasset_string_release(&metadata);
            uasset_string_release(&base);
            uasset_string_release(&native);
            return status;
        });

    check_string_getter("uasset_external_actor_inspection_get_actor_label", "ActorLabelText",
                        [live](uasset_string* out, uasset_error* error) {
                            return uasset_external_actor_inspection_get_actor_label(live, out,
                                                                                    error);
                        });

    check_zero_alloc("uasset_external_actor_inspection_unresolved_candidate_count",
                     [live](uasset_error* error) {
                         const uint32_t count =
                             uasset_external_actor_inspection_unresolved_candidate_count(live);
                         CHECK(count > 0U);
                         uasset_error_clear(error);
                         return UASSET_OK;
                     });

    check_zero_alloc("uasset_external_actor_inspection_get_info", [live](uasset_error* error) {
        uasset_external_actor_inspection_info info{};
        return uasset_external_actor_inspection_get_info(live, &info, error);
    });
    check_zero_alloc("uasset_external_actor_inspection_get_unresolved_candidate",
                     [live](uasset_error* error) {
                         uasset_external_actor_candidate_info candidate{};
                         return uasset_external_actor_inspection_get_unresolved_candidate(
                             live, 0U, &candidate, error);
                     });
    check_zero_alloc(
        "uasset_external_actor_inspection_get_descriptor", [live](uasset_error* error) {
            const uasset_wp_actor_descriptor* descriptor = nullptr;
            return uasset_external_actor_inspection_get_descriptor(live, &descriptor, error);
        });
    check_zero_alloc(
        "uasset_external_actor_inspection_get_actor_fields", [live](uasset_error* error) {
            const uasset_actor_fields* fields = nullptr;
            return uasset_external_actor_inspection_get_actor_fields(live, &fields, error);
        });

    uasset_external_actor_inspection_release(live);

    check_zero_alloc("uasset_external_actor_inspection_release", [](uasset_error* error) {
        uasset_external_actor_inspection_release(nullptr);
        uasset_error_clear(error);
        return UASSET_OK;
    });
}

} // namespace

int main() {
    const AncestryFixture ancestry = make_ancestry_fixture();
    CHECK(ancestry.valid());
    if (ancestry.valid()) {
        test_swept_ancestry(ancestry);
    }

    const ContextSemanticsFixture semantics = make_context_semantics_fixture();
    CHECK(semantics.valid());
    if (semantics.valid()) {
        test_swept_context_queries(semantics);
    }

    const AttachmentSweepFixture attachment = make_attachment_fixture();
    CHECK(attachment.valid());
    if (attachment.valid()) {
        test_swept_attachment_and_transform(attachment);
    }

    const ExternalActorSweepFixture external = make_external_actor_fixture();
    CHECK(external.valid);
    if (external.valid) {
        test_swept_external_actor(external);
    }

    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_context_semantics_sweeps_tests\n");
        return 0;
    }
    return 1;
}
