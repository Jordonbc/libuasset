// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "support/world/world_allocation_fixtures.h"
#include "support/world/world_allocation_partition_fixtures.h"

using world_allocation::check_zero_alloc;
using world_allocation::make_actor_component_fields_package;
using world_allocation::make_actor_fields_package;
using world_allocation::make_actor_member_arrays_package;
using world_allocation::make_component_member_arrays_package;
using world_allocation::make_data_layer_instance_package;
using world_allocation::make_level_reflected_package;
using world_allocation::make_level_streaming_package;
using world_allocation::make_umg_ref_package;
using world_allocation::make_umg_tree_package;
using world_allocation::make_world_data_layers_package;
using world_allocation::make_world_members_package;
using world_allocation::make_world_native_package;
using world_allocation::make_world_partition_class_package;
using world_allocation::make_world_prefix_package;
using world_allocation::make_world_settings_package;
using world_allocation::NoopCleanup;
using world_allocation::PackageOwner;
using world_allocation::sweep_checked_case;

namespace {

void test_world_decoder_sweeps() {
    {
        PackageOwner package = make_world_prefix_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct PrefixOutputs {
                uasset_world_prefix_info info{};
            };
            sweep_checked_case<PrefixOutputs>(
                "uasset_package_decode_world_prefix",
                [&package](PrefixOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_world_prefix(package.get(), 0U, &outputs.info,
                                                              error);
                },
                NoopCleanup{});
        }
    }
    {
        PackageOwner package = make_world_native_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct NativeOutputs {
                uasset_world_native* native = nullptr;
            };
            sweep_checked_case<NativeOutputs>(
                "uasset_package_decode_world_native",
                [&package](NativeOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_world_native(package.get(), 0U,
                                                              UASSET_WORLD_ARCHIVE_NON_LOADING,
                                                              &outputs.native, error);
                },
                [](NativeOutputs& outputs) { uasset_world_native_release(outputs.native); });
        }
    }
    {
        PackageOwner package = make_world_members_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct MembersOutputs {
                uasset_world_members* members = nullptr;
            };
            sweep_checked_case<MembersOutputs>(
                "uasset_package_decode_world_members",
                [&package](MembersOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_world_members(package.get(), 0U, &outputs.members,
                                                               error);
                },
                [](MembersOutputs& outputs) { uasset_world_members_release(outputs.members); });
        }
    }
    {
        PackageOwner package = make_level_reflected_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct LevelInfoOutputs {
                uasset_level_reflected_info info{};
            };
            sweep_checked_case<LevelInfoOutputs>(
                "uasset_package_decode_level_reflected",
                [&package](LevelInfoOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_level_reflected(package.get(), 0U, &outputs.info,
                                                                 error);
                },
                NoopCleanup{});
            struct ExtrasOutputs {
                uasset_level_reflected_extras* extras = nullptr;
            };
            sweep_checked_case<ExtrasOutputs>(
                "uasset_package_decode_level_reflected_extras",
                [&package](ExtrasOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_level_reflected_extras(package.get(), 0U,
                                                                        &outputs.extras, error);
                },
                [](ExtrasOutputs& outputs) {
                    uasset_level_reflected_extras_release(outputs.extras);
                });
        }
    }
}

