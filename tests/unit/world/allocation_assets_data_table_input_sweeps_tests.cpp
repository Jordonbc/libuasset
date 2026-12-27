// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_assets_ai_table_fixtures.h"
#include "support/allocation/allocation_assets_data_inspection_fixtures.h"
#include <libuasset/advanced/package/name_types.h>

#include <libuasset/advanced/assets/ai_input_assets.h>
#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/property/values.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace allocation_assets_fixtures;

namespace ai_table = allocation_ai_table_fixtures;
namespace data_fixtures = allocation_data_inspection_fixtures;

namespace {

void test_ai_package_decodes() {
    PackageOwner behavior_package = ai_table::make_behavior_tree_package();
    CHECK(behavior_package != nullptr);
    if (behavior_package != nullptr) {
        struct BehaviorOutputs {
            uasset_behavior_tree_fields_info info{};
        };
        sweep_assets_case<BehaviorOutputs>(
            "uasset_package_decode_behavior_tree_fields", BehaviorOutputs{},
            [&behavior_package](BehaviorOutputs& out, uasset_error* error) {
                return uasset_package_decode_behavior_tree_fields(behavior_package.get(), 0U,
                                                                  &out.info, error);
            },
            [](const BehaviorOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.has_root_node == 1U);
                CHECK(out.info.has_blackboard_asset == 1U);
                CHECK(out.info.root_node_ref == 1);
                CHECK(out.info.blackboard_asset_ref == 0);
            },
            [](BehaviorOutputs&) {}, true);
    }

    PackageOwner blackboard_package = ai_table::make_blackboard_data_package();
    CHECK(blackboard_package != nullptr);
    if (blackboard_package != nullptr) {
        struct BlackboardOutputs {
            uasset_blackboard_data_fields_info info{};
        };
        sweep_assets_case<BlackboardOutputs>(
            "uasset_package_decode_blackboard_data_fields", BlackboardOutputs{},
            [&blackboard_package](BlackboardOutputs& out, uasset_error* error) {
                return uasset_package_decode_blackboard_data_fields(blackboard_package.get(), 0U,
                                                                    &out.info, error);
            },
            [](const BlackboardOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.has_parent == 1U && out.info.parent_ref == 1);
                CHECK(out.info.has_keys == 1U && out.info.keys_count == 2U);
                CHECK(out.info.keys_offset > 0U && out.info.keys_size == 12U);
                CHECK(out.info.has_synchronized_keys_field == 1U);
                CHECK(out.info.synchronized_keys == 1U);
            },
            [](BlackboardOutputs&) {}, true);
    }

    PackageOwner mapping_package = ai_table::make_input_mapping_context_package();
    CHECK(mapping_package != nullptr);
    if (mapping_package != nullptr) {
        struct MappingOutputs {
            uasset_input_mapping_context_info info{};
        };
        sweep_assets_case<MappingOutputs>(
            "uasset_package_decode_input_mapping_context", MappingOutputs{},
            [&mapping_package](MappingOutputs& out, uasset_error* error) {
                return uasset_package_decode_input_mapping_context(mapping_package.get(), 0U,
                                                                   &out.info, error);
            },
            [](const MappingOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.info.struct_size == sizeof(out.info));
                CHECK(out.info.has_mappings == 1U && out.info.mappings_count == 2U);
                CHECK(out.info.mappings_size == 9U && out.info.mappings_offset > 0U);
                CHECK(out.info.has_default_key_mappings == 1U);
                CHECK(out.info.default_key_mappings_size == 7U);
                CHECK(out.info.default_key_mappings_offset > out.info.mappings_offset);
            },
            [](MappingOutputs&) {}, true);
    }

    PackageOwner action_package = make_input_action_package();
    CHECK(action_package != nullptr);
    if (action_package != nullptr) {
        struct ActionOutputs {
            uasset_input_action* action = nullptr;
        };
        sweep_assets_case<ActionOutputs>(
            "uasset_package_decode_input_action", ActionOutputs{},
            [&action_package](ActionOutputs& out, uasset_error* error) {
                return uasset_package_decode_input_action(action_package.get(), 0U, &out.action,
                                                          error);
            },
            [](const ActionOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.action != nullptr);
                if (out.action == nullptr) {
                    return;
                }
                uasset_input_action_info info{};
                CHECK(uasset_input_action_get_info(out.action, &info, nullptr) == UASSET_OK);
                CHECK(info.struct_size == sizeof(info));
                CHECK(info.trigger_count == 2U && info.modifier_count == 1U);
                CHECK(info.has_triggers == 1U && info.has_modifiers == 1U);
            },
            [](ActionOutputs& out) {
                if (out.action != nullptr) {
                    uasset_input_action_release(out.action);
                }
            },
            true);
    }

    PackageOwner asset_package = data_fixtures::make_data_asset_package();
    CHECK(asset_package != nullptr);
    if (asset_package != nullptr) {
        struct AssetOutputs {
            uasset_data_asset* asset = nullptr;
        };
        sweep_assets_case<AssetOutputs>(
            "uasset_package_decode_data_asset", AssetOutputs{},
            [&asset_package](AssetOutputs& out, uasset_error* error) {
                return uasset_package_decode_data_asset(asset_package.get(), 0U, &out.asset, error);
            },
            [](const AssetOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.asset != nullptr);
                if (out.asset == nullptr) {
                    return;
                }
                uasset_data_asset_info info{};
                CHECK(uasset_data_asset_get_info(out.asset, &info, nullptr) == UASSET_OK);
                CHECK(info.struct_size == sizeof(info));
                CHECK(info.property_count == 3U);
                CHECK(info.has_asset_bundle_data == 1U);
            },
            [](AssetOutputs& out) {
                if (out.asset != nullptr) {
                    uasset_data_asset_release(out.asset);
                }
            },
            true);
    }
}

