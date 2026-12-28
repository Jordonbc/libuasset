// SPDX-License-Identifier: MPL-2.0

#include "support/world/world_scene_attachment_fixture.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

namespace {

using namespace world_scene_attachment_test;
using world_scene_semantics_test::check;
using world_scene_semantics_test::near;

uasset_scene_component_world_transform_result* unchanged_handle() {
    return reinterpret_cast<uasset_scene_component_world_transform_result*>(
        static_cast<std::uintptr_t>(0x1234));
}

uasset_scene_attachment_chain_info query_info(const uasset_scene_attachment_chain* chain) {
    uasset_scene_attachment_chain_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_scene_attachment_chain_get_info(chain, &info, nullptr) == UASSET_OK);
    return info;
}

uasset_scene_attachment_edge_info edge_info(const uasset_scene_attachment_chain* chain,
                                            std::uint32_t index) {
    uasset_scene_attachment_edge_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_scene_attachment_chain_get_edge(chain, index, &info, nullptr) == UASSET_OK);
    return info;
}

std::string edge_socket(const uasset_scene_attachment_chain* chain, std::uint32_t index) {
    uasset_string text{};
    CHECK(uasset_scene_attachment_chain_get_edge_socket_name(chain, index, &text, nullptr) ==
          UASSET_OK);
    std::string result(text.data == nullptr ? "" : text.data, text.length);
    uasset_string_release(&text);
    return result;
}

std::string edge_parent_path(const uasset_scene_attachment_chain* chain, std::uint32_t index) {
    uasset_string text{};
    CHECK(uasset_scene_attachment_chain_get_edge_parent_package_path(chain, index, &text,
                                                                     nullptr) == UASSET_OK);
    std::string result(text.data == nullptr ? "" : text.data, text.length);
    uasset_string_release(&text);
    return result;
}

std::string edge_parent_object_path(const uasset_scene_attachment_chain* chain,
                                    std::uint32_t index) {
    uasset_string text{};
    CHECK(uasset_scene_attachment_chain_get_edge_parent_object_path(chain, index, &text, nullptr) ==
          UASSET_OK);
    std::string result(text.data == nullptr ? "" : text.data, text.length);
    uasset_string_release(&text);
    return result;
}

uasset_scene_component_world_transform_info
result_info(const uasset_scene_component_world_transform_result* result) {
    uasset_scene_component_world_transform_info info;
    std::memset(&info, 0x5A, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_scene_component_world_transform_result_get_info(result, &info, nullptr) ==
          UASSET_OK);
    return info;
}

std::string node_path(const uasset_scene_component_world_transform_result* result,
                      std::uint32_t index) {
    uasset_string text{};
    CHECK(uasset_scene_component_world_transform_result_get_node_path(result, index, &text,
                                                                      nullptr) == UASSET_OK);
    std::string value(text.data == nullptr ? "" : text.data, text.length);
    uasset_string_release(&text);
    return value;
}

std::uint32_t blocker_node(const uasset_scene_component_world_transform_result* result) {
    std::uint32_t index = 0U;
    CHECK(uasset_scene_component_world_transform_result_get_blocker_node(result, &index, nullptr) ==
          UASSET_OK);
    return index;
}

