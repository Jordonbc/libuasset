// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>
#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "format/binary_types.h"
#include "support/schema/class_resolution_fixture.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using class_res_fixture::Bytes;
using class_res_fixture::NameMap;
using class_res_fixture::PackageOwner;

/** Adds one native class import under /Script/<module>.<name>. */
std::int32_t add_native_class(uasset_package* package, NameMap& names, const char* module,
                              const char* class_name) {
    const std::uint32_t module_import = uasset_package_import_count(package);
    if (!external_schema_fixture::add_import(package, names, "/Script/CoreUObject", "Package",
                                             module, 0, std::nullopt)) {
        return 0;
    }
    const std::int32_t module_ref = -static_cast<std::int32_t>(module_import) - 1;
    const std::uint32_t class_import = uasset_package_import_count(package);
    if (!external_schema_fixture::add_import(package, names, "/Script/CoreUObject", "Class",
                                             class_name, module_ref, std::nullopt)) {
        return 0;
    }
    return -static_cast<std::int32_t>(class_import) - 1;
}

/** Adds one exact UClass export with table and payload super relation. */
bool add_uclass_export(uasset_package* package, NameMap& names, bool swapped,
                       const char* object_name, std::int32_t super_ref, std::uint32_t& out_index) {
    const Bytes payload = class_res_fixture::make_class_or_struct_payload(swapped, package, names,
                                                                          super_ref, {}, true);
    if (payload.empty()) {
        return false;
    }
    const std::uint32_t name_index = class_res_fixture::ensure_name(package, names, object_name);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_res_fixture::GClassImportReference;
    entry.super_index = super_ref;
    entry.object_name.index = static_cast<std::int32_t>(name_index);
    entry.first_export_dependency = -1;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), &out_index,
                                     nullptr) == UASSET_OK;
}

/** Creates a minimal synthetic package. */
PackageOwner create_package(bool swapped, NameMap& names) {
    PackageOwner package = class_res_fixture::create_package(swapped, names);
    if (!package) {
        return package;
    }
    const libuasset::ValueResult<libuasset::FString> parsed =
        libuasset::FString::from_ascii("/Game/X");
    if (parsed) {
        package->package.summary.package_name = *parsed;
    }
    return package;
}

void test_derived_class_ancestry(bool swapped) {
    /* Package path defaults to /Game/Local from class_res_fixture::create_package. */
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_error error{};
    /* Null class index resolves to UNKNOWN without error. */
    uasset_blueprint_graph_node_class_info null_info{};
    null_info.struct_size = static_cast<std::uint32_t>(sizeof(null_info));
    CHECK(uasset_blueprint_classify_graph_node_class(package.get(), 0, &null_info, &error) ==
          UASSET_OK);
    CHECK(null_info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN && null_info.exact == 0U &&
          null_info.derived == 0U);
    CHECK(null_info.class_path.data == nullptr || null_info.class_path.length == 0U);
    uasset_string_release(&null_info.class_path);

    /* Local derived EdGraph class whose super report is the exact engine class import. */
    const std::int32_t exact_graph =
        add_native_class(package.get(), names, "/Script/Engine", "EdGraph");
    const std::int32_t exact_node =
        add_native_class(package.get(), names, "/Script/Engine", "EdGraphNode");
    CHECK(exact_graph < 0 && exact_node < 0);
    std::uint32_t derived_graph = 0U;
    CHECK(add_uclass_export(package.get(), names, swapped, "FunctionGraph", exact_graph,
                            derived_graph));
    const std::int32_t derived_ref = static_cast<std::int32_t>(derived_graph) + 1;
    uasset_blueprint_graph_node_class_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    CHECK(uasset_blueprint_classify_graph_node_class(package.get(), derived_ref, &info, &error) ==
          UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH && info.exact == 0U &&
          info.derived == 1U);
    CHECK(info.class_path.data != nullptr &&
          std::strcmp(info.class_path.data, "/Game/X.FunctionGraph") == 0);
    uasset_string_release(&info.class_path);

    /* Derived node class. */
    std::uint32_t derived_node = 0U;
    CHECK(add_uclass_export(package.get(), names, swapped, "NodeBase", exact_node, derived_node));
    const std::int32_t derived_node_ref = static_cast<std::int32_t>(derived_node) + 1;
    CHECK(uasset_blueprint_classify_graph_node_class(package.get(), derived_node_ref, &info,
                                                     &error) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE && info.derived == 1U);
    uasset_string_release(&info.class_path);

    /* Actor-derived K2Node_-named class is rejected (proven incompatible). */
    const std::int32_t actor = add_native_class(package.get(), names, "/Script/Engine", "Actor");
    CHECK(actor < 0);
    std::uint32_t actor_named = 0U;
    CHECK(add_uclass_export(package.get(), names, swapped, "K2Node_Fake", actor, actor_named));
    const std::int32_t actor_named_ref = static_cast<std::int32_t>(actor_named) + 1;
    CHECK(uasset_blueprint_classify_graph_node_class(package.get(), actor_named_ref, &info,
                                                     &error) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN);
    CHECK(info.class_path.data != nullptr &&
          std::strcmp(info.class_path.data, "/Game/X.K2Node_Fake") == 0);
    uasset_string_release(&info.class_path);

    /* Plain unrelated class is rejected. */
    std::uint32_t unrelated = 0U;
    CHECK(add_uclass_export(package.get(), names, swapped, "PlainThing", actor, unrelated));
    CHECK(uasset_blueprint_classify_graph_node_class(
              package.get(), static_cast<std::int32_t>(unrelated) + 1, &info, &error) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN);
    uasset_string_release(&info.class_path);
}

} // namespace

int main() {
    test_derived_class_ancestry(false);
    test_derived_class_ancestry(true);
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