void test_input_action_getters() {
    PackageOwner package = make_input_action_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_input_action* action = nullptr;
    CHECK(uasset_package_decode_input_action(package.get(), 0U, &action, nullptr) == UASSET_OK);
    CHECK(action != nullptr);
    if (action == nullptr) {
        return;
    }

    struct InfoOutputs {
        uasset_input_action_info info{};
    };
    sweep_assets_case<InfoOutputs>(
        "uasset_input_action_get_info", InfoOutputs{},
        [action](InfoOutputs& out, uasset_error* error) {
            return uasset_input_action_get_info(action, &out.info, error);
        },
        [](const InfoOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.trigger_count == 2U && out.info.modifier_count == 1U);
            CHECK(out.info.has_triggers == 1U && out.info.has_modifiers == 1U);
        },
        [](InfoOutputs&) {}, false);

    struct RefOutputs {
        std::int32_t ref = 0;
    };
    RefOutputs ref_before{};
    ref_before.ref = 99;
    sweep_assets_case<RefOutputs>(
        "uasset_input_action_get_trigger", ref_before,
        [action](RefOutputs& out, uasset_error* error) {
            return uasset_input_action_get_trigger(action, 1U, &out.ref, error);
        },
        [](const RefOutputs& out, const allocation_test::SweepResult&) { CHECK(out.ref == 0); },
        [](RefOutputs&) {}, false);
    sweep_assets_case<RefOutputs>(
        "uasset_input_action_get_modifier", ref_before,
        [action](RefOutputs& out, uasset_error* error) {
            return uasset_input_action_get_modifier(action, 0U, &out.ref, error);
        },
        [](const RefOutputs& out, const allocation_test::SweepResult&) { CHECK(out.ref == 0); },
        [](RefOutputs&) {}, false);

    uasset_input_action_release(action);
}