void test_actor_and_umg_decoder_sweeps() {
    {
        PackageOwner package = make_actor_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ActorOutputs {
                uasset_actor_fields* actor = nullptr;
            };
            sweep_checked_case<ActorOutputs>(
                "uasset_package_decode_actor_fields",
                [&package](ActorOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_actor_fields(package.get(), 0U, &outputs.actor,
                                                              error);
                },
                [](ActorOutputs& outputs) { uasset_actor_fields_release(outputs.actor); });
        }
    }
    {
        PackageOwner package = make_actor_component_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ComponentFieldsOutputs {
                uasset_actor_component_fields_info info{};
            };
            sweep_checked_case<ComponentFieldsOutputs>(
                "uasset_package_decode_actor_component_fields",
                [&package](ComponentFieldsOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_actor_component_fields(package.get(), 0U,
                                                                        &outputs.info, error);
                },
                NoopCleanup{});
        }
    }
    {
        PackageOwner package = make_actor_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct MemberArraysOutputs {
                uasset_actor_member_arrays* arrays = nullptr;
            };
            sweep_checked_case<MemberArraysOutputs>(
                "uasset_package_decode_actor_member_arrays",
                [&package](MemberArraysOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_actor_member_arrays(package.get(), 0U,
                                                                     &outputs.arrays, error);
                },
                [](MemberArraysOutputs& outputs) {
                    uasset_actor_member_arrays_release(outputs.arrays);
                });
        }
    }
    {
        PackageOwner package = make_component_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ComponentArraysOutputs {
                uasset_actor_component_member_arrays* arrays = nullptr;
            };
            sweep_checked_case<ComponentArraysOutputs>(
                "uasset_package_decode_actor_component_member_arrays",
                [&package](ComponentArraysOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_actor_component_member_arrays(
                        package.get(), 0U, &outputs.arrays, error);
                },
                [](ComponentArraysOutputs& outputs) {
                    uasset_actor_component_member_arrays_release(outputs.arrays);
                });
        }
    }
    {
        PackageOwner package = make_umg_tree_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct TreeOutputs {
                uasset_umg_widget_tree* tree = nullptr;
            };
            sweep_checked_case<TreeOutputs>(
                "uasset_package_decode_umg_widget_tree",
                [&package](TreeOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_umg_widget_tree(package.get(), 0U, &outputs.tree,
                                                                 error);
                },
                [](TreeOutputs& outputs) { uasset_umg_widget_tree_release(outputs.tree); });
        }
    }
    {
        PackageOwner package = make_umg_ref_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct TreeRefOutputs {
                uasset_umg_widget_tree_ref_info info{};
            };
            sweep_checked_case<TreeRefOutputs>(
                "uasset_package_decode_umg_widget_tree_ref",
                [&package](TreeRefOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_umg_widget_tree_ref(package.get(), 0U,
                                                                     &outputs.info, error);
                },
                NoopCleanup{});
        }
    }
}

