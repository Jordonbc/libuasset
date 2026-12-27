// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/metadata_views.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/package/metadata_fixture.h"

using namespace allocation_test;

namespace {

struct OneView {
    uasset_fstring_view value{};
};

struct TwoViews {
    uasset_fstring_view first{};
    uasset_fstring_view second{};
};

struct ThreeViews {
    uasset_fstring_view first{};
    uasset_fstring_view second{};
    uasset_fstring_view third{};
};

struct FourViews {
    uasset_fstring_view first{};
    uasset_fstring_view second{};
    uasset_fstring_view third{};
    uasset_fstring_view fourth{};
};

struct AssetRegistryObjectViews {
    uasset_fstring_view object_path{};
    uasset_fstring_view class_name{};
    uint32_t tag_count = 0U;
};

struct ExtraDependencyViews {
    uasset_fstring_view name{};
    uint32_t flags = 0U;
};

struct CustomVersionViews {
    uasset_custom_version_info info{};
    uasset_fstring_view friendly{};
    uasset_fstring_view registered{};
};

struct MetadataViews {
    uasset_loc_metadata_value_info info{};
    uasset_fstring_view key{};
    uasset_fstring_view text{};
};

template <typename Outputs, typename Operation>
void sweep_view_case(const char* label, uasset_package* package, Operation operation) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        Outputs outputs{};
        const std::array<unsigned char, sizeof(Outputs)> before = snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> uasset_status { return operation(package, outputs, &error); });
        if (result.status == UASSET_OK) {
            CHECK(error.code == UASSET_OK);
        } else if (!result.escaped_exception) {
            CHECK(object_bytes_equal(outputs, before));
            check_structured_internal(error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
}

void test_metadata_view_sweeps(uasset_package* package) {
    sweep_view_case<OneView>("uasset_package_get_name_view", package,
                             [](uasset_package* p, OneView& o, uasset_error* e) {
                                 return uasset_package_get_name_view(p, 0U, &o.value, e);
                             });
    sweep_view_case<OneView>("uasset_package_get_package_name_view", package,
                             [](uasset_package* p, OneView& o, uasset_error* e) {
                                 return uasset_package_get_package_name_view(p, &o.value, e);
                             });
    sweep_view_case<OneView>("uasset_package_get_localization_id_view", package,
                             [](uasset_package* p, OneView& o, uasset_error* e) {
                                 return uasset_package_get_localization_id_view(p, &o.value, e);
                             });
    sweep_view_case<OneView>("uasset_package_get_searchable_name_view", package,
                             [](uasset_package* p, OneView& o, uasset_error* e) {
                                 return uasset_package_get_searchable_name_view(p, 0U, 0U, &o.value,
                                                                                e);
                             });
    sweep_view_case<AssetRegistryObjectViews>(
        "uasset_package_get_asset_registry_object_views", package,
        [](uasset_package* p, AssetRegistryObjectViews& o, uasset_error* e) {
            return uasset_package_get_asset_registry_object_views(p, 0U, &o.object_path,
                                                                  &o.class_name, &o.tag_count, e);
        });
    sweep_view_case<TwoViews>("uasset_package_get_asset_registry_tag_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_asset_registry_tag_views(
                                      p, 0U, 0U, &o.first, &o.second, e);
                              });
    sweep_view_case<TwoViews>("uasset_package_get_metadata_object_tag_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_metadata_object_tag_views(
                                      p, 0U, 0U, &o.first, &o.second, e);
                              });
    sweep_view_case<TwoViews>("uasset_package_get_metadata_root_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_metadata_root_views(p, 0U, &o.first,
                                                                                &o.second, e);
                              });
    sweep_view_case<TwoViews>("uasset_package_get_gatherable_text_entry_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_gatherable_text_entry_views(
                                      p, 0U, &o.first, &o.second, e);
                              });
    sweep_view_case<ThreeViews>("uasset_package_get_gatherable_text_context_views", package,
                                [](uasset_package* p, ThreeViews& o, uasset_error* e) {
                                    return uasset_package_get_gatherable_text_context_views(
                                        p, 0U, 0U, &o.first, &o.second, &o.third, e);
                                });
    sweep_view_case<TwoViews>("uasset_package_get_thumbnail_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_thumbnail_views(p, 0U, &o.first,
                                                                            &o.second, e);
                              });
    sweep_view_case<TwoViews>("uasset_package_get_world_tile_views", package,
                              [](uasset_package* p, TwoViews& o, uasset_error* e) {
                                  return uasset_package_get_world_tile_views(p, &o.first, &o.second,
                                                                             e);
                              });
    sweep_view_case<FourViews>("uasset_package_get_import_type_resource_views", package,
                               [](uasset_package* p, FourViews& o, uasset_error* e) {
                                   return uasset_package_get_import_type_resource_views(
                                       p, 0U, 0U, &o.first, &o.second, &o.third, &o.fourth, e);
                               });
    CHECK(uasset_package_asset_registry_extra_dependency_count(package) > 0U);
    sweep_view_case<ExtraDependencyViews>(
        "uasset_package_get_asset_registry_extra_dependency_views", package,
        [](uasset_package* p, ExtraDependencyViews& o, uasset_error* e) {
            return uasset_package_get_asset_registry_extra_dependency_views(p, 0U, &o.name,
                                                                            &o.flags, e);
        });
    sweep_view_case<MetadataViews>("uasset_package_get_gatherable_text_metadata_views", package,
                                   [](uasset_package* p, MetadataViews& o, uasset_error* e) {
                                       return uasset_package_get_gatherable_text_metadata_views(
                                           p, 0U, 0U, UASSET_LOC_METADATA_SOURCE, nullptr, 0U,
                                           &o.info, &o.key, &o.text, e);
                                   });
    sweep_view_case<CustomVersionViews>(
        "uasset_package_get_custom_version_views", package,
        [](uasset_package* p, CustomVersionViews& o, uasset_error* e) {
            return uasset_package_get_custom_version_views(p, 0U, &o.info, &o.friendly,
                                                           &o.registered, e);
        });
    sweep_view_case<OneView>("uasset_package_get_engine_version_branch_view", package,
                             [](uasset_package* p, OneView& o, uasset_error* e) {
                                 return uasset_package_get_engine_version_branch_view(
                                     p, UASSET_ENGINE_VERSION_SAVED, &o.value, e);
                             });
}

} // namespace

int main() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        test_metadata_view_sweeps(package);
        uasset_package_release(package);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_metadata_view_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation metadata view check(s) failed\n", GFailures);
    return 1;
}