void test_attachment_local_states(bool swapped) {
    ScenePackage local(swapped, "/Game/LocalAttach");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const std::uint32_t root = local.add_scene("LocalParent", parent_spec());
    CHECK(root != UINT32_MAX);
    const std::int32_t local_parent_ref = static_cast<std::int32_t>(root) + 1;
    SceneFieldsSpec child_fields = child_spec(local_parent_ref);
    const std::uint32_t child = local.add_scene("LocalChild", child_fields);
    CHECK(child != UINT32_MAX);

    uasset_scene_attachment_chain* chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local.handle(), child, nullptr,
                                                                &chain, nullptr) == UASSET_OK);
    CHECK(chain != nullptr);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.struct_size == sizeof(info));
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_EXPLICIT_NULL_ROOT);
        CHECK(info.edge_count == 2U);
        CHECK(info.start_export_index == child);
        CHECK(info.start_package_id == 0U);
        CHECK(info.start_package == local.handle());

        const uasset_scene_attachment_edge_info first = edge_info(chain, 0U);
        CHECK(first.state == UASSET_SCENE_ATTACHMENT_CONFIRMED);
        CHECK(first.reason == UASSET_SCENE_ATTACHMENT_REASON_CONFIRMED_SCENE_COMPONENT);
        CHECK(first.parent_tag_state == UASSET_SCENE_FIELD_PRESENT);
        CHECK(first.parent_ref_kind == UASSET_REFERENCE_EXPORT);
        CHECK(first.parent_ref == local_parent_ref);
        CHECK(first.child_export_index == child);
        CHECK(first.parent_export_index == root);
        CHECK(first.child_package_id == 0U && first.child_package == local.handle());
        CHECK(first.parent_package_id == 0U && first.parent_package == local.handle());
        CHECK(first.socket_state == UASSET_SCENE_FIELD_PRESENT);
        CHECK(first.socket_is_none == 1U && first.parent_is_external == 0U);
        CHECK(edge_socket(chain, 0U) == "None");
        CHECK(edge_parent_path(chain, 0U) == "/Game/LocalAttach");
        CHECK(edge_parent_object_path(chain, 0U) == "/Game/LocalAttach.LocalParent");

        const uasset_scene_attachment_edge_info root_edge = edge_info(chain, 1U);
        CHECK(root_edge.state == UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL);
        CHECK(root_edge.reason == UASSET_SCENE_ATTACHMENT_REASON_EXPLICIT_NULL_ROOT);
        CHECK(root_edge.parent_tag_state == UASSET_SCENE_FIELD_PRESENT);
        CHECK(root_edge.parent_ref_kind == UASSET_REFERENCE_NULL);
        CHECK(root_edge.parent_ref == 0);
        CHECK(root_edge.child_export_index == root);
        CHECK(root_edge.parent_export_index == UINT32_MAX);
        CHECK(edge_parent_path(chain, 1U).empty());
        CHECK(edge_parent_object_path(chain, 1U).empty());
        uasset_scene_attachment_chain_release(chain);
    }
    uasset_scene_attachment_chain_release(nullptr);

    // Absent AttachParent tag.
    SceneFieldsSpec absent_spec = root_spec();
    absent_spec.attach_parent = false;
    const std::uint32_t absent = local.add_scene("AbsentScene", absent_spec);
    uasset_scene_attachment_chain* absent_chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), absent, nullptr, &absent_chain, nullptr) == UASSET_OK);
    if (absent_chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(absent_chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_ABSENT);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_PARENT_ABSENT && info.edge_count == 1U);
        const uasset_scene_attachment_edge_info edge = edge_info(absent_chain, 0U);
        CHECK(edge.parent_tag_state == UASSET_SCENE_FIELD_ABSENT);
        uasset_scene_attachment_chain_release(absent_chain);
    }

    // Skipped AttachParent tag.
    SceneFieldsSpec skipped_spec = root_spec();
    skipped_spec.attach_parent_flags = world_scene_fixture::GTagFlagSkipped;
    const std::uint32_t skipped = local.add_scene("SkippedScene", skipped_spec);
    uasset_scene_attachment_chain* skipped_chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), skipped, nullptr, &skipped_chain, nullptr) == UASSET_OK);
    if (skipped_chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(skipped_chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_PARENT_TAG_SKIPPED);
        const uasset_scene_attachment_edge_info edge = edge_info(skipped_chain, 0U);
        CHECK(edge.parent_tag_state == UASSET_SCENE_FIELD_SKIPPED);
        uasset_scene_attachment_chain_release(skipped_chain);
    }

    // Named socket confirms relationship detail but does not block attachment.
    SceneFieldsSpec named_spec = child_spec(local_parent_ref);
    named_spec.socket_index = local.builder.add_name("AttachSocket");
    const std::uint32_t named = local.add_scene("NamedSocketScene", named_spec);
    uasset_scene_attachment_chain* named_chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), named, nullptr, &named_chain, nullptr) == UASSET_OK);
    if (named_chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(named_chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL);
        const uasset_scene_attachment_edge_info edge = edge_info(named_chain, 0U);
        CHECK(edge.state == UASSET_SCENE_ATTACHMENT_CONFIRMED && edge.socket_is_none == 0U);
        CHECK(edge.socket_state == UASSET_SCENE_FIELD_PRESENT);
        CHECK(edge_socket(named_chain, 0U) == "AttachSocket");
        uasset_scene_attachment_chain_release(named_chain);
    }

    // Skipped socket leaves named socket detail unknown when parent resolves.
    SceneFieldsSpec skipped_socket_spec = child_spec(local_parent_ref);
    skipped_socket_spec.socket_flags = world_scene_fixture::GTagFlagSkipped;
    const std::uint32_t skipped_socket = local.add_scene("SkippedSocketScene", skipped_socket_spec);
    uasset_scene_attachment_chain* skipped_socket_chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local.handle(), skipped_socket,
                                                                nullptr, &skipped_socket_chain,
                                                                nullptr) == UASSET_OK);
    if (skipped_socket_chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(skipped_socket_chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_SOCKET_DETAIL_UNKNOWN);
        const uasset_scene_attachment_edge_info edge = edge_info(skipped_socket_chain, 0U);
        CHECK(edge.parent_export_index == root && edge.socket_state == UASSET_SCENE_FIELD_SKIPPED);
        uasset_scene_attachment_chain_release(skipped_socket_chain);
    }

    // Contradictory parent class ancestry.
    const std::uint32_t wrong_class = local.add_wrong_class("WrongSceneClass");
    const std::uint32_t bad_parent = local.add_scene("BadParentScene", parent_spec(),
                                                     static_cast<std::int32_t>(wrong_class) + 1);
    const std::uint32_t bad_child =
        local.add_scene("BadChildScene", child_spec(static_cast<std::int32_t>(bad_parent) + 1));
    uasset_scene_attachment_chain* bad_chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local.handle(), bad_child, nullptr,
                                                                &bad_chain, nullptr) == UASSET_OK);
    if (bad_chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(bad_chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_CONTRADICTORY);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_MISMATCH);
        const uasset_scene_attachment_edge_info edge = edge_info(bad_chain, 0U);
        CHECK(edge.state == UASSET_SCENE_ATTACHMENT_CONTRADICTORY &&
              edge.parent_export_index == bad_parent);
        uasset_scene_attachment_chain_release(bad_chain);
    }

    // Start export must be proved SceneComponent with context.
    const std::uint32_t not_scene =
        local.add_scene("NotScene", parent_spec(), static_cast<std::int32_t>(wrong_class) + 1);
    uasset_scene_attachment_chain* rejected = nullptr;
    const uasset_status rejected_status = uasset_package_query_scene_component_attachment_chain(
        local.handle(), not_scene, nullptr, &rejected, nullptr);
    CHECK(rejected_status == UASSET_ERROR_UNSUPPORTED_OPERATION && rejected == nullptr);
    CHECK(uasset_package_query_scene_component_attachment_chain(
              nullptr, 0U, nullptr, &rejected, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    // Out-of-range AttachParent reference is a structured error with output unchanged.
    SceneFieldsSpec bad_ref_spec = child_spec(99999);
    const std::uint32_t bad_ref_scene = local.add_scene("BadRefScene", bad_ref_spec);
    rejected = nullptr;
    const uasset_status malformed_status = uasset_package_query_scene_component_attachment_chain(
        local.handle(), bad_ref_scene, nullptr, &rejected, nullptr);
    CHECK(malformed_status != UASSET_OK && rejected == nullptr);
}

void test_attachment_external_resolution(bool swapped) {
    ScenePackage local(swapped, "/Game/LocalExt");
    ScenePackage ext_a(swapped, "/Game/ExtA");
    ScenePackage ext_b(swapped, "/Game/ExtB");
    ScenePackage empty(swapped, "/Game/Empty");
    ScenePackage ambiguous(swapped, "/Game/Amb");
    ScenePackage bad(swapped, "/Game/ExtBad");
    ScenePackage unproved(swapped, "/Game/ExtUnproved");
    CHECK(local.valid() && ext_a.valid() && ext_b.valid() && empty.valid() && ambiguous.valid() &&
          bad.valid() && unproved.valid());
    if (!local.valid() || !ext_a.valid() || !ext_b.valid() || !empty.valid() ||
        !ambiguous.valid() || !bad.valid() || !unproved.valid()) {
        return;
    }

    const std::uint32_t parent_b = ext_b.add_scene("ParentB", parent_spec());
    const std::int32_t import_b = ext_a.import_object("/Game/ExtB", "ParentB");
    const std::uint32_t parent_a = ext_a.add_scene("ParentA", child_spec(import_b));
    const std::int32_t import_a = local.import_object("/Game/ExtA", "ParentA");
    const std::uint32_t child = local.add_scene("Child", child_spec(import_a));

    Context context;
    CHECK(context.value != nullptr);
    if (context.value == nullptr) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtA", ext_a.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtB", ext_b.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/Empty", empty.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/Amb", ambiguous.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtBad", bad.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtUnproved",
                                                     unproved.handle(), nullptr) == UASSET_OK);

    // Without context imports remain unregistered but retain canonical paths.
    Context empty_context;
    ScenePackage local_unregistered(swapped, "/Game/LocalUnregistered");
    const std::int32_t unregistered_ref =
        local_unregistered.import_object("/Game/MissingPkg", "MissingParent");
    const std::uint32_t unregistered_child =
        local_unregistered.add_scene("Child", child_spec(unregistered_ref));
    uasset_scene_attachment_chain* chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local_unregistered.handle(),
                                                                unregistered_child, nullptr, &chain,
                                                                nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_IMPORT_PACKAGE_UNREGISTERED);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.parent_is_external == 1U && edge.parent_package == nullptr);
        CHECK(edge.parent_package_id == UINT64_MAX);
        CHECK(edge.parent_export_index == UINT32_MAX &&
              edge.parent_ref_kind == UASSET_REFERENCE_IMPORT);
        CHECK(edge_parent_path(chain, 0U) == "/Game/MissingPkg");
        CHECK(edge_parent_object_path(chain, 0U) == "/Game/MissingPkg.MissingParent");
        uasset_scene_attachment_chain_release(chain);
    }
    (void)empty_context;

    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL && info.edge_count == 3U);
        const uasset_scene_attachment_edge_info first = edge_info(chain, 0U);
        CHECK(first.state == UASSET_SCENE_ATTACHMENT_CONFIRMED && first.parent_is_external == 1U);
        CHECK(first.parent_export_index == parent_a && first.parent_package == ext_a.handle() &&
              first.parent_package_id != 0U && first.parent_package_id != UINT64_MAX);
        CHECK(edge_parent_path(chain, 0U) == "/Game/ExtA");
        CHECK(edge_parent_object_path(chain, 0U) == "/Game/ExtA.ParentA");
        const uasset_scene_attachment_edge_info second = edge_info(chain, 1U);
        CHECK(second.state == UASSET_SCENE_ATTACHMENT_CONFIRMED && second.parent_is_external == 1U);
        CHECK(second.child_export_index == parent_a &&
              second.child_package_id == first.parent_package_id &&
              second.child_package == ext_a.handle());
        CHECK(second.parent_export_index == parent_b && second.parent_package == ext_b.handle() &&
              second.parent_package_id != first.parent_package_id);
        CHECK(edge_parent_path(chain, 1U) == "/Game/ExtB");
        CHECK(edge_parent_object_path(chain, 1U) == "/Game/ExtB.ParentB");
        const uasset_scene_attachment_edge_info third = edge_info(chain, 2U);
        CHECK(third.state == UASSET_SCENE_ATTACHMENT_EXPLICIT_NULL);
        CHECK(third.child_export_index == parent_b &&
              third.child_package_id == second.parent_package_id &&
              third.child_package == ext_b.handle());
        uasset_scene_attachment_chain_release(chain);
    }

    // Registered package with missing export.
    const std::int32_t missing_ref = local.import_object("/Game/Empty", "MissingParent");
    const std::uint32_t missing_child = local.add_scene("MissingChild", child_spec(missing_ref));
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), missing_child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_IMPORT_EXPORT_MISSING);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.parent_package == empty.handle() && edge.parent_package_id != 0U &&
              edge.parent_package_id != UINT64_MAX);
        CHECK(edge.parent_export_index == UINT32_MAX);
        CHECK(edge_parent_path(chain, 0U) == "/Game/Empty");
        CHECK(edge_parent_object_path(chain, 0U) == "/Game/Empty.MissingParent");
        uasset_scene_attachment_chain_release(chain);
    }

    // Registered package with ambiguous exports.
    const std::uint32_t dup_a = ambiguous.add_scene("DupParent", parent_spec());
    const std::uint32_t dup_b = ambiguous.add_scene("DupParent", parent_spec());
    CHECK(dup_a != UINT32_MAX && dup_b != UINT32_MAX && dup_a != dup_b);
    const std::int32_t ambiguous_ref = local.import_object("/Game/Amb", "DupParent");
    const std::uint32_t ambiguous_child =
        local.add_scene("AmbiguousChild", child_spec(ambiguous_ref));
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), ambiguous_child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_IMPORT_EXPORT_AMBIGUOUS);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.parent_package == ambiguous.handle() && edge.parent_export_index == UINT32_MAX);
        CHECK(edge_parent_object_path(chain, 0U) == "/Game/Amb.DupParent");
        uasset_scene_attachment_chain_release(chain);
    }

    // External contradictory class ancestry.
    const std::uint32_t bad_class = bad.add_wrong_class("WrongExtClass");
    const std::uint32_t bad_parent =
        bad.add_scene("BadParent", parent_spec(), static_cast<std::int32_t>(bad_class) + 1);
    const std::int32_t bad_ref = local.import_object("/Game/ExtBad", "BadParent");
    const std::uint32_t bad_child = local.add_scene("BadChild", child_spec(bad_ref));
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), bad_child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_CONTRADICTORY);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_MISMATCH);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.parent_export_index == bad_parent && edge.parent_package == bad.handle() &&
              edge.parent_is_external == 1U);
        uasset_scene_attachment_chain_release(chain);
    }

    // External unresolved class ancestry.
    const std::uint32_t unproved_class =
        unproved.add_unproved_class("UnprovedExtClass", "/Game/MissingBasePkg", "BaseClass");
    const std::uint32_t unproved_parent = unproved.add_scene(
        "UnprovedParent", parent_spec(), static_cast<std::int32_t>(unproved_class) + 1);
    const std::int32_t unproved_ref = local.import_object("/Game/ExtUnproved", "UnprovedParent");
    const std::uint32_t unproved_child = local.add_scene("UnprovedChild", child_spec(unproved_ref));
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), unproved_child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_UNRESOLVED);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.parent_export_index == unproved_parent);
        uasset_scene_attachment_chain_release(chain);
    }
}

