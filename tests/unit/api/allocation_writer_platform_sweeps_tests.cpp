// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_serialization.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/property/tagged_reconstruction_fixture.h"

using namespace allocation_test;

namespace {

struct BufferOutput {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
};

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

template <typename Operation> void sweep_buffer(const char* label, Operation operation) {
    sweep_core_operation<BufferOutput>(
        label, BufferOutput{nullptr, 777U},
        [&](BufferOutput& output, uasset_error* error) -> uasset_status {
            return operation(&output.data, &output.size, error);
        },
        [](BufferOutput& output) {
            if (output.data != nullptr) {
                uasset_buffer_release(output.data);
            }
        });
}

PackageOwner make_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    const char* const names[] = {"None",        "IntProperty", "RowField", "RowName", "TopValue",
                                 "MyRowStruct", "Grid",        "RowA",     "Layer",   "Parent"};
    for (const char* text : names) {
        std::uint32_t index = 0U;
        if (uasset_package_add_name(package.get(), text, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = 0;
    import.class_name.index = 0;
    import.object_name.index = 0;
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    return package;
}

void sweep_package_payloads(PackageOwner& package) {
    uasset_property_stream_desc stream{};
    stream.struct_size = sizeof(stream);
    stream.class_stream = 1U;

    uasset_data_asset_payload_desc asset{};
    asset.struct_size = sizeof(asset);
    asset.stream = &stream;
    sweep_buffer("uasset_package_encode_data_asset_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_data_asset_payload(package.get(), &asset, data,
                                                                     size, error);
                 });
    sweep_buffer("uasset_package_encode_asset_user_data_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_asset_user_data_payload(package.get(), &asset,
                                                                          data, size, error);
                 });

    uasset_asset_import_data_payload_desc import_data{};
    import_data.struct_size = sizeof(import_data);
    import_data.stream = &stream;
    sweep_buffer("uasset_package_encode_asset_import_data_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_asset_import_data_payload(
                         package.get(), &import_data, data, size, error);
                 });

    uasset_data_table_payload_desc table{};
    table.struct_size = sizeof(table);
    table.stream = &stream;
    sweep_buffer("uasset_package_encode_data_table_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_data_table_payload(package.get(), &table, data,
                                                                     size, error);
                 });

    uasset_object_payload_compose_desc object{};
    object.struct_size = sizeof(object);
    object.has_script = 1U;
    object.include_marker = 1U;
    object.stream = &stream;
    sweep_buffer("uasset_package_encode_object_payload", [&](std::uint8_t** data, std::size_t* size,
                                                             uasset_error* error) {
        return uasset_package_encode_object_payload(package.get(), &object, data, size, error);
    });
    sweep_buffer("uasset_package_encode_material_cached_stream",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_material_cached_stream(
                         package.get(), 0U, 0U, nullptr, 0U, data, size, error);
                 });

    sweep_buffer("uasset_package_encode_reflected_property_stream",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* error) {
                     return uasset_package_encode_reflected_property_stream(
                         package.get(), &stream, nullptr, 0U, data, size, error);
                 });
}

