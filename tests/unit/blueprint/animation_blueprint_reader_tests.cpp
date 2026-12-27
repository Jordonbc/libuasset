// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/animation_blueprint.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put_u32_order(blueprint_fixture_buf* buf, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        const std::uint8_t byte = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
        blueprint_fixture_put_u8(buf, byte);
    }
}

void put_i32_order(blueprint_fixture_buf* buf, std::int32_t value, bool swapped) {
    put_u32_order(buf, static_cast<std::uint32_t>(value), swapped);
}

void put_f32_order(blueprint_fixture_buf* buf, float value, bool swapped) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u32_order(buf, bits, swapped);
}

void put_name_order(blueprint_fixture_buf* buf, std::uint32_t name, std::uint32_t number,
                    bool swapped) {
    put_u32_order(buf, name, swapped);
    put_u32_order(buf, number, swapped);
}

void put_tag_order(blueprint_fixture_buf* buf, std::uint32_t property_name,
                   const blueprint_fixture_type_node* nodes, std::size_t node_count,
                   std::uint8_t flags, const std::uint8_t* value, std::size_t value_size,
                   bool swapped) {
    put_name_order(buf, property_name, 0U, swapped);
    for (std::size_t index = 0U; index < node_count; ++index) {
        put_name_order(buf, nodes[index].name, 0U, swapped);
        put_i32_order(buf, nodes[index].children, swapped);
    }
    put_i32_order(buf, static_cast<std::int32_t>(value_size), swapped);
    blueprint_fixture_put_u8(buf, flags);
    if ((flags & 0x01U) != 0U) {
        put_i32_order(buf, 0, swapped);
    }
    if ((flags & 0x02U) != 0U) {
        for (std::uint32_t index = 0U; index < 16U; ++index) {
            blueprint_fixture_put_u8(buf, 0U);
        }
    }
    if (value_size != 0U) {
        blueprint_fixture_put_bytes(buf, value, value_size);
    }
}

void put_tag_simple_order(blueprint_fixture_buf* buf, std::uint32_t property_name,
                          std::uint32_t type_name, std::uint8_t flags, const std::uint8_t* value,
                          std::size_t value_size, bool swapped) {
    const blueprint_fixture_type_node node = {type_name, 0};
    put_tag_order(buf, property_name, &node, 1U, flags, value, value_size, swapped);
}

void put_terminator_order(blueprint_fixture_buf* buf, bool swapped) {
    put_name_order(buf, 0U, 0U, swapped);
}

std::vector<std::uint8_t> build_animation_payload(blueprint_fixture_pkg* pkg, bool swapped,
                                                  bool include_unknown) {
    const std::uint32_t n_target = blueprint_fixture_tag_name(pkg, "TargetSkeleton");
    const std::uint32_t n_groups = blueprint_fixture_tag_name(pkg, "Groups");
    const std::uint32_t n_is_template = blueprint_fixture_tag_name(pkg, "bIsTemplate");
    const std::uint32_t n_multithread =
        blueprint_fixture_tag_name(pkg, "bUseMultiThreadedAnimationUpdate");
    const std::uint32_t n_warn = blueprint_fixture_tag_name(pkg, "bWarnAboutBlueprintUsage");
    const std::uint32_t n_linked =
        blueprint_fixture_tag_name(pkg, "bEnableLinkedAnimLayerInstanceSharing");
    const std::uint32_t n_object_property = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    const std::uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    const std::uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const std::uint32_t n_bool_property = blueprint_fixture_tag_name(pkg, "BoolProperty");
    const std::uint32_t n_int_property = blueprint_fixture_tag_name(pkg, "IntProperty");
    const std::uint32_t n_group = blueprint_fixture_tag_name(pkg, "BlueprintGroup");
    const std::uint32_t n_name_property = blueprint_fixture_tag_name(pkg, "NameProperty");
    const std::uint32_t n_color = blueprint_fixture_tag_name(pkg, "Color");
    const std::uint32_t n_linear_color = blueprint_fixture_tag_name(pkg, "LinearColor");
    const std::uint32_t n_name_field = blueprint_fixture_tag_name(pkg, "Name");
    const std::uint32_t n_group_a = blueprint_fixture_tag_name(pkg, "GroupA");
    const std::uint32_t n_unknown = blueprint_fixture_tag_name(pkg, "UnspecifiedPayload");

    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value{};
    put_i32_order(&value, pkg->obj_ed_graph_schema_ref, swapped);
    put_tag_simple_order(&payload, n_target, n_object_property, 0U, value.data, value.size,
                         swapped);

    blueprint_fixture_buf group{};
    value.size = 0U;
    put_name_order(&value, n_group_a, 0U, swapped);
    put_tag_simple_order(&group, n_name_field, n_name_property, 0U, value.data, value.size,
                         swapped);
    value.size = 0U;
    put_f32_order(&value, 1.0F, swapped);
    put_f32_order(&value, 0.5F, swapped);
    put_f32_order(&value, 0.25F, swapped);
    put_f32_order(&value, 1.0F, swapped);
    const blueprint_fixture_type_node color_nodes[] = {
        {n_struct_property, 1}, {n_linear_color, 1}, {pkg->n_core, 0}};
    put_tag_order(&group, n_color, color_nodes, 3U, 0x08U, value.data, value.size, swapped);
    put_terminator_order(&group, swapped);

    value.size = 0U;
    put_i32_order(&value, 1, swapped);
    blueprint_fixture_put_bytes(&value, group.data, group.size);
    const blueprint_fixture_type_node group_nodes[] = {
        {n_array_property, 1}, {n_struct_property, 1}, {n_group, 1}, {pkg->n_core, 0}};
    put_tag_order(&payload, n_groups, group_nodes, 4U, 0U, value.data, value.size, swapped);

    put_tag_simple_order(&payload, n_is_template, n_bool_property, 0x10U, nullptr, 0U, swapped);
    put_tag_simple_order(&payload, n_multithread, n_bool_property, 0U, nullptr, 0U, swapped);
    put_tag_simple_order(&payload, n_warn, n_bool_property, 0x10U, nullptr, 0U, swapped);
    put_tag_simple_order(&payload, n_linked, n_bool_property, 0U, nullptr, 0U, swapped);

    if (include_unknown) {
        value.size = 0U;
        put_i32_order(&value, 0x12345678, swapped);
        put_tag_simple_order(&payload, n_unknown, n_int_property, 0U, value.data, value.size,
                             swapped);
    }
    put_terminator_order(&payload, swapped);
    std::vector<std::uint8_t> bytes(payload.data, payload.data + payload.size);
    blueprint_fixture_buf marker{};
    put_u32_order(&marker, 0U, swapped);
    bytes.insert(bytes.end(), marker.data, marker.data + marker.size);
    return bytes;
}