void test_attachment_cycle_and_limit(bool swapped) {
    ScenePackage local(swapped, "/Game/LocalCycle");
    ScenePackage cycle_a(swapped, "/Game/CycleA");
    ScenePackage cycle_b(swapped, "/Game/CycleB");
    CHECK(local.valid() && cycle_a.valid() && cycle_b.valid());
    if (!local.valid() || !cycle_a.valid() || !cycle_b.valid()) {
        return;
    }
    const std::int32_t import_b = cycle_a.import_object("/Game/CycleB", "B");
    const std::uint32_t export_a = cycle_a.add_scene("A", child_spec(import_b));
    const std::int32_t import_a = cycle_b.import_object("/Game/CycleA", "A");
    const std::uint32_t export_b = cycle_b.add_scene("B", child_spec(import_a));
    const std::int32_t local_import = local.import_object("/Game/CycleA", "A");
    const std::uint32_t child = local.add_scene("Child", child_spec(local_import));

    Context context;
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/CycleA",
                                                     cycle_a.handle(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/CycleB",
                                                     cycle_b.handle(), nullptr) == UASSET_OK);
    uasset_scene_attachment_chain* chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(
              local.handle(), child, context.value, &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_CYCLE);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_CYCLE);
        CHECK(info.edge_count == 3U);
        const uasset_scene_attachment_edge_info first = edge_info(chain, 0U);
        const uasset_scene_attachment_edge_info second = edge_info(chain, 1U);
        const uasset_scene_attachment_edge_info third = edge_info(chain, 2U);
        CHECK(first.state == UASSET_SCENE_ATTACHMENT_CONFIRMED &&
              first.parent_export_index == export_a);
        CHECK(second.state == UASSET_SCENE_ATTACHMENT_CONFIRMED &&
              second.parent_export_index == export_b);
        CHECK(third.state == UASSET_SCENE_ATTACHMENT_CYCLE &&
              third.reason == UASSET_SCENE_ATTACHMENT_REASON_CYCLE);
        CHECK(third.parent_export_index == export_a);
        uasset_scene_attachment_chain_release(chain);
    }

    // External chain depth limit at the shared 1024-node bound.
    ScenePackage local_limit(swapped, "/Game/LocalLimit");
    ScenePackage ext_limit(swapped, "/Game/LimitExt");
    CHECK(local_limit.valid() && ext_limit.valid());
    if (!local_limit.valid() || !ext_limit.valid()) {
        return;
    }
    std::string names[1024];
    std::uint32_t previous = 0U;
    for (std::uint32_t index = 0U; index < 1024U; ++index) {
        names[index] = "Node" + std::to_string(index);
        SceneFieldsSpec spec =
            index == 0U ? parent_spec() : child_spec(static_cast<std::int32_t>(previous) + 1);
        previous = ext_limit.add_scene(names[index].c_str(), spec);
        CHECK(previous != UINT32_MAX);
    }
    const std::int32_t limit_import =
        local_limit.import_object("/Game/LimitExt", names[1023].c_str());
    const std::uint32_t limit_child = local_limit.add_scene("LimitStart", child_spec(limit_import));
    Context limit_context;
    CHECK(uasset_external_schema_context_add_package(limit_context.value, "/Game/LimitExt",
                                                     ext_limit.handle(), nullptr) == UASSET_OK);
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local_limit.handle(), limit_child,
                                                                limit_context.value, &chain,
                                                                nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_LIMIT);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_LIMIT);
        CHECK(info.edge_count == 1024U);
        const uasset_scene_attachment_edge_info last = edge_info(chain, 1023U);
        CHECK(last.state == UASSET_SCENE_ATTACHMENT_LIMIT &&
              last.reason == UASSET_SCENE_ATTACHMENT_REASON_LIMIT);
        uasset_scene_attachment_chain_release(chain);
    }
}

