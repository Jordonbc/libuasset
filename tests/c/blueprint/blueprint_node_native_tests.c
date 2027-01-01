// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>
#include <libuasset/advanced/property/property_stream_write.h>

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_node_fixture.h"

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
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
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

static int32_t add_native_class(blueprint_fixture_pkg* pkg, const char* class_name,
                                const char* module) {
    const uint32_t n_module = blueprint_fixture_add_name(pkg->package, module);
    const uint32_t n_class = blueprint_fixture_add_name(pkg->package, class_name);
    const int32_t module_top =
        blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_package, n_module, 0);
    CHECK(module_top < 0);
    return blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_class, n_class,
                                        module_top);
}

/* Adds a full encoded node payload export; the encoded script is the payload prefix. */
static int add_encoded_node_export(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                                   const uint8_t* payload, size_t payload_size,
                                   uint64_t* out_script_size) {
    uasset_property_stream_desc stream;
    memset(&stream, 0, sizeof(stream));
    stream.struct_size = (uint32_t)sizeof(stream);
    stream.class_stream = 1U;
    uint8_t* script = NULL;
    size_t script_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_encode_property_stream(pkg->package, &stream, &script, &script_size,
                                                &error) == UASSET_OK);
    uasset_buffer_release(script);
    CHECK(script_size <= payload_size);
    if (out_script_size != NULL) {
        *out_script_size = (uint64_t)script_size;
    }
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload, payload_size, (int64_t)script_size, 0U);
}

static int add_node_export_bytes(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                                 const uint8_t* native_bytes, size_t native_size,
                                 uint64_t* out_pins_offset, uint32_t object_flags) {
    const uint32_t n_guid_name = blueprint_fixture_tag_name(pkg, "NodeGuid");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(pkg, "Guid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_guid(&value, 0xDEU, 0xADU, 0xBEU, 0xEFU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid_name, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    if (out_pins_offset != NULL) {
        *out_pins_offset = (uint64_t)payload.size;
    }
    if (native_bytes != NULL) {
        blueprint_fixture_put_bytes(&payload, native_bytes, native_size);
    }
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, object_flags);
}

/* Decodes the first entry of a synthetic FUserPinInfo array into public storage. */
static int decode_first_user_pin(blueprint_fixture_pkg* pkg, const blueprint_fixture_buf* bytes,
                                 const uasset_blueprint_format* format,
                                 uasset_blueprint_user_pin_info* out) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_user_pin_list* list = NULL;
    size_t consumed = 0U;
    if (uasset_blueprint_decode_user_pin_infos(pkg->package, bytes->data, bytes->size, format,
                                               &list, &consumed, &error) != UASSET_OK) {
        return 0;
    }
    const int ok = uasset_blueprint_user_pin_list_get(list, 0U, out, &error) == UASSET_OK;
    uasset_blueprint_user_pin_list_release(list);
    return ok;
}

static void make_node_pins(blueprint_fixture_pkg* pkg, blueprint_node_pin pins[2]) {
    memset(pins, 0, sizeof(blueprint_node_pin) * 2U);
    for (int index = 0; index < 2; ++index) {
        pins[index].owning_ref = 1;
        pins[index].guid[0] = (uint32_t)(0x21U + index * 0x20U);
        pins[index].guid[1] = 0x22U;
        pins[index].guid[2] = 0x23U;
        pins[index].guid[3] = 0x24U;
        pins[index].name_index = blueprint_fixture_tag_name(pkg, index == 0 ? "Exec" : "Value");
    }
}

static void test_classification(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");
    const int32_t call_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    const int32_t editable_ref =
        add_native_class(&pkg, "K2Node_EditablePinBase", "/Script/BlueprintGraph");
    const int32_t dynamic_ref =
        add_native_class(&pkg, "K2Node_DynamicCast", "/Script/BlueprintGraph");
    const int32_t cast_patch_ref =
        add_native_class(&pkg, "DEPRECATED_K2Node_CastPatchToType", "/Script/BlueprintGraph");
    const int32_t bitmask_ref =
        add_native_class(&pkg, "K2Node_BitmaskLiteral", "/Script/BlueprintGraph");

    uasset_blueprint_graph_node_class_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, pkg.class_ed_graph_ref, &info,
                                                     NULL) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH && info.exact == 1U &&
          info.derived == 0U && info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_NONE);
    CHECK(info.class_path.data != NULL &&
          strcmp(info.class_path.data, "/Script/Engine.EdGraph") == 0);
    uasset_string_release(&info.class_path);

    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, pkg.class_ed_graph_node_ref,
                                                     &info, NULL) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE && info.exact == 1U);
    uasset_string_release(&info.class_path);

    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, call_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE && info.exact == 0U &&
          info.derived == 1U && info.documented_native == 1U &&
          info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_NONE);
    CHECK(info.class_path.data != NULL &&
          strcmp(info.class_path.data, "/Script/BlueprintGraph.K2Node_CallFunction") == 0);
    uasset_string_release(&info.class_path);

    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, editable_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_EDITABLE_PIN_BASE);
    uasset_string_release(&info.class_path);
    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, dynamic_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_DYNAMIC_CAST);
    uasset_string_release(&info.class_path);
    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, cast_patch_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE);
    uasset_string_release(&info.class_path);
    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, bitmask_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_BITMASK_LITERAL);
    uasset_string_release(&info.class_path);

    CHECK(uasset_blueprint_classify_graph_node_class(pkg.package, actor_ref, &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_UNKNOWN && info.exact == 0U &&
          info.derived == 0U);
    CHECK(info.class_path.data != NULL &&
          strcmp(info.class_path.data, "/Script/Engine.Actor") == 0);
    uasset_string_release(&info.class_path);
    CHECK(uasset_blueprint_node_payload_kind_for_class_path(
              "/Script/BlueprintGraph.K2Node_GameplayCueEvent") ==
          UASSET_BLUEPRINT_NODE_PAYLOAD_K2_GAMEPLAY_CUE_EVENT);
    blueprint_fixture_release_package(&pkg);
}