void sweep_world_exports(PackageOwner& package) {
    uasset_fstring_value* layer = nullptr;
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_ANSI;
    view.ansi = reinterpret_cast<const std::uint8_t*>("Layer");
    view.units = 5U;
    CHECK(uasset_fstring_create(&view, &layer, nullptr) == UASSET_OK);
    if (layer == nullptr) {
        return;
    }

    sweep_buffer("uasset_package_encode_world_native",
                 [&](std::uint8_t** out, std::size_t* out_size, uasset_error* encode_error) {
                     return uasset_package_encode_world_native(package.get(), 0U, -1, nullptr, 0U,
                                                               0, nullptr, out, out_size,
                                                               encode_error);
                 });

    uasset_wp_native_info wp{};
    wp.struct_size = sizeof(wp);
    wp.archive_mode = UASSET_WP_NATIVE_ARCHIVE_NORMAL;
    wp.has_cooked = 1U;
    wp.is_cooked = 1U;
    sweep_buffer("uasset_package_encode_world_partition_native",
                 [&](std::uint8_t** out, std::size_t* out_size, uasset_error* encode_error) {
                     return uasset_package_encode_world_partition_native(
                         package.get(), &wp, 1U, nullptr, 0U, out, out_size, encode_error);
                 });

    uasset_world_tile_lod_info lod{};
    lod.struct_size = sizeof(lod);
    uasset_world_tile_info_data tile{};
    tile.struct_size = sizeof(tile);
    tile.lod_count = 1U;
    sweep_buffer("uasset_world_composition_tile_encode",
                 [&](std::uint8_t** out, std::size_t* out_size, uasset_error* encode_error) {
                     return uasset_world_composition_tile_encode(
                         0U, 3U, uasset_name_ref{7, 0}, &tile, layer, layer, &lod, 1U, nullptr, 0U,
                         out, out_size, encode_error);
                 });

    const int32_t actors[] = {-1, -2};
    sweep_buffer("uasset_level_native_actors_encode", [&](std::uint8_t** out, std::size_t* out_size,
                                                          uasset_error* encode_error) {
        return uasset_level_native_actors_encode(0U, actors, 2U, 0U, out, out_size, encode_error);
    });

    const std::uint32_t guid_words[8] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    sweep_buffer("uasset_actor_instance_guid_encode", [&](std::uint8_t** out, std::size_t* out_size,
                                                          uasset_error* encode_error) {
        return uasset_actor_instance_guid_encode(0U, guid_words, out, out_size, encode_error);
    });
    sweep_buffer("uasset_level_instance_actor_guid_encode",
                 [&](std::uint8_t** out, std::size_t* out_size, uasset_error* encode_error) {
                     return uasset_level_instance_actor_guid_encode(0U, guid_words, out, out_size,
                                                                    encode_error);
                 });

    const uasset_name_ref layer_names[] = {{7, 0}};
    sweep_buffer("uasset_wp_data_layer_names_encode",
                 [&](std::uint8_t** out, std::size_t* out_size, uasset_error* encode_error) {
                     return uasset_wp_data_layer_names_encode(0U, 1U, layer_names, 1U, out,
                                                              out_size, encode_error);
                 });

    uasset_actor_metadata_version version{};
    version.struct_size = sizeof(version);
    version.key_words[0] = 1U;
    version.key_words[1] = 2U;
    version.key_words[2] = 3U;
    version.key_words[3] = 4U;
    version.version = 5;
    const std::uint8_t descriptor[1] = {0xAAU};
    const std::uint8_t* const_sweep = nullptr;
    (void)const_sweep;
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_actor_metadata_encode", [&](long failure_index) {
        uasset_string output{};
        uasset_error encode_error{};
        std::memset(&encode_error, 0x5A, sizeof(encode_error));
        SweepResult result = injected_call(failure_index, [&]() {
            return uasset_actor_metadata_encode(descriptor, sizeof(descriptor), &version, 1U,
                                                &output, &encode_error);
        });
        if (result.status == UASSET_OK) {
            CHECK(encode_error.code == UASSET_OK && output.data != nullptr && output.length > 0U);
            uasset_string_release(&output);
        } else if (!result.escaped_exception) {
            CHECK(output.data == nullptr && output.length == 0U);
            check_structured_internal(encode_error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });

    uasset_fstring_release(layer);
}

void sweep_blueprint_graph_edit(PackageOwner& package) {
    uasset_blueprint_format format{};
    format.struct_size = sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 31;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;

    const std::uint8_t ftext[5] = {0U, 0U, 0U, 0U, 0xFFU};
    uasset_blueprint_pin_type_desc pin_type{};
    pin_type.struct_size = sizeof(pin_type);
    pin_type.pin_category = {1, 0};
    pin_type.pin_sub_category = {1, 0};
    uasset_blueprint_pin_desc pins[2]{};
    for (std::size_t index = 0U; index < 2U; ++index) {
        pins[index].struct_size = sizeof(pins[index]);
        pins[index].owning_node = -1;
        pins[index].pin_id[0] = static_cast<std::uint8_t>(index == 0U ? 0x10U : 0x20U);
        pins[index].pin_name = {1, 0};
        pins[index].friendly_name = ftext;
        pins[index].friendly_name_size = sizeof(ftext);
        pins[index].direction = 1U;
        pins[index].pin_type = pin_type;
        pins[index].default_text_value = ftext;
        pins[index].default_text_value_size = sizeof(ftext);
        pins[index].pin_tool_tip = "Tip";
        pins[index].pin_tool_tip_size = 3U;
        pins[index].default_value = "Default";
        pins[index].default_value_size = 7U;
        pins[index].autogenerated_default_value = "Auto";
        pins[index].autogenerated_default_value_size = 4U;
    }
    uasset_blueprint_pin_array_entry entries[2]{};
    entries[0].pin = &pins[0];
    entries[1].pin = &pins[1];
    std::uint8_t* pins_bytes = nullptr;
    std::size_t pins_size = 0U;
    uasset_error error{};
    CHECK(uasset_blueprint_encode_pin_array(package.get(), entries, 2U, &format, &pins_bytes,
                                            &pins_size, &error) == UASSET_OK);
    if (pins_bytes == nullptr || pins_size == 0U) {
        return;
    }
    uasset_blueprint_link_update update{};
    update.from_pin_id[0] = 0x10U;
    update.from_owning_node = -1;
    update.to_pin_id[0] = 0x20U;
    update.to_owning_node = -1;
    sweep_buffer("uasset_blueprint_pin_array_edit_links",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* encode_error) {
                     return uasset_blueprint_pin_array_edit_links(
                         package.get(), &format, pins_bytes, pins_size, nullptr, 0U, &update, 1U,
                         nullptr, 0U, data, size, encode_error);
                 });
    uasset_buffer_release(pins_bytes);

    const uint32_t marker[4] = {1U, 2U, 3U, 4U};
    sweep_buffer("uasset_blueprint_encode_graph_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* encode_error) {
                     return uasset_blueprint_encode_graph_payload(package.get(), &format, nullptr,
                                                                  0U, nullptr, 0U, nullptr, 0U, 1U,
                                                                  marker, data, size, encode_error);
                 });
    const std::uint8_t graph_script[2] = {0U, 0U};
    sweep_buffer("uasset_blueprint_rebuild_graph_payload",
                 [&](std::uint8_t** data, std::size_t* size, uasset_error* encode_error) {
                     return uasset_blueprint_rebuild_graph_payload(
                         package.get(), 0U, nullptr, nullptr, 0U, graph_script,
                         sizeof(graph_script), nullptr, 0U, nullptr, 0U, data, size, encode_error);
                 });
}