void test_transform_local_and_external(bool swapped) {
    // Local complex composition and provenance.
    ScenePackage local(swapped, "/Game/LocalTransform");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const double s = std::sqrt(0.5);
    SceneFieldsSpec parent_fields = root_spec();
    parent_fields.location[0] = 10.0;
    parent_fields.location[1] = 0.0;
    parent_fields.location[2] = 0.0;
    parent_fields.quat[2] = s;
    parent_fields.quat[3] = s;
    parent_fields.scale[0] = 2.0;
    parent_fields.scale[1] = 2.0;
    parent_fields.scale[2] = 2.0;
    const std::uint32_t parent = local.add_scene("TransformParent", parent_fields);
    SceneFieldsSpec child_fields = child_spec(static_cast<std::int32_t>(parent) + 1);
    child_fields.location[0] = 1.0;
    child_fields.location[1] = 0.0;
    child_fields.location[2] = 0.0;
    child_fields.quat[0] = s;
    child_fields.quat[1] = 0.0;
    child_fields.quat[2] = 0.0;
    child_fields.quat[3] = s;
    child_fields.scale[0] = 0.5;
    child_fields.scale[1] = 0.5;
    child_fields.scale[2] = 0.5;
    const std::uint32_t child = local.add_scene("TransformChild", child_fields);

    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    CHECK(result != nullptr);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE && info.has_world_transform == 1U);
        CHECK(near(info.world_translation[0], 10.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 0.0));
        CHECK(near(info.world_rotation[0], 0.5) && near(info.world_rotation[1], 0.5) &&
              near(info.world_rotation[2], 0.5) && near(info.world_rotation[3], 0.5));
        CHECK(near(info.world_scale[0], 1.0) && near(info.world_scale[1], 1.0) &&
              near(info.world_scale[2], 1.0));
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 2U);
        CHECK(blocker_node(result) == UINT32_MAX);
        uasset_scene_transform_node_info node;
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = sizeof(node);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 0U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.kind == UASSET_SCENE_TRANSFORM_NODE_LOCAL && node.export_index == child &&
              node.package_id == 0U && node.package == local.handle());
        CHECK(node_path(result, 0U) == "/Game/LocalTransform");
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = sizeof(node);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 1U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.kind == UASSET_SCENE_TRANSFORM_NODE_LOCAL && node.export_index == parent);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 2U, &node, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_scene_component_world_transform_result_release(result);
    }
    uasset_scene_component_world_transform_result_release(nullptr);

    // Old local-only API retains identical composition.
    uasset_scene_component_world_transform_info old_info;
    std::memset(&old_info, 0x5A, sizeof(old_info));
    CHECK(uasset_package_resolve_scene_component_world_transform(local.handle(), child, &old_info,
                                                                 nullptr) == UASSET_OK);
    CHECK(old_info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
          near(old_info.world_translation[1], 2.0) && near(old_info.world_rotation[0], 0.5));

    // Nested external packages resolve translation chain and provenance.
    ScenePackage local_ext(swapped, "/Game/LocalExtT");
    ScenePackage ext_a(swapped, "/Game/ExtTA");
    ScenePackage ext_b(swapped, "/Game/ExtTB");
    CHECK(local_ext.valid() && ext_a.valid() && ext_b.valid());
    if (!local_ext.valid() || !ext_a.valid() || !ext_b.valid()) {
        return;
    }
    SceneFieldsSpec root_b = root_spec();
    root_b.location[0] = 10.0;
    root_b.location[1] = 0.0;
    root_b.location[2] = 0.0;
    const std::uint32_t export_b = ext_b.add_scene("RootB", root_b);
    const std::int32_t import_b = ext_a.import_object("/Game/ExtTB", "RootB");
    SceneFieldsSpec mid_a = child_spec(import_b);
    mid_a.location[0] = 1.0;
    mid_a.location[1] = 2.0;
    mid_a.location[2] = 3.0;
    const std::uint32_t export_a = ext_a.add_scene("MidA", mid_a);
    const std::int32_t import_a = local_ext.import_object("/Game/ExtTA", "MidA");
    SceneFieldsSpec leaf = child_spec(import_a);
    leaf.location[0] = 4.0;
    leaf.location[1] = 5.0;
    leaf.location[2] = 6.0;
    const std::uint32_t leaf_export = local_ext.add_scene("Leaf", leaf);

    Context context;
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtTA", ext_a.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtTB", ext_b.handle(),
                                                     nullptr) == UASSET_OK);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local_ext.handle(), leaf_export, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
        CHECK(near(info.world_translation[0], 15.0) && near(info.world_translation[1], 7.0) &&
              near(info.world_translation[2], 9.0));
        CHECK(near(info.world_rotation[0], 0.0) && near(info.world_rotation[1], 0.0) &&
              near(info.world_rotation[2], 0.0) && near(info.world_rotation[3], 1.0));
        CHECK(near(info.world_scale[0], 1.0));
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 3U);
        uasset_scene_transform_node_info node;
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = sizeof(node);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 1U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.kind == UASSET_SCENE_TRANSFORM_NODE_EXTERNAL && node.export_index == export_a &&
              node.package == ext_a.handle() && node.package_id != 0U &&
              node.package_id != UINT64_MAX);
        CHECK(node_path(result, 1U) == "/Game/ExtTA");
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = sizeof(node);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 2U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.kind == UASSET_SCENE_TRANSFORM_NODE_EXTERNAL && node.export_index == export_b &&
              node.package == ext_b.handle() && node.package_id != 0U &&
              node.package_id != UINT64_MAX);
        CHECK(node_path(result, 2U) == "/Game/ExtTB");
        uasset_scene_component_world_transform_result_release(result);
    }
}