static void test_user_pin_infos_roundtrip(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_fixture_buf bytes;
    memset(&bytes, 0, sizeof(bytes));
    blueprint_node_put_user_pin_infos(&pkg, &bytes, 2U);
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_user_pin_list* list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_user_pin_infos(pkg.package, bytes.data, bytes.size, &format,
                                                 &list, &consumed, &error) == UASSET_OK);
    CHECK(list != NULL && consumed == bytes.size);
    CHECK(uasset_blueprint_user_pin_list_count(list) == 2U);
    uasset_blueprint_user_pin_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_user_pin_list_get(list, 0U, &info, &error) == UASSET_OK);
    CHECK(info.pin_name.data != NULL && strcmp(info.pin_name.data, "NewPin") == 0);
    CHECK(info.pin_default_value.data != NULL &&
          strcmp(info.pin_default_value.data, "DefaultA") == 0);
    CHECK(info.pin_type.pin_category.data != NULL &&
          strcmp(info.pin_type.pin_category.data, "exec") == 0);
    CHECK(info.direction == 0U && info.pin_name_is_fname == 1U);
    CHECK(info.pin_name_ref.index == (int32_t)blueprint_fixture_tag_name(&pkg, "NewPin") &&
          info.pin_name_ref.number == 0);

    uint8_t* plain = NULL;
    size_t plain_size = 0U;
    /* Build a public descriptor array for encoding via decoded round trip. */
    uasset_blueprint_user_pin_info entries[2];
    memset(entries, 0, sizeof(entries));
    for (uint32_t index = 0U; index < 2U; ++index) {
        CHECK(uasset_blueprint_user_pin_list_get(list, index, &entries[index], &error) ==
              UASSET_OK);
    }
    CHECK(uasset_blueprint_encode_user_pin_infos(pkg.package, entries, 2U, &format, &plain,
                                                 &plain_size, &error) == UASSET_OK);
    CHECK(plain != NULL && plain_size == bytes.size && memcmp(plain, bytes.data, bytes.size) == 0);
    uasset_buffer_release(plain);
    for (uint32_t index = 0U; index < 2U; ++index) {
        uasset_blueprint_user_pin_info_release(&entries[index]);
    }
    uasset_blueprint_user_pin_info_release(&info);
    uasset_blueprint_user_pin_list_release(list);

    /* Pre-456 FUserPinInfo old layout is a documented unsupported boundary. */
    uasset_blueprint_format old_format = format;
    old_format.file_version_ue4 = 455;
    list = (uasset_blueprint_user_pin_list*)(uintptr_t)0x55U;
    CHECK(uasset_blueprint_decode_user_pin_infos(pkg.package, bytes.data, bytes.size, &old_format,
                                                 &list, &consumed,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(list == (uasset_blueprint_user_pin_list*)(uintptr_t)0x55U);
    blueprint_fixture_release_package(&pkg);
}

static void test_user_pin_ref_identity_and_forms(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uint32_t name_index = blueprint_fixture_tag_name(&pkg, "PinNum");

    /* Numbered FName reference roundtrips exactly and is preserved by encode. */
    blueprint_fixture_buf numbered;
    memset(&numbered, 0, sizeof(numbered));
    blueprint_fixture_put_i32(&numbered, 1);
    blueprint_node_put_user_pin_info_named(&pkg, &numbered, name_index, 3U, "exec", 2U, "Def");
    uasset_blueprint_user_pin_info entry;
    memset(&entry, 0, sizeof(entry));
    CHECK(decode_first_user_pin(&pkg, &numbered, &format, &entry));
    CHECK(entry.pin_name_is_fname == 1U);
    CHECK(entry.pin_name_ref.index == (int32_t)name_index && entry.pin_name_ref.number == 3);
    CHECK(entry.pin_name.data != NULL && strcmp(entry.pin_name.data, "PinNum_3") == 0);
    CHECK(entry.direction == 2U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_user_pin_infos(pkg.package, &entry, 1U, &format, &encoded,
                                                 &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == numbered.size &&
          memcmp(encoded, numbered.data, numbered.size) == 0);
    uasset_buffer_release(encoded);

    /* Zero pin_name_ref falls back to package text lookup. */
    blueprint_fixture_buf plain;
    memset(&plain, 0, sizeof(plain));
    blueprint_fixture_put_i32(&plain, 1);
    blueprint_node_put_user_pin_info_named(&pkg, &plain, name_index, 0U, "exec", 2U, "Def");
    uasset_blueprint_user_pin_info plain_entry;
    memset(&plain_entry, 0, sizeof(plain_entry));
    CHECK(decode_first_user_pin(&pkg, &plain, &format, &plain_entry));
    plain_entry.pin_name_ref.index = 0;
    plain_entry.pin_name_ref.number = 0;
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_user_pin_infos(pkg.package, &plain_entry, 1U, &format, &encoded,
                                                 &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == plain.size &&
          memcmp(encoded, plain.data, plain.size) == 0);
    uasset_buffer_release(encoded);

    /* Supplied out-of-range FName reference is rejected, outputs unchanged. */
    plain_entry.pin_name_ref.index = 9999;
    encoded = (uint8_t*)(uintptr_t)0x55U;
    encoded_size = 777U;
    CHECK(uasset_blueprint_encode_user_pin_infos(pkg.package, &plain_entry, 1U, &format, &encoded,
                                                 &encoded_size, &error) != UASSET_OK);
    CHECK(encoded == (uint8_t*)(uintptr_t)0x55U && encoded_size == 777U);

    /* Big-endian format byte order roundtrips the same entry. */
    uasset_blueprint_format swapped = format;
    swapped.swapped = 1U;
    blueprint_fixture_buf numbered_swapped;
    memset(&numbered_swapped, 0, sizeof(numbered_swapped));
    blueprint_node_put_i32_swapped(&numbered_swapped, 1);
    blueprint_node_put_user_pin_info_named_swapped(&pkg, &numbered_swapped, name_index, 3U, "exec",
                                                   2U, "Def");
    uasset_blueprint_user_pin_info swapped_entry;
    memset(&swapped_entry, 0, sizeof(swapped_entry));
    CHECK(decode_first_user_pin(&pkg, &numbered_swapped, &swapped, &swapped_entry));
    CHECK(swapped_entry.pin_name_ref.index == (int32_t)name_index &&
          swapped_entry.pin_name_ref.number == 3 && swapped_entry.direction == 2U);
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_user_pin_infos(pkg.package, &swapped_entry, 1U, &swapped,
                                                 &encoded, &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == numbered_swapped.size &&
          memcmp(encoded, numbered_swapped.data, numbered_swapped.size) == 0);
    uasset_buffer_release(encoded);

    uasset_blueprint_user_pin_info_release(&entry);
    uasset_blueprint_user_pin_info_release(&plain_entry);
    uasset_blueprint_user_pin_info_release(&swapped_entry);
    blueprint_fixture_release_package(&pkg);
}

static void test_dynamic_cast_payload(void) {
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload(2U, &format, &encoded, &encoded_size,
                                                       &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == 1U && encoded[0] == 2U);
    uint8_t state = 0U;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload(encoded, encoded_size, &format, &state,
                                                       &consumed, &error) == UASSET_OK);
    CHECK(state == 2U && consumed == 1U);
    uasset_buffer_release(encoded);
    state = 0U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload(encoded, 0U, &format, &state, &consumed,
                                                       &error) == UASSET_ERROR_MALFORMED_PROPERTY);

    /* Strict enum byte form rejects trailing bytes and invalid form selectors. */
    uint8_t trailing[2] = {1U, 0U};
    state = 0x77U;
    consumed = 0x88U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              trailing, 2U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE, &state,
              &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(state == 0x77U && consumed == 0x88U);
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(trailing, 1U, &format, 7U, &state,
                                                            &consumed, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    /* Legacy bool32 form little-endian roundtrip and mapping to PureState 0/1. */
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              1U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &encoded,
              &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == 4U && encoded[0] == 1U && encoded[1] == 0U &&
          encoded[2] == 0U && encoded[3] == 0U);
    state = 0x77U;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              encoded, encoded_size, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32,
              &state, &consumed, &error) == UASSET_OK);
    CHECK(state == 1U && consumed == 4U);
    uasset_buffer_release(encoded);
    encoded = NULL;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              0U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &encoded,
              &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == 4U && encoded[0] == 0U && encoded[1] == 0U &&
          encoded[2] == 0U && encoded[3] == 0U);
    state = 0x77U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              encoded, encoded_size, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32,
              &state, &consumed, &error) == UASSET_OK);
    CHECK(state == 0U && consumed == 4U);
    uasset_buffer_release(encoded);

    /* Big-endian legacy bool32 roundtrip. */
    uasset_blueprint_format swapped = format;
    swapped.swapped = 1U;
    encoded = NULL;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              1U, &swapped, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &encoded,
              &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != NULL && encoded_size == 4U && encoded[0] == 0U && encoded[1] == 0U &&
          encoded[2] == 0U && encoded[3] == 1U);
    state = 0x77U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              encoded, encoded_size, &swapped, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32,
              &state, &consumed, &error) == UASSET_OK);
    CHECK(state == 1U && consumed == 4U);
    uasset_buffer_release(encoded);

    /* Malformed legacy bool values and truncation/trailing rejection. */
    const uint8_t bad_bool[4] = {2U, 0U, 0U, 0U};
    state = 0x77U;
    consumed = 0x88U;
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              bad_bool, 4U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &state,
              &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(state == 0x77U && consumed == 0x88U);
    const uint8_t bad_bool_swapped[4] = {0U, 0U, 0U, 2U};
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              bad_bool_swapped, 4U, &swapped, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32,
              &state, &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              bad_bool, 3U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &state,
              &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    const uint8_t trailing_bool[5] = {1U, 0U, 0U, 0U, 0U};
    CHECK(uasset_blueprint_decode_dynamic_cast_payload_form(
              trailing_bool, 5U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32,
              &state, &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    encoded = (uint8_t*)(uintptr_t)0x55U;
    encoded_size = 777U;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              2U, &format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &encoded,
              &encoded_size, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(encoded == (uint8_t*)(uintptr_t)0x55U && encoded_size == 777U);
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              0U, &format, 9U, &encoded, &encoded_size, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    /* Invalid format byte-order flag fails before reading. */
    uasset_blueprint_format bad_format = format;
    bad_format.swapped = 2U;
    CHECK(uasset_blueprint_encode_dynamic_cast_payload_form(
              1U, &bad_format, UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32, &encoded,
              &encoded_size, &error) == UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_native_decode_payloads(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t editable_ref =
        add_native_class(&pkg, "K2Node_EditablePinBase", "/Script/BlueprintGraph");
    const int32_t dynamic_ref =
        add_native_class(&pkg, "K2Node_DynamicCast", "/Script/BlueprintGraph");
    const int32_t bitmask_ref =
        add_native_class(&pkg, "K2Node_BitmaskLiteral", "/Script/BlueprintGraph");
    const int32_t call_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");

    blueprint_node_pin pins[2];
    make_node_pins(&pkg, pins);

    blueprint_fixture_buf editable_native;
    memset(&editable_native, 0, sizeof(editable_native));
    blueprint_node_put_pin_array(&pkg, &editable_native, pins, 2U);
    blueprint_node_put_user_pin_infos(&pkg, &editable_native, 2U);
    uint64_t pins_offset = 0U;
    uint64_t editable_tail_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, editable_ref, "EditableNode", editable_native.data,
                                editable_native.size, &pins_offset, 0U) == 0);

    blueprint_fixture_buf dynamic_native;
    memset(&dynamic_native, 0, sizeof(dynamic_native));
    blueprint_node_put_pin_array(&pkg, &dynamic_native, pins, 2U);
    editable_tail_offset = (uint64_t)dynamic_native.size;
    blueprint_fixture_put_u8(&dynamic_native, 3U);
    uint64_t dynamic_pins_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, dynamic_ref, "DynamicNode", dynamic_native.data,
                                dynamic_native.size, &dynamic_pins_offset, 0U) == 1);

    blueprint_fixture_buf opaque_native;
    memset(&opaque_native, 0, sizeof(opaque_native));
    blueprint_node_put_pin_array(&pkg, &opaque_native, pins, 2U);
    blueprint_fixture_put_u8(&opaque_native, 0xAAU);
    blueprint_fixture_put_u8(&opaque_native, 0xBBU);
    uint64_t call_pins_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, call_ref, "CallFunctionNode", opaque_native.data,
                                opaque_native.size, &call_pins_offset, 0U) == 2);

    blueprint_fixture_buf bitmask_native;
    memset(&bitmask_native, 0, sizeof(bitmask_native));
    blueprint_node_put_pin_array(&pkg, &bitmask_native, pins, 2U);
    uint64_t bitmask_pins_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, bitmask_ref, "BitmaskNode", bitmask_native.data,
                                bitmask_native.size, &bitmask_pins_offset, 0U) == 3);

    blueprint_fixture_buf actor_native;
    memset(&actor_native, 0, sizeof(actor_native));
    blueprint_node_put_pin_array(&pkg, &actor_native, pins, 2U);
    uint64_t actor_pins_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, actor_ref, "ActorNode", actor_native.data, actor_native.size,
                                &actor_pins_offset, 0U) == 4);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));

    uasset_blueprint_node_native* native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &format, &native, &error) ==
          UASSET_OK);
    CHECK(native != NULL);
    uasset_blueprint_node_native_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE && info.derived == 1U &&
          info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_EDITABLE_PIN_BASE);
    CHECK(info.pin_count == 2U && info.user_pin_count == 2U);
    CHECK(info.pins_offset == pins_offset && info.pins_size > 0U);
    CHECK(info.class_payload_size > 0U && info.opaque_tail_size == 0U);
    CHECK(uasset_blueprint_node_native_pin_count(native) == 2U);
    CHECK(uasset_blueprint_node_native_get_pin(native, 1U) != NULL);
    CHECK(uasset_blueprint_node_native_get_pin(native, 2U) == NULL);
    CHECK(uasset_blueprint_node_native_user_pin_count(native) == 2U);
    uasset_blueprint_user_pin_info user_pin;
    memset(&user_pin, 0, sizeof(user_pin));
    CHECK(uasset_blueprint_node_native_get_user_pin(native, 0U, &user_pin, &error) == UASSET_OK);
    CHECK(user_pin.pin_name.data != NULL && strcmp(user_pin.pin_name.data, "NewPin") == 0);
    CHECK(user_pin.pin_default_value.data != NULL &&
          strcmp(user_pin.pin_default_value.data, "DefaultA") == 0);
    uasset_blueprint_user_pin_info_release(&user_pin);
    /* Stored class path string is owned by the info snapshot. */
    CHECK(info.class_path.data != NULL &&
          strcmp(info.class_path.data, "/Script/BlueprintGraph.K2Node_EditablePinBase") == 0);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* DynamicCast PureState byte. */
    native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 1U, &format, &native, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_DYNAMIC_CAST &&
          info.has_pure_state == 1U && info.pure_state == 3U && info.opaque_tail_size == 0U);
    CHECK(info.pins_offset == dynamic_pins_offset && info.class_payload_size == 1U &&
          editable_tail_offset > 0U);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* Derived node with unknown class tail preserves bytes opaquely. */
    native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 2U, &format, &native, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_NONE && info.opaque_tail_size == 2U);
    const uint8_t* tail = NULL;
    size_t tail_size = 0U;
    CHECK(uasset_blueprint_node_native_get_opaque_tail(native, &tail, &tail_size, &error) ==
          UASSET_OK);
    CHECK(tail_size == 2U && tail != NULL && tail[0] == 0xAAU && tail[1] == 0xBBU);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* Zero-payload documented classes accept exact zero tail. */
    native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 3U, &format, &native, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_BITMASK_LITERAL &&
          info.opaque_tail_size == 0U && info.class_payload_size == 0U);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* Actor is rejected; outputs unchanged. */
    uasset_blueprint_node_native* sentinel = (uasset_blueprint_node_native*)(uintptr_t)0x55U;
    native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 4U, &format, &native, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(native == sentinel);
    blueprint_fixture_release_package(&pkg);
}