void test_data_table_rows_and_values() {
    PackageOwner package = ai_table::make_resolved_data_table_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    struct RowsOutputs {
        uasset_data_table_rows* rows = nullptr;
    };
    sweep_assets_case<RowsOutputs>(
        "uasset_package_decode_data_table_rows", RowsOutputs{},
        [&package](RowsOutputs& out, uasset_error* error) {
            return uasset_package_decode_data_table_rows(package.get(), 0U, &out.rows, error);
        },
        [](const RowsOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.rows != nullptr);
            CHECK(uasset_data_table_rows_count(out.rows) == 1U);
        },
        [](RowsOutputs& out) {
            if (out.rows != nullptr) {
                uasset_data_table_rows_release(out.rows);
            }
        },
        true);

    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr);
    if (rows == nullptr) {
        return;
    }

    struct RowGetOutputs {
        uasset_name_ref name{};
        std::uint64_t offset = 0U;
        std::uint64_t length = 0U;
    };
    sweep_assets_case<RowGetOutputs>(
        "uasset_data_table_rows_get", RowGetOutputs{},
        [rows](RowGetOutputs& out, uasset_error* error) {
            return uasset_data_table_rows_get(rows, 0U, &out.name, &out.offset, &out.length, error);
        },
        [](const RowGetOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.name.index == static_cast<std::int32_t>(ai_table::RT_ROW1));
            CHECK(out.name.number == 0);
            CHECK(out.offset > 0U && out.length > 0U);
        },
        [](RowGetOutputs&) {}, false);

    struct RowStructOutputs {
        uasset_data_table_row_struct_info info{};
    };
    sweep_assets_case<RowStructOutputs>(
        "uasset_data_table_rows_get_row_struct", RowStructOutputs{},
        [rows](RowStructOutputs& out, uasset_error* error) {
            return uasset_data_table_rows_get_row_struct(rows, &out.info, error);
        },
        [](const RowStructOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_property == 1U && out.info.is_null == 0U);
            CHECK(out.info.package_index == ai_table::GStructExportReference);
            CHECK(out.info.property_ordinal == 0U);
        },
        [](RowStructOutputs&) {}, false);

    struct ValuesOutputs {
        uasset_data_table_row_values* values = nullptr;
    };
    sweep_assets_case<ValuesOutputs>(
        "uasset_package_decode_data_table_row_values_resolved", ValuesOutputs{},
        [&package, rows](ValuesOutputs& out, uasset_error* error) {
            return uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U,
                                                                        &out.values, error);
        },
        [](const ValuesOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.values != nullptr);
            CHECK(uasset_data_table_row_values_count(out.values) == 2U);
        },
        [](ValuesOutputs& out) {
            if (out.values != nullptr) {
                uasset_data_table_row_values_release(out.values);
            }
        },
        true);
    sweep_assets_case<ValuesOutputs>(
        "uasset_package_decode_data_table_row_values_resolved_with_context", ValuesOutputs{},
        [&package, rows](ValuesOutputs& out, uasset_error* error) {
            return uasset_package_decode_data_table_row_values_resolved_with_context(
                package.get(), rows, 0U, nullptr, &out.values, error);
        },
        [](const ValuesOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.values != nullptr);
            CHECK(uasset_data_table_row_values_count(out.values) == 2U);
        },
        [](ValuesOutputs& out) {
            if (out.values != nullptr) {
                uasset_data_table_row_values_release(out.values);
            }
        },
        true);

    uasset_data_table_row_values* values = nullptr;
    CHECK(uasset_package_decode_data_table_row_values_resolved(package.get(), rows, 0U, &values,
                                                               nullptr) == UASSET_OK);
    CHECK(values != nullptr);
    if (values != nullptr) {
        struct FieldOutputs {
            std::uint32_t schema_node = 0U;
            std::uint32_t tag_ordinal = 0U;
            uasset_property_value* value = nullptr;
        };
        sweep_assets_case<FieldOutputs>(
            "uasset_data_table_row_values_get", FieldOutputs{},
            [values](FieldOutputs& out, uasset_error* error) {
                return uasset_data_table_row_values_get(values, 0U, &out.schema_node,
                                                        &out.tag_ordinal, &out.value, error);
            },
            [](const FieldOutputs& out, const allocation_test::SweepResult&) {
                CHECK(out.schema_node == ai_table::GSchemaIntNode);
                CHECK(out.tag_ordinal == 0U);
                CHECK(out.value != nullptr);
            },
            [](FieldOutputs& out) {
                if (out.value != nullptr) {
                    uasset_property_value_release(out.value);
                }
            },
            true);
        uasset_data_table_row_values_release(values);
    }
    uasset_data_table_rows_release(rows);
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "allocation_assets_data_table_input_sweeps.out";
    (void)output_path;
    test_ai_package_decodes();
    test_input_action_getters();
    test_data_table_rows_and_values();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_assets_data_table_input_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", allocation_test::GFailures);
    return 1;
}