void test_level_field_decoder_sweeps() {
    {
        PackageOwner package = make_data_layer_instance_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct DataLayerOutputs {
                uasset_data_layer_instance_info info{};
                uasset_string state_name{};
                uasset_string cvar_name{};
            };
            sweep_checked_case<DataLayerOutputs>(
                "uasset_package_decode_data_layer_instance",
                [&package](DataLayerOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_data_layer_instance(
                        package.get(), 0U, &outputs.info, &outputs.state_name, &outputs.cvar_name,
                        error);
                },
                [](DataLayerOutputs& outputs) {
                    uasset_string_release(&outputs.state_name);
                    uasset_string_release(&outputs.cvar_name);
                });
        }
    }
    {
        PackageOwner package = make_world_data_layers_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct WorldDataLayersOutputs {
                uasset_world_data_layers_fields* fields = nullptr;
            };
            sweep_checked_case<WorldDataLayersOutputs>(
                "uasset_package_decode_world_data_layers",
                [&package](WorldDataLayersOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_world_data_layers(package.get(), 0U,
                                                                   &outputs.fields, error);
                },
                [](WorldDataLayersOutputs& outputs) {
                    uasset_world_data_layers_release(outputs.fields);
                });
        }
    }
    {
        PackageOwner package = make_level_streaming_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct StreamingOutputs {
                uasset_level_streaming_fields* fields = nullptr;
            };
            sweep_checked_case<StreamingOutputs>(
                "uasset_package_decode_level_streaming",
                [&package](StreamingOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_level_streaming(package.get(), 0U, &outputs.fields,
                                                                 error);
                },
                [](StreamingOutputs& outputs) { uasset_level_streaming_release(outputs.fields); });
        }
    }
    {
        PackageOwner package = make_world_settings_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct SettingsOutputs {
                uasset_world_settings_info info{};
                uint8_t version_found = 0U;
                int32_t version = 0;
            };
            sweep_checked_case<SettingsOutputs>(
                "uasset_package_decode_world_settings",
                [&package](SettingsOutputs& outputs, uasset_error* error) {
                    return uasset_package_decode_world_settings(package.get(), 0U, &outputs.info,
                                                                &outputs.version_found,
                                                                &outputs.version, error);
                },
                NoopCleanup{});
        }
    }
    {
        PackageOwner package = make_world_partition_class_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct DiscoverOutputs {
                uint8_t has_settings = 0U;
                int32_t settings_ref = 0;
                uint8_t is_local_settings = 0U;
                uint32_t settings_export_index = 0U;
                uint8_t has_partition = 0U;
                int32_t partition_ref = 0;
            };
            sweep_checked_case<DiscoverOutputs>(
                "uasset_package_discover_world_partition",
                [&package](DiscoverOutputs& outputs, uasset_error* error) {
                    return uasset_package_discover_world_partition(
                        package.get(), 0U, &outputs.has_settings, &outputs.settings_ref,
                        &outputs.is_local_settings, &outputs.settings_export_index,
                        &outputs.has_partition, &outputs.partition_ref, error);
                },
                NoopCleanup{});
            struct ClassifyOutputs {
                uasset_world_partition_status status{};
            };
            sweep_checked_case<ClassifyOutputs>(
                "uasset_package_classify_world_partition",
                [&package](ClassifyOutputs& outputs, uasset_error* error) {
                    return uasset_package_classify_world_partition(package.get(), 0U,
                                                                   &outputs.status, error);
                },
                NoopCleanup{});
        }
    }
}

void test_world_native_exact_probes() {
    PackageOwner package = make_world_native_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_native* native = nullptr;
    CHECK(uasset_package_decode_world_native(package.get(), 0U, UASSET_WORLD_ARCHIVE_NON_LOADING,
                                             &native, nullptr) == UASSET_OK);
    if (native == nullptr) {
        return;
    }
    check_zero_alloc("uasset_world_native_persistent_level", [native](uasset_error* error) {
        const int32_t value = uasset_world_native_persistent_level(native);
        (void)value;
        uasset_error_clear(error);
        return UASSET_OK;
    });
    check_zero_alloc("uasset_world_native_current_level", [native](uasset_error* error) {
        const int32_t value = uasset_world_native_current_level(native);
        (void)value;
        uasset_error_clear(error);
        return UASSET_OK;
    });
    check_zero_alloc("uasset_world_native_native_end_offset", [native](uasset_error* error) {
        const uint64_t value = uasset_world_native_native_end_offset(native);
        (void)value;
        uasset_error_clear(error);
        return UASSET_OK;
    });
    check_zero_alloc("uasset_world_native_get_level_ref", [native](uasset_error* error) {
        int32_t ref = 99;
        const uasset_status status = uasset_world_native_get_level_ref(native, 0U, &ref, error);
        CHECK(status == UASSET_OK && ref == 0);
        return status;
    });
    check_zero_alloc("uasset_world_native_get_url", [native](uasset_error* error) {
        uasset_string url{};
        const uasset_status status = uasset_world_native_get_url(native, &url, error);
        CHECK(status == UASSET_OK && url.data != nullptr);
        uasset_string_release(&url);
        return status;
    });
    uasset_world_native_release(native);
}