static void test_native_cast_patch_trailing_and_byte_order(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t cast_patch_ref =
        add_native_class(&pkg, "DEPRECATED_K2Node_CastPatchToType", "/Script/BlueprintGraph");
    const int32_t editable_ref =
        add_native_class(&pkg, "K2Node_EditablePinBase", "/Script/BlueprintGraph");
    const int32_t dynamic_ref =
        add_native_class(&pkg, "K2Node_DynamicCast", "/Script/BlueprintGraph");
    const int32_t bitmask_ref =
        add_native_class(&pkg, "K2Node_BitmaskLiteral", "/Script/BlueprintGraph");
    blueprint_node_pin pins[2];
    make_node_pins(&pkg, pins);

    blueprint_fixture_buf cast_native;
    memset(&cast_native, 0, sizeof(cast_native));
    blueprint_node_put_pin_array(&pkg, &cast_native, pins, 2U);
    blueprint_node_put_user_pin_infos(&pkg, &cast_native, 2U);
    uint64_t offset = 0U;
    CHECK(add_node_export_bytes(&pkg, cast_patch_ref, "CastPatchNode", cast_native.data,
                                cast_native.size, &offset, 0U) == 0);

    blueprint_fixture_buf editable_trailing;
    memset(&editable_trailing, 0, sizeof(editable_trailing));
    blueprint_node_put_pin_array(&pkg, &editable_trailing, pins, 2U);
    blueprint_node_put_user_pin_infos(&pkg, &editable_trailing, 1U);
    blueprint_fixture_put_u8(&editable_trailing, 0xEEU);
    CHECK(add_node_export_bytes(&pkg, editable_ref, "EditableTrailing", editable_trailing.data,
                                editable_trailing.size, &offset, 0U) == 1);

    blueprint_fixture_buf dynamic_trailing;
    memset(&dynamic_trailing, 0, sizeof(dynamic_trailing));
    blueprint_node_put_pin_array(&pkg, &dynamic_trailing, pins, 2U);
    blueprint_fixture_put_u8(&dynamic_trailing, 1U);
    blueprint_fixture_put_u8(&dynamic_trailing, 0xEEU);
    CHECK(add_node_export_bytes(&pkg, dynamic_ref, "DynamicTrailing", dynamic_trailing.data,
                                dynamic_trailing.size, &offset, 0U) == 2);

    blueprint_fixture_buf cast_trailing;
    memset(&cast_trailing, 0, sizeof(cast_trailing));
    blueprint_node_put_pin_array(&pkg, &cast_trailing, pins, 2U);
    blueprint_node_put_user_pin_infos(&pkg, &cast_trailing, 1U);
    blueprint_fixture_put_u8(&cast_trailing, 0xEEU);
    CHECK(add_node_export_bytes(&pkg, cast_patch_ref, "CastTrailing", cast_trailing.data,
                                cast_trailing.size, &offset, 0U) == 3);

    blueprint_fixture_buf bitmask_trailing;
    memset(&bitmask_trailing, 0, sizeof(bitmask_trailing));
    blueprint_node_put_pin_array(&pkg, &bitmask_trailing, pins, 2U);
    blueprint_fixture_put_u8(&bitmask_trailing, 0xEEU);
    CHECK(add_node_export_bytes(&pkg, bitmask_ref, "BitmaskTrailing", bitmask_trailing.data,
                                bitmask_trailing.size, &offset, 0U) == 4);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_node_native* native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &format, &native, &error) ==
          UASSET_OK);
    uasset_blueprint_node_native_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE &&
          info.user_pin_count == 2U && info.opaque_tail_size == 0U);
    uasset_string_release(&info.class_path);
    uasset_blueprint_user_pin_info user_pins[2];
    memset(user_pins, 0, sizeof(user_pins));
    for (uint32_t index = 0U; index < 2U; ++index) {
        CHECK(uasset_blueprint_node_native_get_user_pin(native, index, &user_pins[index], &error) ==
              UASSET_OK);
    }
    CHECK(user_pins[0].pin_name_ref.index == (int32_t)blueprint_fixture_tag_name(&pkg, "NewPin") &&
          user_pins[0].pin_name_ref.number == 0);

    /* Re-encode the CastPatch node payload and decode it back. */
    uasset_blueprint_node_payload_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = (uint32_t)sizeof(desc);
    desc.class_index = cast_patch_ref;
    desc.user_pins = user_pins;
    desc.user_pin_count = 2U;
    desc.include_marker = 1U;
    uint8_t* payload = NULL;
    size_t payload_size = 0U;
    CHECK(uasset_blueprint_encode_node_payload(pkg.package, &format, &desc, &payload, &payload_size,
                                               &error) == UASSET_OK);
    CHECK(payload != NULL && payload_size > 0U);
    CHECK(add_encoded_node_export(&pkg, cast_patch_ref, "EncodedCast", payload, payload_size,
                                  NULL) == 5);
    uasset_buffer_release(payload);
    uasset_blueprint_node_native* encoded_native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 5U, &format, &encoded_native, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_node_native_get_info(encoded_native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE &&
          info.user_pin_count == 2U && info.opaque_tail_size == 0U);
    uasset_string_release(&info.class_path);
    uasset_blueprint_user_pin_info encoded_pin;
    memset(&encoded_pin, 0, sizeof(encoded_pin));
    CHECK(uasset_blueprint_node_native_get_user_pin(encoded_native, 0U, &encoded_pin, &error) ==
          UASSET_OK);
    CHECK(encoded_pin.pin_name.data != NULL && strcmp(encoded_pin.pin_name.data, "NewPin") == 0);
    uasset_blueprint_user_pin_info_release(&encoded_pin);
    uasset_blueprint_node_native_release(encoded_native);
    for (uint32_t index = 0U; index < 2U; ++index) {
        uasset_blueprint_user_pin_info_release(&user_pins[index]);
    }
    uasset_blueprint_node_native_release(native);

    /* Documented class payloads reject unaccounted trailing bytes. */
    uasset_blueprint_node_native* sentinel = (uasset_blueprint_node_native*)(uintptr_t)0x55U;
    for (uint32_t export_index = 1U; export_index <= 4U; ++export_index) {
        native = sentinel;
        CHECK(uasset_blueprint_decode_node_native(pkg.package, export_index, &format, &native,
                                                  &error) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(native == sentinel);
    }

    /* Big-endian CastPatch payload decode. */
    const uint32_t name_index = blueprint_fixture_tag_name(&pkg, "PinNum");
    blueprint_fixture_buf swapped_native;
    memset(&swapped_native, 0, sizeof(swapped_native));
    blueprint_node_put_i32_swapped(&swapped_native, 0);
    blueprint_node_put_i32_swapped(&swapped_native, 1);
    blueprint_node_put_user_pin_info_named_swapped(&pkg, &swapped_native, name_index, 4U, "bool",
                                                   1U, "Legacy");
    uint64_t swapped_offset = 0U;
    CHECK(add_node_export_bytes(&pkg, cast_patch_ref, "CastSwapped", swapped_native.data,
                                swapped_native.size, &swapped_offset, 0U) == 6);
    uasset_blueprint_format swapped = format;
    swapped.swapped = 1U;
    native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 6U, &swapped, &native, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_CAST_PATCH_TO_TYPE &&
          info.user_pin_count == 1U && info.pin_count == 0U && info.opaque_tail_size == 0U);
    uasset_string_release(&info.class_path);
    memset(&encoded_pin, 0, sizeof(encoded_pin));
    CHECK(uasset_blueprint_node_native_get_user_pin(native, 0U, &encoded_pin, &error) == UASSET_OK);
    CHECK(encoded_pin.pin_name_ref.index == (int32_t)name_index &&
          encoded_pin.pin_name_ref.number == 4);
    CHECK(encoded_pin.pin_name.data != NULL && strcmp(encoded_pin.pin_name.data, "PinNum_4") == 0);
    CHECK(encoded_pin.direction == 1U);
    uasset_blueprint_user_pin_info_release(&encoded_pin);
    uasset_blueprint_node_native_release(native);
    blueprint_fixture_release_package(&pkg);
}