std::vector<std::uint8_t> build_empty_payload(bool swapped) {
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_terminator_order(&payload, swapped);
    std::vector<std::uint8_t> bytes(payload.data, payload.data + payload.size);
    blueprint_fixture_buf marker{};
    put_u32_order(&marker, 0U, swapped);
    bytes.insert(bytes.end(), marker.data, marker.data + marker.size);
    return bytes;
}

uasset_blueprint_format make_format(bool swapped) {
    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.swapped = swapped ? 1U : 0U;
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

void set_swapped(blueprint_fixture_pkg* pkg, bool swapped) {
    pkg->package->package.byte_swapped = swapped;
    pkg->package->package.summary.byte_swapped = swapped;
}

void check_animation_object(blueprint_fixture_pkg* pkg, uasset_blueprint_object* object,
                            bool expect_generated, bool expect_fields) {
    uasset_error error{};
    uasset_animation_blueprint_info info{};
    CHECK(uasset_animation_blueprint_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.variant == (expect_generated ? UASSET_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS
                                            : UASSET_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT));
    CHECK(info.object_kind == (expect_generated ? UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS
                                                : UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT));
    if (expect_fields) {
        CHECK(info.has_target_skeleton == 1U &&
              info.target_skeleton_ref == pkg->obj_ed_graph_schema_ref);
        CHECK(info.group_count == 1U);
        CHECK(info.has_is_template == 1U && info.is_template == 1U);
        CHECK(info.has_multithreaded_update == 1U && info.multithreaded_update == 0U);
        CHECK(info.has_warn_about_usage == 1U && info.warn_about_usage == 1U);
        CHECK(info.has_linked_anim_layer_instance_sharing == 1U &&
              info.linked_anim_layer_instance_sharing == 0U);
        CHECK(info.tag_count == 7U && info.unknown_field_count == 1U);
    } else {
        CHECK(info.has_target_skeleton == 0U && info.target_skeleton_ref == 0);
        CHECK(info.group_count == 0U);
        CHECK(info.has_is_template == 0U && info.has_multithreaded_update == 0U &&
              info.has_warn_about_usage == 0U && info.has_linked_anim_layer_instance_sharing == 0U);
        CHECK(info.tag_count == 0U && info.unknown_field_count == 0U);
    }

    uasset_string path{};
    std::uint8_t present = 0U;
    std::int32_t reference = 0;
    CHECK(uasset_animation_blueprint_get_target_skeleton(pkg->package, object, &present, &reference,
                                                         &path, &error) == UASSET_OK);
    if (expect_fields) {
        CHECK(present == 1U && reference == pkg->obj_ed_graph_schema_ref && path.data != nullptr &&
              std::string(path.data, path.length).find("EdGraphSchema") != std::string::npos);
    } else {
        CHECK(present == 0U && reference == 0 && path.data == nullptr && path.length == 0U);
    }
    uasset_string_release(&path);
}

void test_both_endian(bool swapped) {
    blueprint_fixture_pkg pkg{};
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(&pkg, swapped);
    const std::vector<std::uint8_t> payload = build_animation_payload(&pkg, swapped, true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size()) - 4;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_anim_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "AnimBP"), payload.data(),
                                       payload.size(), script_end, 0U) == 0);
    const std::vector<std::uint8_t> empty = build_empty_payload(swapped);
    const std::int64_t empty_script_end = static_cast<std::int64_t>(empty.size()) - 4;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_anim_bgc_ref,
                                       blueprint_fixture_tag_name(&pkg, "AnimBGC"), empty.data(),
                                       empty.size(), empty_script_end, 0U) == 1);

    uasset_blueprint_format format = make_format(swapped);
    uasset_error error{};
    uasset_blueprint_object* object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    CHECK(object != nullptr);
    if (object != nullptr) {
        uasset_blueprint_object_info base{};
        CHECK(uasset_blueprint_object_get_info(object, &base, &error) == UASSET_OK);
        CHECK(base.kind == UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT &&
              base.has_target_skeleton == 1U &&
              base.target_skeleton_ref == pkg.obj_ed_graph_schema_ref);
        check_animation_object(&pkg, object, false, true);

        CHECK(uasset_blueprint_object_anim_group_count(object) == 1U);
        uasset_blueprint_anim_group group{};
        CHECK(uasset_blueprint_object_get_anim_group(object, 0U, &group, &error) == UASSET_OK);
        CHECK(group.has_name == 1U && group.has_color == 1U && group.name_text.data != nullptr &&
              std::string(group.name_text.data, group.name_text.length) == "GroupA" &&
              group.rgba[0] == 1.0F && group.rgba[1] == 0.5F && group.rgba[2] == 0.25F &&
              group.rgba[3] == 1.0F);
        uasset_blueprint_anim_group_release(&group);

        bool saw_unknown = false;
        for (std::uint32_t index = 0U; index < base.tag_count; ++index) {
            uasset_blueprint_tag_info tag{};
            CHECK(uasset_blueprint_object_get_tag(object, index, &tag, &error) == UASSET_OK);
            if (tag.matched_field == UASSET_BLUEPRINT_FIELD_UNKNOWN &&
                tag.property_name.data != nullptr &&
                std::string(tag.property_name.data, tag.property_name.length) ==
                    "UnspecifiedPayload") {
                saw_unknown = true;
                const std::uint8_t* raw = nullptr;
                std::size_t raw_size = 0U;
                CHECK(uasset_blueprint_object_get_tag_raw(object, index, &raw, &raw_size, &error) ==
                          UASSET_OK &&
                      raw != nullptr && raw_size >= tag.tag_size + tag.value_size);
            }
            uasset_blueprint_tag_info_release(&tag);
        }
        CHECK(saw_unknown);
        uasset_blueprint_object_release(object);
    }

    uasset_animation_blueprint_info read_info{};
    CHECK(uasset_animation_blueprint_read(pkg.package, 0U, &format, nullptr, &read_info, &error) ==
          UASSET_OK);
    CHECK(read_info.variant == UASSET_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT &&
          read_info.has_target_skeleton == 1U && read_info.group_count == 1U &&
          read_info.is_template == 1U);

    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 1U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    CHECK(object != nullptr);
    if (object != nullptr) {
        check_animation_object(&pkg, object, true, false);
        uasset_blueprint_object_release(object);
    }
    uasset_animation_blueprint_info generated_info{};
    CHECK(uasset_animation_blueprint_read(pkg.package, 1U, &format, nullptr, &generated_info,
                                          &error) == UASSET_OK);
    CHECK(generated_info.variant == UASSET_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS &&
          generated_info.has_target_skeleton == 0U);

    blueprint_fixture_release_package(&pkg);
}