void test_world_members_exact_probes() {
    PackageOwner package = make_world_members_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_members* members = nullptr;
    CHECK(uasset_package_decode_world_members(package.get(), 0U, &members, nullptr) == UASSET_OK);
    if (members == nullptr) {
        return;
    }
    check_zero_alloc("uasset_world_members_get_info", [members](uasset_error* error) {
        uasset_world_members_info info{};
        const uasset_status status = uasset_world_members_get_info(members, &info, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    check_zero_alloc("uasset_world_members_get_streaming_level", [members](uasset_error* error) {
        int32_t ref = 0;
        const uasset_status status =
            uasset_world_members_get_streaming_level(members, 0U, &ref, error);
        CHECK(status == UASSET_OK && ref == -1);
        return status;
    });
    check_zero_alloc(
        "uasset_world_members_get_extra_referenced_object", [members](uasset_error* error) {
            int32_t ref = 0;
            const uasset_status status =
                uasset_world_members_get_extra_referenced_object(members, 0U, &ref, error);
            CHECK(status == UASSET_OK && ref == -1);
            return status;
        });
    check_zero_alloc("uasset_world_members_get_layer", [members](uasset_error* error) {
        int32_t ref = 0;
        const uasset_status status = uasset_world_members_get_layer(members, 0U, &ref, error);
        CHECK(status == UASSET_OK && ref == -1);
        return status;
    });
    uasset_world_members_release(members);
}

void test_level_extras_exact_probes() {
    PackageOwner package = make_level_reflected_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_level_reflected_extras* extras = nullptr;
    CHECK(uasset_package_decode_level_reflected_extras(package.get(), 0U, &extras, nullptr) ==
          UASSET_OK);
    if (extras == nullptr) {
        return;
    }
    check_zero_alloc(
        "uasset_level_reflected_extras_get_nav_data_chunks_raw", [extras](uasset_error* error) {
            const uint8_t* data = nullptr;
            size_t size = 0U;
            const uasset_status status =
                uasset_level_reflected_extras_get_nav_data_chunks_raw(extras, &data, &size, error);
            CHECK(status == UASSET_OK && data != nullptr && size > 0U);
            return status;
        });
    check_zero_alloc("uasset_level_reflected_extras_get_static_navigable_geometry",
                     [extras](uasset_error* error) {
                         const uint8_t* data = nullptr;
                         size_t size = 0U;
                         const uasset_status status =
                             uasset_level_reflected_extras_get_static_navigable_geometry(
                                 extras, &data, &size, error);
                         CHECK(status == UASSET_OK && data != nullptr && size == 3U);
                         return status;
                     });
    check_zero_alloc("uasset_level_reflected_extras_get_world_partition_runtime_cell_path",
                     [extras](uasset_error* error) {
                         uasset_string path{};
                         const uasset_status status =
                             uasset_level_reflected_extras_get_world_partition_runtime_cell_path(
                                 extras, &path, error);
                         CHECK(status == UASSET_OK && path.data != nullptr);
                         uasset_string_release(&path);
                         return status;
                     });
    uasset_level_reflected_extras_release(extras);
}

void test_actor_exact_probes() {
    {
        PackageOwner package = make_actor_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_fields* actor = nullptr;
            CHECK(uasset_package_decode_actor_fields(package.get(), 0U, &actor, nullptr) ==
                  UASSET_OK);
            if (actor != nullptr) {
                check_zero_alloc("uasset_actor_fields_get_info", [actor](uasset_error* error) {
                    uasset_actor_fields_info info{};
                    const uasset_status status = uasset_actor_fields_get_info(actor, &info, error);
                    CHECK(status == UASSET_OK);
                    return status;
                });
                check_zero_alloc("uasset_actor_fields_get_tag", [actor](uasset_error* error) {
                    uasset_name_ref name{};
                    const uasset_status status =
                        uasset_actor_fields_get_tag(actor, 0U, &name, error);
                    CHECK(status == UASSET_OK);
                    return status;
                });
                uasset_actor_fields_release(actor);
            }
        }
    }
    {
        PackageOwner package = make_component_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_component_member_arrays* arrays = nullptr;
            CHECK(uasset_package_decode_actor_component_member_arrays(package.get(), 0U, &arrays,
                                                                      nullptr) == UASSET_OK);
            if (arrays != nullptr) {
                check_zero_alloc(
                    "uasset_actor_component_member_arrays_get_info", [arrays](uasset_error* error) {
                        uasset_actor_component_member_arrays_info info{};
                        const uasset_status status =
                            uasset_actor_component_member_arrays_get_info(arrays, &info, error);
                        CHECK(status == UASSET_OK);
                        return status;
                    });
                check_zero_alloc("uasset_actor_component_member_arrays_get_asset_user_data",
                                 [arrays](uasset_error* error) {
                                     int32_t ref = 0;
                                     const uasset_status status =
                                         uasset_actor_component_member_arrays_get_asset_user_data(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == UASSET_OK && ref == 1);
                                     return status;
                                 });
                uasset_actor_component_member_arrays_release(arrays);
            }
        }
    }
    {
        PackageOwner package = make_actor_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_member_arrays* arrays = nullptr;
            CHECK(uasset_package_decode_actor_member_arrays(package.get(), 0U, &arrays, nullptr) ==
                  UASSET_OK);
            if (arrays != nullptr) {
                check_zero_alloc("uasset_actor_member_arrays_get_info",
                                 [arrays](uasset_error* error) {
                                     uasset_actor_member_arrays_info info{};
                                     const uasset_status status =
                                         uasset_actor_member_arrays_get_info(arrays, &info, error);
                                     CHECK(status == UASSET_OK);
                                     return status;
                                 });
                check_zero_alloc(
                    "uasset_actor_member_arrays_get_child", [arrays](uasset_error* error) {
                        int32_t ref = 0;
                        const uasset_status status =
                            uasset_actor_member_arrays_get_child(arrays, 0U, &ref, error);
                        CHECK(status == UASSET_OK && ref == 1);
                        return status;
                    });
                check_zero_alloc("uasset_actor_member_arrays_get_instance_component",
                                 [arrays](uasset_error* error) {
                                     int32_t ref = 0;
                                     const uasset_status status =
                                         uasset_actor_member_arrays_get_instance_component(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == UASSET_OK && ref == 0);
                                     return status;
                                 });
                check_zero_alloc("uasset_actor_member_arrays_get_blueprint_created_component",
                                 [arrays](uasset_error* error) {
                                     int32_t ref = 0;
                                     const uasset_status status =
                                         uasset_actor_member_arrays_get_blueprint_created_component(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == UASSET_OK && ref == 2);
                                     return status;
                                 });
                check_zero_alloc(
                    "uasset_actor_member_arrays_get_layer", [arrays](uasset_error* error) {
                        uasset_name_ref name{};
                        const uasset_status status =
                            uasset_actor_member_arrays_get_layer(arrays, 0U, &name, error);
                        CHECK(status == UASSET_OK);
                        return status;
                    });
                check_zero_alloc("uasset_actor_member_arrays_get_data_layer_asset_info",
                                 [arrays](uasset_error* error) {
                                     uasset_actor_soft_path_info info{};
                                     const uasset_status status =
                                         uasset_actor_member_arrays_get_data_layer_asset_info(
                                             arrays, 0U, &info, error);
                                     CHECK(status == UASSET_OK);
                                     return status;
                                 });
                check_zero_alloc("uasset_actor_member_arrays_get_data_layer_asset_path",
                                 [arrays](uasset_error* error) {
                                     uasset_string path{};
                                     const uasset_status status =
                                         uasset_actor_member_arrays_get_data_layer_asset_path(
                                             arrays, 0U, &path, error);
                                     CHECK(status == UASSET_OK);
                                     uasset_string_release(&path);
                                     return status;
                                 });
                uasset_actor_member_arrays_release(arrays);
            }
        }
    }
}