static void test_native_decode_malformed_and_gates(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t editable_ref =
        add_native_class(&pkg, "K2Node_EditablePinBase", "/Script/BlueprintGraph");
    blueprint_node_pin pins[2];
    make_node_pins(&pkg, pins);

    /* Exact UEdGraphNode with trailing bytes is rejected. */
    blueprint_fixture_buf exact_native;
    memset(&exact_native, 0, sizeof(exact_native));
    blueprint_node_put_pin_array(&pkg, &exact_native, pins, 2U);
    blueprint_fixture_put_u8(&exact_native, 0xEEU);
    uint64_t offset = 0U;
    CHECK(add_node_export_bytes(&pkg, pkg.class_ed_graph_node_ref, "ExactTrailing",
                                exact_native.data, exact_native.size, &offset, 0U) == 0);

    /* Truncated FUserPinInfo count. */
    blueprint_fixture_buf truncated_native;
    memset(&truncated_native, 0, sizeof(truncated_native));
    blueprint_node_put_pin_array(&pkg, &truncated_native, pins, 2U);
    blueprint_fixture_put_u8(&truncated_native, 0x01U); /* partial int32 count */
    CHECK(add_node_export_bytes(&pkg, editable_ref, "TruncatedPins", truncated_native.data,
                                truncated_native.size, &offset, 0U) == 1);

    /* Negative FUserPinInfo count. */
    blueprint_fixture_buf negative_native;
    memset(&negative_native, 0, sizeof(negative_native));
    blueprint_node_put_pin_array(&pkg, &negative_native, pins, 2U);
    blueprint_fixture_put_i32(&negative_native, -1);
    CHECK(add_node_export_bytes(&pkg, editable_ref, "NegativePins", negative_native.data,
                                negative_native.size, &offset, 0U) == 2);

    /* CDO body rejects the native Pins array. */
    CHECK(add_node_export_bytes(&pkg, pkg.class_ed_graph_node_ref, "CdoNode", exact_native.data,
                                exact_native.size, &offset, 0x00000010U) == 3);

    /* FUserPinInfo count above the 65536 limit. */
    blueprint_fixture_buf huge_native;
    memset(&huge_native, 0, sizeof(huge_native));
    blueprint_node_put_pin_array(&pkg, &huge_native, pins, 2U);
    blueprint_fixture_put_i32(&huge_native, 65537);
    CHECK(add_node_export_bytes(&pkg, editable_ref, "HugePins", huge_native.data, huge_native.size,
                                &offset, 0U) == 4);

    /* Out-of-range PinName FName reference. */
    blueprint_fixture_buf bad_pin_name;
    memset(&bad_pin_name, 0, sizeof(bad_pin_name));
    blueprint_node_put_pin_array(&pkg, &bad_pin_name, pins, 2U);
    blueprint_fixture_put_i32(&bad_pin_name, 1);
    blueprint_fixture_put_u32(&bad_pin_name, 0xFFFFU);
    blueprint_fixture_put_u32(&bad_pin_name, 0U);
    CHECK(add_node_export_bytes(&pkg, editable_ref, "BadPinName", bad_pin_name.data,
                                bad_pin_name.size, &offset, 0U) == 5);

    /* Truncated entry after PinType (direction missing). */
    blueprint_fixture_buf missing_direction;
    memset(&missing_direction, 0, sizeof(missing_direction));
    blueprint_node_put_pin_array(&pkg, &missing_direction, pins, 2U);
    blueprint_fixture_put_i32(&missing_direction, 1);
    blueprint_fixture_put_name(&missing_direction, blueprint_fixture_tag_name(&pkg, "NewPin"));
    blueprint_node_put_pin_type(&pkg, &missing_direction, "exec");
    CHECK(add_node_export_bytes(&pkg, editable_ref, "MissingDirection", missing_direction.data,
                                missing_direction.size, &offset, 0U) == 6);

    /* Connectivity and pin-array truncation. */
    blueprint_fixture_buf truncated_pins;
    memset(&truncated_pins, 0, sizeof(truncated_pins));
    blueprint_node_put_pin_array(&pkg, &truncated_pins, pins, 2U);
    CHECK(add_node_export_bytes(&pkg, pkg.class_ed_graph_node_ref, "TruncatedPinsArray",
                                truncated_pins.data, truncated_pins.size - 4U, &offset, 0U) == 7);

    /* Malformed category FName reference inside FEdGraphPinType. */
    blueprint_fixture_buf bad_pin_type;
    memset(&bad_pin_type, 0, sizeof(bad_pin_type));
    blueprint_node_put_pin_array(&pkg, &bad_pin_type, pins, 2U);
    blueprint_fixture_put_i32(&bad_pin_type, 1);
    blueprint_fixture_put_name(&bad_pin_type, blueprint_fixture_tag_name(&pkg, "NewPin"));
    blueprint_fixture_put_u32(&bad_pin_type, 0xFFFEU);
    blueprint_fixture_put_u32(&bad_pin_type, 0U);
    blueprint_node_put_pin_type(&pkg, &bad_pin_type, "exec");
    blueprint_fixture_put_u8(&bad_pin_type, 0U);
    blueprint_fixture_put_fstring(&bad_pin_type, "Default");
    CHECK(add_node_export_bytes(&pkg, editable_ref, "BadPinType", bad_pin_type.data,
                                bad_pin_type.size, &offset, 0U) == 8);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_node_native* sentinel = (uasset_blueprint_node_native*)(uintptr_t)0x55U;
    uasset_blueprint_node_native* native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &format, &native, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(native == sentinel);
    native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 1U, &format, &native, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(native == sentinel);
    native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 2U, &format, &native, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(native == sentinel);
    native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 3U, &format, &native, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(native == sentinel);
    for (uint32_t export_index = 4U; export_index <= 8U; ++export_index) {
        native = sentinel;
        CHECK(uasset_blueprint_decode_node_native(pkg.package, export_index, &format, &native,
                                                  &error) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(native == sentinel);
    }

    /* Pre-EdGraphPinOptimized format rejects pin array decode. */
    uasset_blueprint_format old_format = format;
    old_format.blueprints_object_version = 3;
    native = sentinel;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &old_format, &native, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(native == sentinel);
    blueprint_fixture_release_package(&pkg);
}

static void test_encode_node_payload_roundtrip(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t dynamic_ref =
        add_native_class(&pkg, "K2Node_DynamicCast", "/Script/BlueprintGraph");
    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));

    uasset_blueprint_pin_array_entry pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].is_null = 1U;
    uasset_blueprint_node_payload_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = (uint32_t)sizeof(desc);
    desc.class_index = dynamic_ref;
    desc.pins = pins;
    desc.pin_count = 1U;
    desc.has_dynamic_cast_pure_state = 1U;
    desc.dynamic_cast_pure_state = 4U;
    desc.include_marker = 1U;
    uint8_t* payload = NULL;
    size_t payload_size = 0U;
    CHECK(uasset_blueprint_encode_node_payload(pkg.package, &format, &desc, &payload, &payload_size,
                                               &error) == UASSET_OK);
    CHECK(payload != NULL && payload_size > 0U);
    uint64_t script_size = 0U;
    CHECK(add_encoded_node_export(&pkg, dynamic_ref, "EncodedDynamic", payload, payload_size,
                                  &script_size) == 0);
    /* The encoded payload starts with the script, then the 4-byte marker, then native Pins. */
    const uint64_t pins_offset = script_size + 4U;
    uasset_buffer_release(payload);

    uasset_blueprint_node_native* native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &format, &native, &error) ==
          UASSET_OK);
    CHECK(native != NULL);
    uasset_blueprint_node_native_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_K2_DYNAMIC_CAST &&
          info.pin_count == 1U && info.pins_size == 8U && info.pins_offset == pins_offset);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* Incompatible class/payload: exact node with dynamic payload is rejected. */
    desc.class_index = pkg.class_ed_graph_node_ref;
    payload = NULL;
    payload_size = 0U;
    CHECK(uasset_blueprint_encode_node_payload(pkg.package, &format, &desc, &payload, &payload_size,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(payload == NULL && payload_size == 0U);
    blueprint_fixture_release_package(&pkg);
}

static uasset_status expect_encode_desc(blueprint_fixture_pkg* pkg,
                                        const uasset_blueprint_format* format,
                                        const uasset_blueprint_node_payload_desc* desc) {
    uint8_t* output = (uint8_t*)(uintptr_t)0x55U;
    size_t output_size = 777U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uasset_status status = uasset_blueprint_encode_node_payload(
        pkg->package, format, desc, &output, &output_size, &error);
    if (status == UASSET_OK) {
        CHECK(output != (uint8_t*)(uintptr_t)0x55U);
        uasset_buffer_release(output);
    } else {
        CHECK(output == (uint8_t*)(uintptr_t)0x55U && output_size == 777U);
    }
    return status;
}

static void test_encode_node_payload_validation_matrix(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t editable_ref =
        add_native_class(&pkg, "K2Node_EditablePinBase", "/Script/BlueprintGraph");
    const int32_t cast_ref =
        add_native_class(&pkg, "DEPRECATED_K2Node_CastPatchToType", "/Script/BlueprintGraph");
    const int32_t dynamic_ref =
        add_native_class(&pkg, "K2Node_DynamicCast", "/Script/BlueprintGraph");
    const int32_t bitmask_ref =
        add_native_class(&pkg, "K2Node_BitmaskLiteral", "/Script/BlueprintGraph");
    const int32_t gameplay_ref =
        add_native_class(&pkg, "K2Node_GameplayCueEvent", "/Script/BlueprintGraph");
    const int32_t call_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    uasset_blueprint_format format = make_format();

    blueprint_fixture_buf pin_bytes;
    memset(&pin_bytes, 0, sizeof(pin_bytes));
    blueprint_fixture_put_i32(&pin_bytes, 1);
    blueprint_node_put_user_pin_info_named(
        &pkg, &pin_bytes, blueprint_fixture_tag_name(&pkg, "NewPin"), 0U, "exec", 0U, "DefaultA");
    uasset_blueprint_user_pin_info user_pin;
    memset(&user_pin, 0, sizeof(user_pin));
    CHECK(decode_first_user_pin(&pkg, &pin_bytes, &format, &user_pin));

    uasset_blueprint_pin_array_entry null_pin;
    memset(&null_pin, 0, sizeof(null_pin));
    null_pin.is_null = 1U;
    const uint8_t opaque[2] = {0xAAU, 0xBBU};

    uasset_blueprint_node_payload_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = (uint32_t)sizeof(desc);
    desc.pins = &null_pin;
    desc.pin_count = 1U;
    desc.include_marker = 1U;

    /* Exact UEdGraphNode. */
    desc.class_index = pkg.class_ed_graph_node_ref;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
    desc.user_pins = &user_pin;
    desc.user_pin_count = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.user_pin_count = 0U;
    desc.user_pins = NULL;
    desc.has_dynamic_cast_pure_state = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.has_dynamic_cast_pure_state = 0U;
    desc.opaque_class_tail = opaque;
    desc.opaque_class_tail_size = 2U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.opaque_class_tail = NULL;
    desc.opaque_class_tail_size = 0U;

    /* Editable-pin and CastPatch classes. */
    const int32_t user_classes[2] = {editable_ref, cast_ref};
    for (int index = 0; index < 2; ++index) {
        desc.class_index = user_classes[index];
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
        desc.user_pins = &user_pin;
        desc.user_pin_count = 1U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
        desc.user_pin_count = 0U;
        desc.user_pins = NULL;
        desc.has_dynamic_cast_pure_state = 1U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.has_dynamic_cast_pure_state = 0U;
        desc.opaque_class_tail = opaque;
        desc.opaque_class_tail_size = 2U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.opaque_class_tail = NULL;
        desc.opaque_class_tail_size = 0U;
    }

    /* DynamicCast class. */
    desc.class_index = dynamic_ref;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.has_dynamic_cast_pure_state = 1U;
    desc.dynamic_cast_pure_state = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
    desc.user_pins = &user_pin;
    desc.user_pin_count = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.user_pin_count = 0U;
    desc.user_pins = NULL;
    desc.opaque_class_tail = opaque;
    desc.opaque_class_tail_size = 2U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.opaque_class_tail = NULL;
    desc.opaque_class_tail_size = 0U;
    desc.has_dynamic_cast_pure_state = 0U;

    /* Documented no-payload classes. */
    const int32_t no_payload[2] = {bitmask_ref, gameplay_ref};
    for (int index = 0; index < 2; ++index) {
        desc.class_index = no_payload[index];
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
        desc.user_pins = &user_pin;
        desc.user_pin_count = 1U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.user_pin_count = 0U;
        desc.user_pins = NULL;
        desc.has_dynamic_cast_pure_state = 1U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.has_dynamic_cast_pure_state = 0U;
        desc.opaque_class_tail = opaque;
        desc.opaque_class_tail_size = 2U;
        CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.opaque_class_tail = NULL;
        desc.opaque_class_tail_size = 0U;
    }

    /* Undocumented derived class tail accepts opaque tail and rejects payloads. */
    desc.class_index = call_ref;
    desc.opaque_class_tail = opaque;
    desc.opaque_class_tail_size = 2U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_OK);
    desc.user_pins = &user_pin;
    desc.user_pin_count = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.user_pin_count = 0U;
    desc.user_pins = NULL;
    desc.has_dynamic_cast_pure_state = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);
    desc.has_dynamic_cast_pure_state = 0U;

    /* Opaque class tail full encode/decode roundtrip. */
    uint8_t* payload = NULL;
    size_t payload_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_blueprint_encode_node_payload(pkg.package, &format, &desc, &payload, &payload_size,
                                               &error) == UASSET_OK);
    CHECK(add_encoded_node_export(&pkg, call_ref, "OpaqueCall", payload, payload_size, NULL) == 0);
    uasset_buffer_release(payload);
    uasset_blueprint_node_native* native = NULL;
    CHECK(uasset_blueprint_decode_node_native(pkg.package, 0U, &format, &native, &error) ==
          UASSET_OK);
    uasset_blueprint_node_native_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_node_native_get_info(native, &info, &error) == UASSET_OK);
    CHECK(info.payload_kind == UASSET_BLUEPRINT_NODE_PAYLOAD_NONE && info.opaque_tail_size == 2U);
    const uint8_t* tail = NULL;
    size_t tail_size = 0U;
    CHECK(uasset_blueprint_node_native_get_opaque_tail(native, &tail, &tail_size, &error) ==
          UASSET_OK);
    CHECK(tail_size == 2U && tail != NULL && tail[0] == 0xAAU && tail[1] == 0xBBU);
    uasset_string_release(&info.class_path);
    uasset_blueprint_node_native_release(native);

    /* Class index edges: null and out-of-range indices are rejected. */
    desc.class_index = 0;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    desc.class_index = 999;
    CHECK(expect_encode_desc(&pkg, &format, &desc) != UASSET_OK);
    desc.class_index = call_ref;
    desc.struct_size = 1U;
    CHECK(expect_encode_desc(&pkg, &format, &desc) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_blueprint_user_pin_info_release(&user_pin);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_classification();
    test_user_pin_infos_roundtrip();
    test_user_pin_ref_identity_and_forms();
    test_dynamic_cast_payload();
    test_native_decode_payloads();
    test_native_cast_patch_trailing_and_byte_order();
    test_native_decode_malformed_and_gates();
    test_encode_node_payload_roundtrip();
    test_encode_node_payload_validation_matrix();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