void test_transform_boundary_and_blockers(bool swapped) {
    // Unregistered imported parent with and without boundary frame.
    ScenePackage local(swapped, "/Game/LocalBoundary");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const std::int32_t imported = local.import_object("/Game/BoundaryPkg", "BoundaryParent");
    SceneFieldsSpec boundary_child_fields = child_spec(imported);
    boundary_child_fields.location[0] = 1.0;
    boundary_child_fields.location[1] = 0.0;
    boundary_child_fields.location[2] = 0.0;
    const std::uint32_t boundary_child = local.add_scene("BoundaryChild", boundary_child_fields);

    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), boundary_child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED);
        CHECK(info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED);
        CHECK(info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        CHECK(info.blocker_export_index == boundary_child);
        CHECK(blocker_node(result) == 0U);
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 1U);
        uasset_scene_component_world_transform_result_release(result);
    }

    const double q = std::sqrt(0.5);
    uasset_scene_component_boundary_frame frame;
    add_boundary(frame, "/game/boundarypkg.boundaryparent", 10.0, 0.0, 0.0);
    frame.rotation[2] = q;
    frame.rotation[3] = q;
    frame.scale[0] = 2.0;
    frame.scale[1] = 2.0;
    frame.scale[2] = 2.0;
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), boundary_child, nullptr, &frame, 1U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
        CHECK(near(info.world_translation[0], 10.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 0.0));
        CHECK(near(info.world_rotation[2], q) && near(info.world_rotation[3], q));
        CHECK(near(info.world_scale[0], 2.0) && near(info.world_scale[1], 2.0) &&
              near(info.world_scale[2], 2.0));
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 2U);
        uasset_scene_transform_node_info node;
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = sizeof(node);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 1U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.kind == UASSET_SCENE_TRANSFORM_NODE_CALLER_BOUNDARY && node.package == nullptr &&
              node.package_id == UINT64_MAX && node.export_index == UINT32_MAX);
        CHECK(node_path(result, 1U) == "/game/boundarypkg.boundaryparent");
        uasset_scene_component_world_transform_result_release(result);
    }

    // Boundary never overrides a local edge.
    const std::uint32_t local_parent = local.add_scene("LocalParent", parent_spec());
    SceneFieldsSpec local_child_fields = child_spec(static_cast<std::int32_t>(local_parent) + 1);
    local_child_fields.location[0] = 1.0;
    local_child_fields.location[1] = 2.0;
    local_child_fields.location[2] = 3.0;
    const std::uint32_t local_child = local.add_scene("LocalChild", local_child_fields);
    uasset_scene_component_boundary_frame local_boundary;
    add_boundary(local_boundary, "/Game/LocalBoundary.LocalParent", 99.0, 99.0, 99.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), local_child, nullptr, &local_boundary, 1U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
        CHECK(near(info.world_translation[0], 11.0) && near(info.world_translation[1], 2.0) &&
              near(info.world_translation[2], 3.0));
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 2U);
        uasset_scene_component_world_transform_result_release(result);
    }

    // Boundary rejected when the registered package has missing or ambiguous exports.
    ScenePackage empty(swapped, "/Game/EmptyT");
    ScenePackage ambiguous(swapped, "/Game/AmbT");
    CHECK(empty.valid() && ambiguous.valid());
    if (!empty.valid() || !ambiguous.valid()) {
        return;
    }
    Context context;
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/EmptyT", empty.handle(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/AmbT",
                                                     ambiguous.handle(), nullptr) == UASSET_OK);
    const std::int32_t missing_ref = local.import_object("/Game/EmptyT", "MissingParent");
    const std::uint32_t missing_child = local.add_scene("MissingScene", child_spec(missing_ref));
    uasset_scene_component_boundary_frame missing_boundary;
    add_boundary(missing_boundary, "/Game/EmptyT.MissingParent", 10.0, 0.0, 0.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), missing_child, context.value, &missing_boundary, 1U, &result,
              nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_EXTERNAL_EXPORT_MISSING &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT &&
              info.blocker_export_index == missing_child);
        CHECK(blocker_node(result) == 0U);
        uasset_scene_component_world_transform_result_release(result);
    }

    const std::uint32_t dup_a = ambiguous.add_scene("DupParent", parent_spec());
    const std::uint32_t dup_b = ambiguous.add_scene("DupParent", parent_spec());
    CHECK(dup_a != dup_b);
    const std::int32_t ambiguous_ref = local.import_object("/Game/AmbT", "DupParent");
    const std::uint32_t ambiguous_child = local.add_scene("AmbScene", child_spec(ambiguous_ref));
    uasset_scene_component_boundary_frame ambiguous_boundary;
    add_boundary(ambiguous_boundary, "/Game/AmbT.DupParent", 10.0, 0.0, 0.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), ambiguous_child, context.value, &ambiguous_boundary, 1U, &result,
              nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_EXTERNAL_EXPORT_AMBIGUOUS &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        uasset_scene_component_world_transform_result_release(result);
    }

    // Boundary rejected when registered export is unproved or mismatched.
    ScenePackage unproved(swapped, "/Game/UnprovedT");
    ScenePackage bad(swapped, "/Game/BadT");
    CHECK(unproved.valid() && bad.valid());
    if (!unproved.valid() || !bad.valid()) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/UnprovedT",
                                                     unproved.handle(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/BadT", bad.handle(),
                                                     nullptr) == UASSET_OK);
    const std::uint32_t unproved_class =
        unproved.add_unproved_class("UnprovedClass", "/Game/MissingBasePkg", "BaseClass");
    const std::uint32_t unproved_parent = unproved.add_scene(
        "UnprovedParent", parent_spec(), static_cast<std::int32_t>(unproved_class) + 1);
    const std::int32_t unproved_ref = local.import_object("/Game/UnprovedT", "UnprovedParent");
    const std::uint32_t unproved_child = local.add_scene("UnprovedScene", child_spec(unproved_ref));
    uasset_scene_component_boundary_frame unproved_boundary;
    add_boundary(unproved_boundary, "/Game/UnprovedT.UnprovedParent", 10.0, 0.0, 0.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), unproved_child, context.value, &unproved_boundary, 1U, &result,
              nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_UNPROVED &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT &&
              info.blocker_export_index == unproved_parent);
        uasset_scene_component_world_transform_result_release(result);
    }

    const std::uint32_t bad_class = bad.add_wrong_class("BadClass");
    CHECK(bad.add_scene("BadParent", parent_spec(), static_cast<std::int32_t>(bad_class) + 1) !=
          UINT32_MAX);
    const std::int32_t bad_ref = local.import_object("/Game/BadT", "BadParent");
    const std::uint32_t bad_child = local.add_scene("BadScene", child_spec(bad_ref));
    uasset_scene_component_boundary_frame bad_boundary;
    add_boundary(bad_boundary, "/Game/BadT.BadParent", 10.0, 0.0, 0.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), bad_child, context.value, &bad_boundary, 1U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_UNPROVED);
        uasset_scene_component_world_transform_result_release(result);
    }

    // Named socket blocks transform even when attachment relationship is confirmed.
    SceneFieldsSpec named_fields = child_spec(static_cast<std::int32_t>(local_parent) + 1);
    named_fields.socket_index = local.builder.add_name("AttachSocket");
    const std::uint32_t named_export = local.add_scene("NamedScene", named_fields);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), named_export, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_SOCKET_NAME &&
              info.blocker_export_index == named_export);
        CHECK(blocker_node(result) == 0U);
        uasset_scene_component_world_transform_result_release(result);
    }

    // All absolute flags with an unregistered import complete from local channels.
    SceneFieldsSpec absolute_fields = child_spec(imported);
    absolute_fields.absolute_location_value = true;
    absolute_fields.absolute_rotation_value = true;
    absolute_fields.absolute_scale_value = true;
    absolute_fields.location[0] = 5.0;
    absolute_fields.location[1] = 6.0;
    absolute_fields.location[2] = 7.0;
    const std::uint32_t absolute_export = local.add_scene("AbsoluteScene", absolute_fields);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), absolute_export, nullptr, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 5.0) && near(info.world_translation[1], 6.0) &&
              near(info.world_translation[2], 7.0));
        uasset_scene_component_world_transform_result_release(result);
    }

    // Existing scale blockers apply unchanged to external parents.
    ScenePackage scaled(swapped, "/Game/ScaledT");
    CHECK(scaled.valid());
    if (!scaled.valid()) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ScaledT",
                                                     scaled.handle(), nullptr) == UASSET_OK);
    SceneFieldsSpec scaled_parent_fields = parent_spec();
    scaled_parent_fields.scale[0] = 2.0;
    scaled_parent_fields.scale[1] = 3.0;
    scaled_parent_fields.scale[2] = 4.0;
    CHECK(scaled.add_scene("ScaledParent", scaled_parent_fields) != UINT32_MAX);
    const std::int32_t scaled_ref = local.import_object("/Game/ScaledT", "ScaledParent");
    const std::uint32_t scaled_child = local.add_scene("ScaledChild", child_spec(scaled_ref));
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), scaled_child, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_UNSUPPORTED_COMPOSITION &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION &&
              info.blocker_export_index == scaled_child);
        uasset_scene_component_world_transform_result_release(result);
    }
    SceneFieldsSpec translation_only = child_spec(scaled_ref);
    translation_only.location[0] = 1.0;
    translation_only.location[1] = 2.0;
    translation_only.location[2] = 3.0;
    translation_only.absolute_rotation_value = true;
    translation_only.absolute_scale_value = true;
    const std::uint32_t translation_child = local.add_scene("TranslationChild", translation_only);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), translation_child, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
        CHECK(near(info.world_translation[0], 12.0) && near(info.world_translation[1], 6.0) &&
              near(info.world_translation[2], 12.0));
        CHECK(near(info.world_scale[0], 1.0) && near(info.world_scale[1], 1.0) &&
              near(info.world_scale[2], 1.0));
        uasset_scene_component_world_transform_result_release(result);
    }

    // Invalid boundary input returns INVALID_ARGUMENT and leaves output unchanged.
    const auto expect_invalid = [&](const uasset_scene_component_boundary_frame* frames,
                                    std::uint32_t count) {
        uasset_scene_component_world_transform_result* sentinel = unchanged_handle();
        const uasset_status status =
            uasset_package_resolve_scene_component_world_transform_with_context(
                local.handle(), boundary_child, nullptr, frames, count, &sentinel, nullptr);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT && sentinel == unchanged_handle());
    };
    expect_invalid(nullptr, 1U);
    uasset_scene_component_boundary_frame bad_struct;
    add_boundary(bad_struct, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    bad_struct.struct_size = 1U;
    expect_invalid(&bad_struct, 1U);
    uasset_scene_component_boundary_frame bad_reserved;
    add_boundary(bad_reserved, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    bad_reserved.reserved = 1U;
    expect_invalid(&bad_reserved, 1U);
    uasset_scene_component_boundary_frame bad_path;
    add_boundary(bad_path, "NoDotPath", 1.0, 2.0, 3.0);
    expect_invalid(&bad_path, 1U);
    uasset_scene_component_boundary_frame null_path;
    add_boundary(null_path, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    null_path.parent_object_path = nullptr;
    expect_invalid(&null_path, 1U);
    uasset_scene_component_boundary_frame nan_frame;
    add_boundary(nan_frame, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    nan_frame.translation[0] = std::numeric_limits<double>::quiet_NaN();
    expect_invalid(&nan_frame, 1U);
    uasset_scene_component_boundary_frame inf_frame;
    add_boundary(inf_frame, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    inf_frame.scale[1] = std::numeric_limits<double>::infinity();
    expect_invalid(&inf_frame, 1U);
    uasset_scene_component_boundary_frame zero_quat;
    add_boundary(zero_quat, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    zero_quat.rotation[0] = 0.0;
    zero_quat.rotation[1] = 0.0;
    zero_quat.rotation[2] = 0.0;
    zero_quat.rotation[3] = 0.0;
    expect_invalid(&zero_quat, 1U);
    uasset_scene_component_boundary_frame duplicate[2];
    add_boundary(duplicate[0], "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    add_boundary(duplicate[1], "/game/boundarypkg.boundaryparent", 4.0, 5.0, 6.0);
    expect_invalid(duplicate, 2U);
}

void test_transform_external_cycle_and_depth(bool swapped) {
    ScenePackage local(swapped, "/Game/LocalCycleT");
    ScenePackage cycle_a(swapped, "/Game/TCycleA");
    ScenePackage cycle_b(swapped, "/Game/TCycleB");
    CHECK(local.valid() && cycle_a.valid() && cycle_b.valid());
    if (!local.valid() || !cycle_a.valid() || !cycle_b.valid()) {
        return;
    }
    const std::int32_t import_b = cycle_a.import_object("/Game/TCycleB", "B");
    const std::uint32_t export_a = cycle_a.add_scene("A", child_spec(import_b));
    const std::int32_t import_a = cycle_b.import_object("/Game/TCycleA", "A");
    const std::uint32_t export_b = cycle_b.add_scene("B", child_spec(import_a));
    const std::int32_t local_import = local.import_object("/Game/TCycleA", "A");
    const std::uint32_t child = local.add_scene("Child", child_spec(local_import));

    Context context;
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/TCycleA",
                                                     cycle_a.handle(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/TCycleB",
                                                     cycle_b.handle(), nullptr) == UASSET_OK);
    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, context.value, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_CYCLE &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        CHECK(info.blocker_export_index == export_b);
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 3U);
        CHECK(blocker_node(result) != UINT32_MAX);
        uasset_scene_component_world_transform_result_release(result);
    }
    (void)export_a;

    // External depth limit.
    ScenePackage local_limit(swapped, "/Game/LocalLimitT");
    ScenePackage ext_limit(swapped, "/Game/LimitExtT");
    CHECK(local_limit.valid() && ext_limit.valid());
    if (!local_limit.valid() || !ext_limit.valid()) {
        return;
    }
    std::string names[1024];
    std::uint32_t previous = 0U;
    for (std::uint32_t index = 0U; index < 1024U; ++index) {
        names[index] = "TNode" + std::to_string(index);
        SceneFieldsSpec spec =
            index == 0U ? parent_spec() : child_spec(static_cast<std::int32_t>(previous) + 1);
        previous = ext_limit.add_scene(names[index].c_str(), spec);
        CHECK(previous != UINT32_MAX);
    }
    const std::int32_t limit_import =
        local_limit.import_object("/Game/LimitExtT", names[1023].c_str());
    const std::uint32_t limit_child = local_limit.add_scene("LimitStart", child_spec(limit_import));
    Context limit_context;
    CHECK(uasset_external_schema_context_add_package(limit_context.value, "/Game/LimitExtT",
                                                     ext_limit.handle(), nullptr) == UASSET_OK);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local_limit.handle(), limit_child, limit_context.value, nullptr, 0U, &result,
              nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_LIMIT &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT);
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 1024U);
        CHECK(blocker_node(result) == 1023U);
        uasset_scene_component_world_transform_result_release(result);
    }
}