void test_umg_data_layer_streaming_exact_probes() {
    {
        PackageOwner package = make_umg_tree_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_umg_widget_tree* tree = nullptr;
            CHECK(uasset_package_decode_umg_widget_tree(package.get(), 0U, &tree, nullptr) ==
                  UASSET_OK);
            if (tree != nullptr) {
                check_zero_alloc("uasset_umg_widget_tree_get_info", [tree](uasset_error* error) {
                    uasset_umg_widget_tree_info info{};
                    const uasset_status status =
                        uasset_umg_widget_tree_get_info(tree, &info, error);
                    CHECK(status == UASSET_OK);
                    return status;
                });
                check_zero_alloc(
                    "uasset_umg_widget_tree_get_all_widget", [tree](uasset_error* error) {
                        int32_t ref = 0;
                        const uasset_status status =
                            uasset_umg_widget_tree_get_all_widget(tree, 0U, &ref, error);
                        CHECK(status == UASSET_OK);
                        return status;
                    });
                uasset_umg_widget_tree_release(tree);
            }
        }
    }
    {
        PackageOwner package = make_world_data_layers_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_data_layers_fields* fields = nullptr;
            CHECK(uasset_package_decode_world_data_layers(package.get(), 0U, &fields, nullptr) ==
                  UASSET_OK);
            if (fields != nullptr) {
                check_zero_alloc("uasset_world_data_layers_get_info",
                                 [fields](uasset_error* error) {
                                     uasset_world_data_layers_info info{};
                                     const uasset_status status =
                                         uasset_world_data_layers_get_info(fields, &info, error);
                                     CHECK(status == UASSET_OK);
                                     return status;
                                 });
                check_zero_alloc("uasset_world_data_layers_get_data_layer_instance",
                                 [fields](uasset_error* error) {
                                     int32_t ref = 0;
                                     const uasset_status status =
                                         uasset_world_data_layers_get_data_layer_instance(
                                             fields, 0U, &ref, error);
                                     CHECK(status == UASSET_OK && ref == -1);
                                     return status;
                                 });
                uasset_world_data_layers_release(fields);
            }
        }
    }
    {
        PackageOwner package = make_level_streaming_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_level_streaming_fields* fields = nullptr;
            CHECK(uasset_package_decode_level_streaming(package.get(), 0U, &fields, nullptr) ==
                  UASSET_OK);
            if (fields != nullptr) {
                check_zero_alloc("uasset_level_streaming_get_info", [fields](uasset_error* error) {
                    uasset_level_streaming_info info{};
                    const uasset_status status =
                        uasset_level_streaming_get_info(fields, &info, error);
                    CHECK(status == UASSET_OK);
                    return status;
                });
                check_zero_alloc(
                    "uasset_level_streaming_get_lod_name", [fields](uasset_error* error) {
                        uasset_name_ref name{};
                        const uasset_status status =
                            uasset_level_streaming_get_lod_name(fields, 0U, &name, error);
                        CHECK(status == UASSET_OK);
                        return status;
                    });
                check_zero_alloc("uasset_level_streaming_get_world_asset_subpath",
                                 [fields](uasset_error* error) {
                                     uasset_string subpath{};
                                     const uasset_status status =
                                         uasset_level_streaming_get_world_asset_subpath(
                                             fields, &subpath, error);
                                     CHECK(status == UASSET_OK && subpath.data != nullptr);
                                     uasset_string_release(&subpath);
                                     return status;
                                 });
                check_zero_alloc(
                    "uasset_level_streaming_get_transform_raw", [fields](uasset_error* error) {
                        const uint8_t* data = nullptr;
                        size_t size = 0U;
                        const uasset_status status =
                            uasset_level_streaming_get_transform_raw(fields, &data, &size, error);
                        CHECK(status == UASSET_OK);
                        return status;
                    });
                uasset_level_streaming_release(fields);
            }
        }
    }
}

} // namespace

int main() {
    test_world_decoder_sweeps();
    test_actor_and_umg_decoder_sweeps();
    test_level_field_decoder_sweeps();
    test_world_native_exact_probes();
    test_world_members_exact_probes();
    test_level_extras_exact_probes();
    test_actor_exact_probes();
    test_umg_data_layer_streaming_exact_probes();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_objects_sweeps_tests\n");
        return 0;
    }
    return 1;
}