void sweep_property_stream_edits() {
    const recon_bytes value = re_nested_value("old", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_property_type_node nodes[1]{};
    nodes[0].name = {RE_INT, 0};
    uasset_property_tag_desc tag{};
    tag.struct_size = sizeof(tag);
    tag.name = {RE_SIBLING, 0};
    tag.type_nodes = nodes;
    tag.type_node_count = 1U;
    const std::uint8_t int_value[4] = {0x2AU, 0U, 0U, 0U};
    uasset_property_type_node str_nodes[1]{};
    str_nodes[0].name = {RE_STRING, 0};
    uasset_property_tag_desc str_tag{};
    str_tag.struct_size = sizeof(str_tag);
    str_tag.name = {RE_LATER, 0};
    str_tag.type_nodes = str_nodes;
    str_tag.type_node_count = 1U;
    const std::uint8_t text_value[7] = {3U, 0U, 0U, 0U, 'h', 'i', 0U};

    const long baseline = live_allocations();
    auto sweep_edit = [&](const char* label, auto operation) {
        sweep_allocation_failures(label, [&](long failure_index) {
            uasset_package* created = uasset_package_create(nullptr);
            CHECK(created != nullptr);
            if (created == nullptr) {
                return SweepResult{};
            }
            const recon_bytes body_value = re_nested_value("old", 0);
            const recon_bytes whole = re_export(&body_value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
            const uasset_status added = re_add_exports(created, &whole, nullptr, 0U);
            std::uint8_t* bytes = nullptr;
            std::size_t extent = 0U;
            uasset_package* package = nullptr;
            if (added == UASSET_OK && uasset_package_write_memory(created, nullptr, &bytes, &extent,
                                                                  nullptr) == UASSET_OK) {
                uasset_open_options options{};
                uasset_open_options_init(&options);
                options.verify_saved_hash = 1U;
                package = uasset_package_open_memory(bytes, extent, &options, nullptr);
            }
            uasset_package_release(created);
            uasset_buffer_release(bytes);
            CHECK(package != nullptr);
            if (package == nullptr) {
                return SweepResult{};
            }
            uasset_error edit_error{};
            std::memset(&edit_error, 0x5A, sizeof(edit_error));
            SweepResult result =
                injected_call(failure_index, [&]() { return operation(package, &edit_error); });
            if (result.status == UASSET_OK) {
                CHECK(edit_error.code == UASSET_OK);
            } else if (!result.escaped_exception) {
                check_structured_internal(edit_error);
            }
            uasset_package_release(package);
            CHECK(live_allocations() == baseline);
            return result;
        });
    };
    sweep_edit("uasset_package_replace_tagged_property",
               [&](uasset_package* package, uasset_error* edit_error) {
                   return uasset_package_replace_tagged_property(package, 0U, 1U, &tag, int_value,
                                                                 sizeof(int_value), edit_error);
               });
    sweep_edit("uasset_package_insert_tagged_property",
               [&](uasset_package* package, uasset_error* edit_error) {
                   return uasset_package_insert_tagged_property(
                       package, 0U, 2U, &str_tag, text_value, sizeof(text_value), edit_error);
               });
    sweep_edit("uasset_package_remove_tagged_property",
               [&](uasset_package* package, uasset_error* edit_error) {
                   return uasset_package_remove_tagged_property(package, 0U, 1U, edit_error);
               });
    (void)body;
}

} // namespace

int main() {
    PackageOwner package = make_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return 1;
    }
    sweep_package_payloads(package);
    sweep_world_exports(package);
    sweep_blueprint_graph_edit(package);
    sweep_property_stream_edits();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_writer_platform_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d writer platform sweep check(s) failed\n", GFailures);
    return 1;
}