void test_non_animation_classification(void) {
    blueprint_fixture_pkg pkg{};
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(&pkg, false);
    const std::vector<std::uint8_t> payload = build_animation_payload(&pkg, false, false);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size()) - 4;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "PlainBP"), payload.data(),
                                       payload.size(), script_end, 0U) == 0);
    uasset_blueprint_format format = make_format(false);
    uasset_error error{};
    uasset_blueprint_object* object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    CHECK(object != nullptr);
    if (object != nullptr) {
        uasset_animation_blueprint_info info{};
        CHECK(uasset_animation_blueprint_get_info(object, &info, &error) == UASSET_OK);
        CHECK(info.variant == UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE &&
              info.has_target_skeleton == 0U && info.group_count == 0U &&
              info.has_is_template == 0U);
        uasset_string path{};
        std::uint8_t present = 1U;
        std::int32_t reference = 1;
        CHECK(uasset_animation_blueprint_get_target_skeleton(
                  pkg.package, object, &present, &reference, &path, &error) == UASSET_OK);
        CHECK(present == 0U && reference == 0 && path.data == nullptr && path.length == 0U);
        uasset_string_release(&path);
        uasset_blueprint_object_release(object);
    }
    CHECK(uasset_animation_blueprint_get_info(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_animation_blueprint_read(nullptr, 0U, nullptr, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_animation_blueprint_get_target_skeleton(nullptr, nullptr, nullptr, nullptr,
                                                         nullptr,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    blueprint_fixture_release_package(&pkg);
}

} // namespace

int main() {
    test_both_endian(false);
    test_both_endian(true);
    test_non_animation_classification();
    if (GFailures == 0) {
        std::printf("[PASS] unit.animation_blueprint_reader\n");
        return 0;
    }
    std::fprintf(stderr, "%d animation Blueprint reader check(s) failed\n", GFailures);
    return 1;
}