bool contains_text(const char* text, const char* needle) {
    return text != nullptr && needle != nullptr && std::strstr(text, needle) != nullptr;
}

void test_live_instance_proofs(bool swapped) {
    ScenePackage local(swapped, "/Game/LiveProof");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const std::uint32_t scene_class = local.add_scene_subclass("SceneSubclass");
    CHECK(scene_class != UINT32_MAX);
    uasset_scene_attachment_chain* chain = nullptr;
    const uasset_status start_chain_status = uasset_package_query_scene_component_attachment_chain(
        local.handle(), scene_class, nullptr, &chain, nullptr);
    CHECK(world_scene_semantics_test::class_rejection(start_chain_status) && chain == nullptr);
    uasset_scene_component_world_transform_result* result = nullptr;
    const uasset_status start_transform_status =
        uasset_package_resolve_scene_component_world_transform_with_context(
            local.handle(), scene_class, nullptr, nullptr, 0U, &result, nullptr);
    CHECK(world_scene_semantics_test::class_rejection(start_transform_status) && result == nullptr);

    const std::uint32_t child = local.add_scene(
        "ChildOfSceneClass", child_spec(static_cast<std::int32_t>(scene_class) + 1));
    chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local.handle(), child, nullptr,
                                                                &chain, nullptr) == UASSET_OK);
    if (chain != nullptr) {
        const uasset_scene_attachment_chain_info info = query_info(chain);
        CHECK(info.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED);
        CHECK(info.reason == UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_UNRESOLVED);
        const uasset_scene_attachment_edge_info edge = edge_info(chain, 0U);
        CHECK(edge.state == UASSET_SCENE_ATTACHMENT_UNRESOLVED &&
              edge.reason == UASSET_SCENE_ATTACHMENT_REASON_ANCESTRY_UNRESOLVED);
        uasset_scene_attachment_chain_release(chain);
    }
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_UNPROVED &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT &&
              info.blocker_export_index == scene_class);
        CHECK(blocker_node(result) == 0U);
        uasset_scene_component_world_transform_result_release(result);
    }

    // An ordinary instance of the SceneComponent subclass is still valid.
    const std::uint32_t instance = local.add_scene("SubclassInstance", parent_spec(),
                                                   static_cast<std::int32_t>(scene_class) + 1);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), instance, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
        uasset_scene_component_world_transform_result_release(result);
    }
}

