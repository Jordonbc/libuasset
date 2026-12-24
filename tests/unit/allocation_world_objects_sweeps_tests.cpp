#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "support/world_allocation_fixtures.h"
#include "support/world_allocation_partition_fixtures.h"

using world_allocation::NoopCleanup;
using world_allocation::PackageOwner;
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
using world_allocation::sweep_checked_case;

namespace {

void test_world_decoder_sweeps() {
    {
        PackageOwner package = make_world_prefix_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct PrefixOutputs {
                lu_world_prefix_info info{};
            };
            sweep_checked_case<PrefixOutputs>(
                "lu_package_decode_world_prefix",
                [&package](PrefixOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_prefix(package.get(), 0U, &outputs.info, error);
                },
                NoopCleanup{});
        }
    }
    {
        PackageOwner package = make_world_native_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct NativeOutputs {
                lu_world_native* native = nullptr;
            };
            sweep_checked_case<NativeOutputs>(
                "lu_package_decode_world_native",
                [&package](NativeOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_native(
                        package.get(), 0U, LU_WORLD_ARCHIVE_NON_LOADING, &outputs.native, error);
                },
                [](NativeOutputs& outputs) { lu_world_native_release(outputs.native); });
        }
    }
    {
        PackageOwner package = make_world_members_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct MembersOutputs {
                lu_world_members* members = nullptr;
            };
            sweep_checked_case<MembersOutputs>(
                "lu_package_decode_world_members",
                [&package](MembersOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_members(package.get(), 0U, &outputs.members,
                                                           error);
                },
                [](MembersOutputs& outputs) { lu_world_members_release(outputs.members); });
        }
    }
    {
        PackageOwner package = make_level_reflected_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct LevelInfoOutputs {
                lu_level_reflected_info info{};
            };
            sweep_checked_case<LevelInfoOutputs>(
                "lu_package_decode_level_reflected",
                [&package](LevelInfoOutputs& outputs, lu_error* error) {
                    return lu_package_decode_level_reflected(package.get(), 0U, &outputs.info,
                                                             error);
                },
                NoopCleanup{});
            struct ExtrasOutputs {
                lu_level_reflected_extras* extras = nullptr;
            };
            sweep_checked_case<ExtrasOutputs>(
                "lu_package_decode_level_reflected_extras",
                [&package](ExtrasOutputs& outputs, lu_error* error) {
                    return lu_package_decode_level_reflected_extras(package.get(), 0U,
                                                                    &outputs.extras, error);
                },
                [](ExtrasOutputs& outputs) {
                    lu_level_reflected_extras_release(outputs.extras);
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
                lu_actor_fields* actor = nullptr;
            };
            sweep_checked_case<ActorOutputs>(
                "lu_package_decode_actor_fields",
                [&package](ActorOutputs& outputs, lu_error* error) {
                    return lu_package_decode_actor_fields(package.get(), 0U, &outputs.actor,
                                                          error);
                },
                [](ActorOutputs& outputs) { lu_actor_fields_release(outputs.actor); });
        }
    }
    {
        PackageOwner package = make_actor_component_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ComponentFieldsOutputs {
                lu_actor_component_fields_info info{};
            };
            sweep_checked_case<ComponentFieldsOutputs>(
                "lu_package_decode_actor_component_fields",
                [&package](ComponentFieldsOutputs& outputs, lu_error* error) {
                    return lu_package_decode_actor_component_fields(package.get(), 0U,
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
                lu_actor_member_arrays* arrays = nullptr;
            };
            sweep_checked_case<MemberArraysOutputs>(
                "lu_package_decode_actor_member_arrays",
                [&package](MemberArraysOutputs& outputs, lu_error* error) {
                    return lu_package_decode_actor_member_arrays(package.get(), 0U,
                                                                 &outputs.arrays, error);
                },
                [](MemberArraysOutputs& outputs) {
                    lu_actor_member_arrays_release(outputs.arrays);
                });
        }
    }
    {
        PackageOwner package = make_component_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct ComponentArraysOutputs {
                lu_actor_component_member_arrays* arrays = nullptr;
            };
            sweep_checked_case<ComponentArraysOutputs>(
                "lu_package_decode_actor_component_member_arrays",
                [&package](ComponentArraysOutputs& outputs, lu_error* error) {
                    return lu_package_decode_actor_component_member_arrays(
                        package.get(), 0U, &outputs.arrays, error);
                },
                [](ComponentArraysOutputs& outputs) {
                    lu_actor_component_member_arrays_release(outputs.arrays);
                });
        }
    }
    {
        PackageOwner package = make_umg_tree_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct TreeOutputs {
                lu_umg_widget_tree* tree = nullptr;
            };
            sweep_checked_case<TreeOutputs>(
                "lu_package_decode_umg_widget_tree",
                [&package](TreeOutputs& outputs, lu_error* error) {
                    return lu_package_decode_umg_widget_tree(package.get(), 0U, &outputs.tree,
                                                             error);
                },
                [](TreeOutputs& outputs) { lu_umg_widget_tree_release(outputs.tree); });
        }
    }
    {
        PackageOwner package = make_umg_ref_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct TreeRefOutputs {
                lu_umg_widget_tree_ref_info info{};
            };
            sweep_checked_case<TreeRefOutputs>(
                "lu_package_decode_umg_widget_tree_ref",
                [&package](TreeRefOutputs& outputs, lu_error* error) {
                    return lu_package_decode_umg_widget_tree_ref(package.get(), 0U, &outputs.info,
                                                                 error);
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
                lu_data_layer_instance_info info{};
                lu_string state_name{};
                lu_string cvar_name{};
            };
            sweep_checked_case<DataLayerOutputs>(
                "lu_package_decode_data_layer_instance",
                [&package](DataLayerOutputs& outputs, lu_error* error) {
                    return lu_package_decode_data_layer_instance(
                        package.get(), 0U, &outputs.info, &outputs.state_name, &outputs.cvar_name,
                        error);
                },
                [](DataLayerOutputs& outputs) {
                    lu_string_release(&outputs.state_name);
                    lu_string_release(&outputs.cvar_name);
                });
        }
    }
    {
        PackageOwner package = make_world_data_layers_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct WorldDataLayersOutputs {
                lu_world_data_layers_fields* fields = nullptr;
            };
            sweep_checked_case<WorldDataLayersOutputs>(
                "lu_package_decode_world_data_layers",
                [&package](WorldDataLayersOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_data_layers(package.get(), 0U, &outputs.fields,
                                                               error);
                },
                [](WorldDataLayersOutputs& outputs) {
                    lu_world_data_layers_release(outputs.fields);
                });
        }
    }
    {
        PackageOwner package = make_level_streaming_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct StreamingOutputs {
                lu_level_streaming_fields* fields = nullptr;
            };
            sweep_checked_case<StreamingOutputs>(
                "lu_package_decode_level_streaming",
                [&package](StreamingOutputs& outputs, lu_error* error) {
                    return lu_package_decode_level_streaming(package.get(), 0U, &outputs.fields,
                                                             error);
                },
                [](StreamingOutputs& outputs) {
                    lu_level_streaming_release(outputs.fields);
                });
        }
    }
    {
        PackageOwner package = make_world_settings_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            struct SettingsOutputs {
                lu_world_settings_info info{};
                uint8_t version_found = 0U;
                int32_t version = 0;
            };
            sweep_checked_case<SettingsOutputs>(
                "lu_package_decode_world_settings",
                [&package](SettingsOutputs& outputs, lu_error* error) {
                    return lu_package_decode_world_settings(
                        package.get(), 0U, &outputs.info, &outputs.version_found,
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
                "lu_package_discover_world_partition",
                [&package](DiscoverOutputs& outputs, lu_error* error) {
                    return lu_package_discover_world_partition(
                        package.get(), 0U, &outputs.has_settings, &outputs.settings_ref,
                        &outputs.is_local_settings, &outputs.settings_export_index,
                        &outputs.has_partition, &outputs.partition_ref, error);
                },
                NoopCleanup{});
            struct ClassifyOutputs {
                lu_world_partition_status status{};
            };
            sweep_checked_case<ClassifyOutputs>(
                "lu_package_classify_world_partition",
                [&package](ClassifyOutputs& outputs, lu_error* error) {
                    return lu_package_classify_world_partition(package.get(), 0U,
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
    lu_world_native* native = nullptr;
    CHECK(lu_package_decode_world_native(package.get(), 0U, LU_WORLD_ARCHIVE_NON_LOADING,
                                         &native, nullptr) == LU_OK);
    if (native == nullptr) {
        return;
    }
    check_zero_alloc("lu_world_native_persistent_level", [native](lu_error* error) {
        const int32_t value = lu_world_native_persistent_level(native);
        (void)value;
        lu_error_clear(error);
        return LU_OK;
    });
    check_zero_alloc("lu_world_native_current_level", [native](lu_error* error) {
        const int32_t value = lu_world_native_current_level(native);
        (void)value;
        lu_error_clear(error);
        return LU_OK;
    });
    check_zero_alloc("lu_world_native_native_end_offset", [native](lu_error* error) {
        const uint64_t value = lu_world_native_native_end_offset(native);
        (void)value;
        lu_error_clear(error);
        return LU_OK;
    });
    check_zero_alloc("lu_world_native_get_level_ref", [native](lu_error* error) {
        int32_t ref = 99;
        const lu_status status = lu_world_native_get_level_ref(native, 0U, &ref, error);
        CHECK(status == LU_OK && ref == 0);
        return status;
    });
    check_zero_alloc("lu_world_native_get_url", [native](lu_error* error) {
        lu_string url{};
        const lu_status status = lu_world_native_get_url(native, &url, error);
        CHECK(status == LU_OK && url.data != nullptr);
        lu_string_release(&url);
        return status;
    });
    lu_world_native_release(native);
}

void test_world_members_exact_probes() {
    PackageOwner package = make_world_members_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_world_members* members = nullptr;
    CHECK(lu_package_decode_world_members(package.get(), 0U, &members, nullptr) == LU_OK);
    if (members == nullptr) {
        return;
    }
    check_zero_alloc("lu_world_members_get_info", [members](lu_error* error) {
        lu_world_members_info info{};
        const lu_status status = lu_world_members_get_info(members, &info, error);
        CHECK(status == LU_OK);
        return status;
    });
    check_zero_alloc("lu_world_members_get_streaming_level", [members](lu_error* error) {
        int32_t ref = 0;
        const lu_status status =
            lu_world_members_get_streaming_level(members, 0U, &ref, error);
        CHECK(status == LU_OK && ref == -1);
        return status;
    });
    check_zero_alloc("lu_world_members_get_extra_referenced_object", [members](lu_error* error) {
        int32_t ref = 0;
        const lu_status status =
            lu_world_members_get_extra_referenced_object(members, 0U, &ref, error);
        CHECK(status == LU_OK && ref == -1);
        return status;
    });
    check_zero_alloc("lu_world_members_get_layer", [members](lu_error* error) {
        int32_t ref = 0;
        const lu_status status = lu_world_members_get_layer(members, 0U, &ref, error);
        CHECK(status == LU_OK && ref == -1);
        return status;
    });
    lu_world_members_release(members);
}

void test_level_extras_exact_probes() {
    PackageOwner package = make_level_reflected_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_level_reflected_extras* extras = nullptr;
    CHECK(lu_package_decode_level_reflected_extras(package.get(), 0U, &extras, nullptr) == LU_OK);
    if (extras == nullptr) {
        return;
    }
    check_zero_alloc("lu_level_reflected_extras_get_nav_data_chunks_raw",
                     [extras](lu_error* error) {
                         const uint8_t* data = nullptr;
                         size_t size = 0U;
                         const lu_status status =
                             lu_level_reflected_extras_get_nav_data_chunks_raw(extras, &data,
                                                                               &size, error);
                         CHECK(status == LU_OK && data != nullptr && size > 0U);
                         return status;
                     });
    check_zero_alloc("lu_level_reflected_extras_get_static_navigable_geometry",
                     [extras](lu_error* error) {
                         const uint8_t* data = nullptr;
                         size_t size = 0U;
                         const lu_status status =
                             lu_level_reflected_extras_get_static_navigable_geometry(
                                 extras, &data, &size, error);
                         CHECK(status == LU_OK && data != nullptr && size == 3U);
                         return status;
                     });
    check_zero_alloc("lu_level_reflected_extras_get_world_partition_runtime_cell_path",
                     [extras](lu_error* error) {
                         lu_string path{};
                         const lu_status status =
                             lu_level_reflected_extras_get_world_partition_runtime_cell_path(
                                 extras, &path, error);
                         CHECK(status == LU_OK && path.data != nullptr);
                         lu_string_release(&path);
                         return status;
                     });
    lu_level_reflected_extras_release(extras);
}

void test_actor_exact_probes() {
    {
        PackageOwner package = make_actor_fields_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_actor_fields* actor = nullptr;
            CHECK(lu_package_decode_actor_fields(package.get(), 0U, &actor, nullptr) == LU_OK);
            if (actor != nullptr) {
                check_zero_alloc("lu_actor_fields_get_info", [actor](lu_error* error) {
                    lu_actor_fields_info info{};
                    const lu_status status = lu_actor_fields_get_info(actor, &info, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_actor_fields_get_tag", [actor](lu_error* error) {
                    lu_name_ref name{};
                    const lu_status status = lu_actor_fields_get_tag(actor, 0U, &name, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                lu_actor_fields_release(actor);
            }
        }
    }
    {
        PackageOwner package = make_component_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_actor_component_member_arrays* arrays = nullptr;
            CHECK(lu_package_decode_actor_component_member_arrays(package.get(), 0U, &arrays,
                                                                  nullptr) == LU_OK);
            if (arrays != nullptr) {
                check_zero_alloc("lu_actor_component_member_arrays_get_info",
                                 [arrays](lu_error* error) {
                                     lu_actor_component_member_arrays_info info{};
                                     const lu_status status =
                                         lu_actor_component_member_arrays_get_info(arrays, &info,
                                                                                   error);
                                     CHECK(status == LU_OK);
                                     return status;
                                 });
                check_zero_alloc("lu_actor_component_member_arrays_get_asset_user_data",
                                 [arrays](lu_error* error) {
                                     int32_t ref = 0;
                                     const lu_status status =
                                         lu_actor_component_member_arrays_get_asset_user_data(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == LU_OK && ref == 1);
                                     return status;
                                 });
                lu_actor_component_member_arrays_release(arrays);
            }
        }
    }
    {
        PackageOwner package = make_actor_member_arrays_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_actor_member_arrays* arrays = nullptr;
            CHECK(lu_package_decode_actor_member_arrays(package.get(), 0U, &arrays, nullptr) ==
                  LU_OK);
            if (arrays != nullptr) {
                check_zero_alloc("lu_actor_member_arrays_get_info", [arrays](lu_error* error) {
                    lu_actor_member_arrays_info info{};
                    const lu_status status = lu_actor_member_arrays_get_info(arrays, &info, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_actor_member_arrays_get_child", [arrays](lu_error* error) {
                    int32_t ref = 0;
                    const lu_status status =
                        lu_actor_member_arrays_get_child(arrays, 0U, &ref, error);
                    CHECK(status == LU_OK && ref == 1);
                    return status;
                });
                check_zero_alloc("lu_actor_member_arrays_get_instance_component",
                                 [arrays](lu_error* error) {
                                     int32_t ref = 0;
                                     const lu_status status =
                                         lu_actor_member_arrays_get_instance_component(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == LU_OK && ref == 0);
                                     return status;
                                 });
                check_zero_alloc("lu_actor_member_arrays_get_blueprint_created_component",
                                 [arrays](lu_error* error) {
                                     int32_t ref = 0;
                                     const lu_status status =
                                         lu_actor_member_arrays_get_blueprint_created_component(
                                             arrays, 0U, &ref, error);
                                     CHECK(status == LU_OK && ref == 2);
                                     return status;
                                 });
                check_zero_alloc("lu_actor_member_arrays_get_layer", [arrays](lu_error* error) {
                    lu_name_ref name{};
                    const lu_status status =
                        lu_actor_member_arrays_get_layer(arrays, 0U, &name, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_actor_member_arrays_get_data_layer_asset_info",
                                 [arrays](lu_error* error) {
                                     lu_actor_soft_path_info info{};
                                     const lu_status status =
                                         lu_actor_member_arrays_get_data_layer_asset_info(
                                             arrays, 0U, &info, error);
                                     CHECK(status == LU_OK);
                                     return status;
                                 });
                check_zero_alloc("lu_actor_member_arrays_get_data_layer_asset_path",
                                 [arrays](lu_error* error) {
                                     lu_string path{};
                                     const lu_status status =
                                         lu_actor_member_arrays_get_data_layer_asset_path(
                                             arrays, 0U, &path, error);
                                     CHECK(status == LU_OK);
                                     lu_string_release(&path);
                                     return status;
                                 });
                lu_actor_member_arrays_release(arrays);
            }
        }
    }
}

void test_umg_data_layer_streaming_exact_probes() {
    {
        PackageOwner package = make_umg_tree_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_umg_widget_tree* tree = nullptr;
            CHECK(lu_package_decode_umg_widget_tree(package.get(), 0U, &tree, nullptr) == LU_OK);
            if (tree != nullptr) {
                check_zero_alloc("lu_umg_widget_tree_get_info", [tree](lu_error* error) {
                    lu_umg_widget_tree_info info{};
                    const lu_status status = lu_umg_widget_tree_get_info(tree, &info, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_umg_widget_tree_get_all_widget", [tree](lu_error* error) {
                    int32_t ref = 0;
                    const lu_status status =
                        lu_umg_widget_tree_get_all_widget(tree, 0U, &ref, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                lu_umg_widget_tree_release(tree);
            }
        }
    }
    {
        PackageOwner package = make_world_data_layers_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_world_data_layers_fields* fields = nullptr;
            CHECK(lu_package_decode_world_data_layers(package.get(), 0U, &fields, nullptr) ==
                  LU_OK);
            if (fields != nullptr) {
                check_zero_alloc("lu_world_data_layers_get_info", [fields](lu_error* error) {
                    lu_world_data_layers_info info{};
                    const lu_status status = lu_world_data_layers_get_info(fields, &info, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_world_data_layers_get_data_layer_instance",
                                 [fields](lu_error* error) {
                                     int32_t ref = 0;
                                     const lu_status status =
                                         lu_world_data_layers_get_data_layer_instance(
                                             fields, 0U, &ref, error);
                                     CHECK(status == LU_OK && ref == -1);
                                     return status;
                                 });
                lu_world_data_layers_release(fields);
            }
        }
    }
    {
        PackageOwner package = make_level_streaming_package();
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_level_streaming_fields* fields = nullptr;
            CHECK(lu_package_decode_level_streaming(package.get(), 0U, &fields, nullptr) ==
                  LU_OK);
            if (fields != nullptr) {
                check_zero_alloc("lu_level_streaming_get_info", [fields](lu_error* error) {
                    lu_level_streaming_info info{};
                    const lu_status status = lu_level_streaming_get_info(fields, &info, error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_level_streaming_get_lod_name", [fields](lu_error* error) {
                    lu_name_ref name{};
                    const lu_status status = lu_level_streaming_get_lod_name(fields, 0U, &name,
                                                                             error);
                    CHECK(status == LU_OK);
                    return status;
                });
                check_zero_alloc("lu_level_streaming_get_world_asset_subpath",
                                 [fields](lu_error* error) {
                                     lu_string subpath{};
                                     const lu_status status =
                                         lu_level_streaming_get_world_asset_subpath(fields,
                                                                                    &subpath,
                                                                                    error);
                                     CHECK(status == LU_OK && subpath.data != nullptr);
                                     lu_string_release(&subpath);
                                     return status;
                                 });
                check_zero_alloc("lu_level_streaming_get_transform_raw",
                                 [fields](lu_error* error) {
                                     const uint8_t* data = nullptr;
                                     size_t size = 0U;
                                     const lu_status status =
                                         lu_level_streaming_get_transform_raw(fields, &data,
                                                                               &size, error);
                                     CHECK(status == LU_OK);
                                     return status;
                                 });
                lu_level_streaming_release(fields);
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
