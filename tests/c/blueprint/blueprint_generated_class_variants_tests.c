// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include "support/blueprint/blueprint_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_blueprint_format make_format(void) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void finish_export_payload(blueprint_fixture_buf* payload, int64_t* script_end) {
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
}

static void test_generated_class_variants(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_widget_tree = blueprint_fixture_tag_name(&pkg, "WidgetTree");
    const uint32_t n_target = blueprint_fixture_tag_name(&pkg, "TargetSkeleton");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    blueprint_fixture_put_tag_simple(&payload, n_widget_tree, n_object_property, 0U, value.data,
                                     value.size);
    int64_t script_end = 0;
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_widget_bgc_ref,
                                       blueprint_fixture_tag_name(&pkg, "WidgetBGC"), payload.data,
                                       payload.size, script_end, 0U) == 0);
    payload.size = 0U;
    blueprint_fixture_put_u8(&payload, 0U);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, pkg.class_extension_ref);
    blueprint_fixture_put_tag_simple(&payload, n_target, n_object_property, 0U, value.data,
                                     value.size);
    finish_export_payload(&payload, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_anim_bgc_ref,
                                       blueprint_fixture_tag_name(&pkg, "AnimBGC"), payload.data,
                                       payload.size, script_end, 0U) == 1);

    uasset_blueprint_format format = make_format();
    uasset_error error = {0};
    uasset_blueprint_object* object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS &&
          info.has_widget_tree == 1U && info.widget_tree_ref == pkg.obj_ed_graph_schema_ref);
    uasset_blueprint_object_release(object);

    object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 1U, &format, NULL, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS &&
          info.has_target_skeleton == 1U && info.target_skeleton_ref == pkg.class_extension_ref);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_generated_class_variants();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