void test_all_absolute_and_context_invalidation(bool swapped) {
    ScenePackage local(swapped, "/Game/ABS");
    ScenePackage ext(swapped, "/Game/ExtABS");
    CHECK(local.valid() && ext.valid());
    if (!local.valid() || !ext.valid()) {
        return;
    }
    SceneFieldsSpec parent_fields = parent_spec();
    parent_fields.scale[0] = 2.0;
    parent_fields.scale[1] = 2.0;
    parent_fields.scale[2] = 2.0;
    const std::uint32_t parent = local.add_scene("Parent", parent_fields);
    for (std::uint8_t mask = 0U; mask < 8U; ++mask) {
        SceneFieldsSpec spec = child_spec(static_cast<std::int32_t>(parent) + 1);
        spec.absolute_location_value = (mask & 1U) != 0U;
        spec.absolute_rotation_value = (mask & 2U) != 0U;
        spec.absolute_scale_value = (mask & 4U) != 0U;
        spec.location[0] = 1.0;
        spec.location[1] = 2.0;
        spec.location[2] = 3.0;
        const std::uint32_t child = local.add_scene("AbsChild", spec);
        uasset_scene_component_world_transform_result* result = nullptr;
        CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
                  local.handle(), child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
        if (result != nullptr) {
            const uasset_scene_component_world_transform_info info = result_info(result);
            CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE);
            const double expected_x = (mask & 1U) != 0U ? 1.0 : 12.0;
            const double expected_y = (mask & 1U) != 0U ? 2.0 : 4.0;
            const double expected_z = (mask & 1U) != 0U ? 3.0 : 6.0;
            CHECK(near(info.world_translation[0], expected_x) &&
                  near(info.world_translation[1], expected_y) &&
                  near(info.world_translation[2], expected_z));
            const double expected_scale = (mask & 4U) != 0U ? 1.0 : 2.0;
            CHECK(near(info.world_scale[0], expected_scale) &&
                  near(info.world_scale[1], expected_scale) &&
                  near(info.world_scale[2], expected_scale));
            uasset_scene_component_world_transform_result_release(result);
        }
    }

    // Explicit null parent with all absolute flags still uses local channels.
    SceneFieldsSpec null_root = root_spec();
    null_root.location[0] = 7.0;
    null_root.location[1] = 8.0;
    null_root.location[2] = 9.0;
    null_root.absolute_location = true;
    null_root.absolute_location_value = true;
    null_root.absolute_rotation = true;
    null_root.absolute_rotation_value = true;
    null_root.absolute_scale = true;
    null_root.absolute_scale_value = true;
    const std::uint32_t null_export = local.add_scene("NullRoot", null_root);
    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), null_export, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 7.0) && near(info.world_translation[1], 8.0) &&
              near(info.world_translation[2], 9.0));
        uasset_scene_component_world_transform_result_release(result);
    }

    // All absolute avoids parent proof/socket/data requirements for external parents.
    SceneFieldsSpec ext_parent_fields = parent_spec();
    const std::uint32_t ext_parent = ext.add_scene("ExtParent", ext_parent_fields);
    const std::int32_t ext_import = local.import_object("/Game/ExtABS", "ExtParent");
    SceneFieldsSpec all_abs_ext = child_spec(ext_import);
    all_abs_ext.absolute_location_value = true;
    all_abs_ext.absolute_rotation_value = true;
    all_abs_ext.absolute_scale_value = true;
    all_abs_ext.socket_index = local.builder.add_name("IgnoredNamedSocket");
    all_abs_ext.location[0] = 5.0;
    all_abs_ext.location[1] = 6.0;
    all_abs_ext.location[2] = 7.0;
    const std::uint32_t all_abs_ext_export = local.add_scene("AllAbsExt", all_abs_ext);
    Context context;
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtABS", ext.handle(),
                                                     nullptr) == UASSET_OK);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), all_abs_ext_export, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_COMPLETE &&
              near(info.world_translation[0], 5.0) && near(info.world_translation[1], 6.0) &&
              near(info.world_translation[2], 7.0));
        CHECK(uasset_scene_component_world_transform_result_node_count(result) == 1U);
        uasset_scene_component_world_transform_result_release(result);
    }
    (void)ext_parent;

    // Context mutation is observed immediately; no stale cached resolution.
    SceneFieldsSpec inherit_ext = child_spec(ext_import);
    const std::uint32_t inherit_ext_export = local.add_scene("InheritExt", inherit_ext);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), inherit_ext_export, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        CHECK(result_info(result).state == UASSET_SCENE_TRANSFORM_COMPLETE);
        uasset_scene_component_world_transform_result_release(result);
    }
    CHECK(uasset_external_schema_context_remove_package(context.value, "/Game/ExtABS", nullptr) ==
          UASSET_OK);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), inherit_ext_export, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        CHECK(result_info(result).blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED);
        uasset_scene_component_world_transform_result_release(result);
    }
    CHECK(uasset_external_schema_context_clear(context.value, nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.value, "/Game/ExtABS", ext.handle(),
                                                     nullptr) == UASSET_OK);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), inherit_ext_export, context.value, nullptr, 0U, &result, nullptr) ==
          UASSET_OK);
    if (result != nullptr) {
        CHECK(result_info(result).state == UASSET_SCENE_TRANSFORM_COMPLETE);
        uasset_scene_component_world_transform_result_release(result);
    }

    // All absolute still validates stored reference/import chain shape.
    SceneFieldsSpec out_of_range = child_spec(99999);
    out_of_range.absolute_location = true;
    out_of_range.absolute_location_value = true;
    out_of_range.absolute_rotation = true;
    out_of_range.absolute_rotation_value = true;
    out_of_range.absolute_scale = true;
    out_of_range.absolute_scale_value = true;
    const std::uint32_t bad_ref = local.add_scene("AllAbsBadRef", out_of_range);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), bad_ref, nullptr, nullptr, 0U, &result, nullptr) != UASSET_OK &&
          result == nullptr);
    const std::int32_t cyclic = local.add_cyclic_import("CyclicImport");
    CHECK(cyclic != 0);
    SceneFieldsSpec cyclic_spec = child_spec(cyclic);
    cyclic_spec.absolute_location = true;
    cyclic_spec.absolute_location_value = true;
    cyclic_spec.absolute_rotation = true;
    cyclic_spec.absolute_rotation_value = true;
    cyclic_spec.absolute_scale = true;
    cyclic_spec.absolute_scale_value = true;
    const std::uint32_t cyclic_scene = local.add_scene("AllAbsCyclicImport", cyclic_spec);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), cyclic_scene, nullptr, nullptr, 0U, &result, nullptr) != UASSET_OK &&
          result == nullptr);

    // A top-level import with no PackageName is structurally incomplete even when all absolute.
    const std::int32_t top_level = local.add_top_level_import("TopLevelObject");
    CHECK(top_level != 0);
    SceneFieldsSpec top_spec = child_spec(top_level);
    top_spec.absolute_location = true;
    top_spec.absolute_location_value = true;
    top_spec.absolute_rotation = true;
    top_spec.absolute_rotation_value = true;
    top_spec.absolute_scale = true;
    top_spec.absolute_scale_value = true;
    const std::uint32_t top_scene = local.add_scene("AllAbsTopLevel", top_spec);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), top_scene, nullptr, nullptr, 0U, &result, nullptr) != UASSET_OK &&
          result == nullptr);

    // Strict profile decoding validates present fields even when all channels are absolute.
    Bytes malformed;
    world_scene_fixture::put_object_tag(malformed, local.names.attach_parent,
                                        local.names.object_property, 0, swapped,
                                        world_scene_fixture::GTagFlagSkipped);
    world_scene_fixture::put_name_tag(malformed, local.names.attach_socket_name,
                                      local.names.name_property,
                                      world_scene_fixture::GNoneNameIndex, 0U, swapped);
    world_scene_fixture::put_leaf_tag(malformed, local.names.relative_location,
                                      local.names.float_property, swapped, Bytes{1U, 2U, 3U, 4U});
    world_scene_fixture::put_bool_tag(malformed, local.names.absolute_location,
                                      local.names.bool_property, true, swapped);
    world_scene_fixture::put_bool_tag(malformed, local.names.absolute_rotation,
                                      local.names.bool_property, true, swapped);
    world_scene_fixture::put_bool_tag(malformed, local.names.absolute_scale,
                                      local.names.bool_property, true, swapped);
    world_scene_fixture::put_none_tag(malformed, swapped);
    const std::uint32_t malformed_scene = local.builder.add_tagged_export(
        local.engine.scene_component, "MalformedAbsolute", 0, malformed);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), malformed_scene, nullptr, nullptr, 0U, &result, nullptr) !=
              UASSET_OK &&
          result == nullptr);
}

void test_boundary_validation_and_diagnostics(bool swapped) {
    ScenePackage local(swapped, "/Game/BoundaryDiag");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const std::int32_t import_ref = local.import_object("/Game/BoundaryPkg", "BoundaryParent");
    const std::uint32_t child = local.add_scene("Child", child_spec(import_ref));
    const auto expect_error = [&](const uasset_scene_component_boundary_frame* frames,
                                  std::uint32_t count, const char* expected_fragment) {
        uasset_scene_component_world_transform_result* sentinel = unchanged_handle();
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        const uasset_status status =
            uasset_package_resolve_scene_component_world_transform_with_context(
                local.handle(), child, nullptr, frames, count, &sentinel, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT && sentinel == unchanged_handle());
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(contains_text(error.message, expected_fragment));
    };
    uasset_scene_component_boundary_frame frame;
    add_boundary(frame, "/Game/BoundaryPkg.BoundaryParent:Sub", 1.0, 2.0, 3.0);
    frame.struct_size = 1U;
    expect_error(&frame, 1U, "struct_size");
    add_boundary(frame, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    frame.reserved = 1U;
    expect_error(&frame, 1U, "reserved");
    const char* const GMalformedPaths[] = {"NoLeadingSlash.Obj",    "/Game/BadObject.",
                                           "/Game/Ext.Object:Sub:", "/Game/Ext.Object::Sub",
                                           "/Game/Ext.Object.",     "/Game/Ext:Bad.Object",
                                           "/Game/.Object",         "/Game//Pkg.Object",
                                           "/Game/BadObject:"};
    for (const char* path : GMalformedPaths) {
        add_boundary(frame, path, 1.0, 2.0, 3.0);
        expect_error(&frame, 1U, "canonical");
    }
    add_boundary(frame, "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    frame.parent_object_path = nullptr;
    expect_error(&frame, 1U, "NULL");
    uasset_scene_component_boundary_frame duplicates[2];
    add_boundary(duplicates[0], "/Game/BoundaryPkg.BoundaryParent", 1.0, 2.0, 3.0);
    add_boundary(duplicates[1], "/game/boundarypkg.boundaryparent", 4.0, 5.0, 6.0);
    expect_error(duplicates, 2U, "Duplicate");

    // Valid canonical subobject path does not prefix-match the imported object.
    uasset_scene_component_boundary_frame subobject;
    add_boundary(subobject, "/Game/BoundaryPkg.BoundaryParent:Sub", 10.0, 0.0, 0.0);
    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, nullptr, &subobject, 1U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        CHECK(result_info(result).blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED);
        uasset_scene_component_world_transform_result_release(result);
    }
    uasset_scene_component_boundary_frame prefix;
    add_boundary(prefix, "/Game/BoundaryPkg.Boundary", 10.0, 0.0, 0.0);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, nullptr, &prefix, 1U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        CHECK(result_info(result).blocker == UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED);
        uasset_scene_component_world_transform_result_release(result);
    }
}

void test_scale_field_and_getter_contracts(bool swapped) {
    ScenePackage local(swapped, "/Game/GetterContract");
    CHECK(local.valid());
    if (!local.valid()) {
        return;
    }
    const std::uint32_t parent = local.add_scene("Parent", parent_spec());
    SceneFieldsSpec child_fields = child_spec(static_cast<std::int32_t>(parent) + 1);
    const std::uint32_t child = local.add_scene("Child", child_fields);

    // Chain getters: zero struct_size accepted, small nonzero invalid and unchanged.
    uasset_scene_attachment_chain* chain = nullptr;
    CHECK(uasset_package_query_scene_component_attachment_chain(local.handle(), child, nullptr,
                                                                &chain, nullptr) == UASSET_OK);
    CHECK(chain != nullptr);
    if (chain != nullptr) {
        uasset_scene_attachment_chain_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 0U;
        CHECK(uasset_scene_attachment_chain_get_info(chain, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 1U;
        const uasset_scene_attachment_chain_info unchanged = info;
        CHECK(uasset_scene_attachment_chain_get_info(chain, &info, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&info, &unchanged, sizeof(info)) == 0);
        CHECK(uasset_scene_attachment_chain_get_info(chain, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_attachment_chain_get_info(nullptr, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);

        uasset_scene_attachment_edge_info edge;
        std::memset(&edge, 0x5A, sizeof(edge));
        edge.struct_size = 0U;
        CHECK(uasset_scene_attachment_chain_get_edge(chain, 0U, &edge, nullptr) == UASSET_OK);
        CHECK(edge.struct_size == sizeof(edge));
        std::memset(&edge, 0x5A, sizeof(edge));
        edge.struct_size = 1U;
        const uasset_scene_attachment_edge_info unchanged_edge = edge;
        CHECK(uasset_scene_attachment_chain_get_edge(chain, 0U, &edge, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&edge, &unchanged_edge, sizeof(edge)) == 0);
        CHECK(uasset_scene_attachment_chain_get_edge(chain, 9U, &edge, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_attachment_chain_get_edge(chain, 0U, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_scene_attachment_chain_release(chain);
    }

    // Transform result getters: zero/small struct_size and null-handle behavior.
    uasset_scene_component_world_transform_result* result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              local.handle(), child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    CHECK(result != nullptr);
    if (result != nullptr) {
        uasset_scene_component_world_transform_info info;
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 0U;
        CHECK(uasset_scene_component_world_transform_result_get_info(result, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        std::memset(&info, 0x5A, sizeof(info));
        info.struct_size = 1U;
        const uasset_scene_component_world_transform_info unchanged_info = info;
        CHECK(uasset_scene_component_world_transform_result_get_info(result, &info, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&info, &unchanged_info, sizeof(info)) == 0);
        CHECK(uasset_scene_component_world_transform_result_get_info(nullptr, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_component_world_transform_result_get_info(result, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);

        uasset_scene_transform_node_info node;
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = 0U;
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 0U, &node, nullptr) ==
              UASSET_OK);
        CHECK(node.struct_size == sizeof(node));
        std::memset(&node, 0x5A, sizeof(node));
        node.struct_size = 1U;
        const uasset_scene_transform_node_info unchanged_node = node;
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 0U, &node, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&node, &unchanged_node, sizeof(node)) == 0);
        CHECK(uasset_scene_component_world_transform_result_get_node(result, 9U, &node, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_component_world_transform_result_get_node(nullptr, 0U, &node, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_component_world_transform_result_get_node(
                  result, 0U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_scene_component_world_transform_result_node_count(nullptr) == 0U);
        CHECK(uasset_scene_component_world_transform_result_get_node_path(
                  nullptr, 0U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_scene_component_world_transform_result_release(result);
    }

    // Non-uniform parent with inherited scale but absolute rotation maps field to scale.
    ScenePackage scaled(swapped, "/Game/ScaleField");
    CHECK(scaled.valid());
    if (!scaled.valid()) {
        return;
    }
    SceneFieldsSpec scaled_parent = parent_spec();
    scaled_parent.scale[0] = 2.0;
    scaled_parent.scale[1] = 3.0;
    scaled_parent.scale[2] = 4.0;
    const std::uint32_t nonuniform = scaled.add_scene("NonUniformParent", scaled_parent);
    SceneFieldsSpec inherit_scale = child_spec(static_cast<std::int32_t>(nonuniform) + 1);
    inherit_scale.absolute_rotation_value = true;
    const std::uint32_t scale_child = scaled.add_scene("ScaleChild", inherit_scale);
    result = nullptr;
    CHECK(uasset_package_resolve_scene_component_world_transform_with_context(
              scaled.handle(), scale_child, nullptr, nullptr, 0U, &result, nullptr) == UASSET_OK);
    if (result != nullptr) {
        const uasset_scene_component_world_transform_info info = result_info(result);
        CHECK(info.state == UASSET_SCENE_TRANSFORM_BLOCKED &&
              info.blocker == UASSET_SCENE_TRANSFORM_BLOCKER_UNSUPPORTED_COMPOSITION &&
              info.blocker_field == UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_SCALE);
        uasset_scene_component_world_transform_result_release(result);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_attachment_local_states(is_swapped);
        test_attachment_external_resolution(is_swapped);
        test_attachment_cycle_and_limit(is_swapped);
        test_transform_local_and_external(is_swapped);
        test_transform_boundary_and_blockers(is_swapped);
        test_transform_external_cycle_and_depth(is_swapped);
        test_live_instance_proofs(is_swapped);
        test_all_absolute_and_context_invalidation(is_swapped);
        test_boundary_validation_and_diagnostics(is_swapped);
        test_scale_field_and_getter_contracts(is_swapped);
    }
    return world_scene_semantics_test::GFailures == 0 ? 0 : 1;
}
