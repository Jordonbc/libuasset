// SPDX-License-Identifier: MPL-2.0

#include "support/blueprint/blueprint_fixture.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

uasset_blueprint_format make_format(int32_t framework) {
    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = framework;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

void test_blueprint_guid_states() {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    const uint32_t n_guid_prop = blueprint_fixture_tag_name(&pkg, "BlueprintGuid");
    const uint32_t n_struct = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid_type = blueprint_fixture_tag_name(&pkg, "Guid");

    for (int variant = 0; variant < 2; ++variant) {
        blueprint_fixture_buf payload{};
        blueprint_fixture_put_u8(&payload, 0U);
        blueprint_fixture_buf value{};
        if (variant == 0) {
            blueprint_fixture_put_guid(&value, 0U, 0U, 0U, 0U);
        } else {
            blueprint_fixture_put_guid(&value, 0xCAFEU, 0xBABEU, 0x1234U, 0x5678U);
        }
        const blueprint_fixture_type_node nodes[] = {
            {n_struct, 1}, {n_guid_type, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid_prop, nodes, 3U, 0x08U, nullptr, value.data,
                                  value.size);
        blueprint_fixture_put_terminator(&payload);
        const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
        blueprint_fixture_put_u32(&payload, 0U); /* lazy GUID marker */
        if (blueprint_fixture_add_export(&pkg, pkg.class_blueprint_core_ref,
                                         blueprint_fixture_tag_name(&pkg, "GuidAsset"),
                                         payload.data, payload.size, script_end, 0U) != variant) {
            CHECK(false);
        }
    }
    uasset_blueprint_format format = make_format(40);
    uasset_error error{};
    for (int variant = 0; variant < 2; ++variant) {
        uasset_blueprint_object* object = nullptr;
        CHECK(uasset_blueprint_decode_object(pkg.package, static_cast<uint32_t>(variant), &format,
                                             nullptr, &object, &error) == UASSET_OK);
        uasset_blueprint_object_info info{};
        CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
        CHECK(info.has_blueprint_guid == 1U);
        if (variant == 0) {
            CHECK(info.blueprint_guid_is_zero == 1U && info.blueprint_guid_is_valid == 0U);
            CHECK(info.blueprint_guid_fill_unavailable == 1U);
            bool all_zero = true;
            for (std::uint8_t byte : info.blueprint_guid) {
                all_zero = all_zero && byte == 0U;
            }
            CHECK(all_zero);
        } else {
            CHECK(info.blueprint_guid_is_zero == 0U && info.blueprint_guid_is_valid == 1U &&
                  info.blueprint_guid_fill_unavailable == 0U);
        }
        /* Stored tag bytes including the BlueprintGuid value are preserved. */
        const std::uint8_t* raw = nullptr;
        std::size_t raw_size = 0U;
        CHECK(uasset_blueprint_object_get_tag_raw(object, 0U, &raw, &raw_size, &error) ==
              UASSET_OK);
        CHECK(raw != nullptr && raw_size >= 16U);
        uasset_blueprint_object_release(object);
    }
    blueprint_fixture_release_package(&pkg);
}

void test_editor_tags_codec() {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    const uint32_t n_type_key = blueprint_fixture_tag_name(&pkg, "BlueprintType");
    const uint32_t n_display_key = blueprint_fixture_tag_name(&pkg, "BlueprintDisplayName");
    const uint32_t n_iface_key = blueprint_fixture_tag_name(&pkg, "ImplementedInterfaces");

    blueprint_fixture_buf unsorted{};
    blueprint_fixture_put_i32(&unsorted, 3);
    blueprint_fixture_put_name(&unsorted, n_display_key);
    blueprint_fixture_put_fstring(&unsorted, "My BP");
    blueprint_fixture_put_name(&unsorted, n_type_key);
    blueprint_fixture_put_fstring(&unsorted, "Normal");
    blueprint_fixture_put_name(&unsorted, n_iface_key);
    blueprint_fixture_put_fstring(&unsorted, "I1,I2");

    uasset_blueprint_editor_tags_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.fortnite_main_branch_version = 57;
    context.editor_only_filtered = 1U;
    uasset_error error{};

    uasset_blueprint_editor_tags* tags = nullptr;
    std::size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, unsorted.data, unsorted.size, &context,
                                              &tags, &consumed, &error) == UASSET_OK);
    CHECK(tags != nullptr && consumed == unsorted.size);
    CHECK(uasset_blueprint_editor_tags_count(tags) == 3U);

    /* Load re-sorts by key: BlueprintType, BlueprintDisplayName, ImplementedInterfaces? Bytewise:
     * "BlueprintDisplayName" < "BlueprintType" < "ImplementedInterfaces". */
    const char* expected_keys[3] = {"BlueprintDisplayName", "BlueprintType",
                                    "ImplementedInterfaces"};
    const char* expected_values[3] = {"My BP", "Normal", "I1,I2"};
    uasset_blueprint_editor_tags_entry entries[3];
    for (uint32_t index = 0; index < 3U; ++index) {
        std::memset(&entries[index], 0, sizeof(entries[index]));
        CHECK(uasset_blueprint_editor_tags_get_entry(tags, index, &entries[index], &error) ==
              UASSET_OK);
        CHECK(entries[index].name_text.data != nullptr &&
              std::strcmp(entries[index].name_text.data, expected_keys[index]) == 0);
        CHECK(entries[index].value.data != nullptr &&
              std::strcmp(entries[index].value.data, expected_values[index]) == 0);
    }

    /* Encoder emits canonical sorted wire bytes. */
    uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_editor_tags(pkg.package, entries, 3U, &context, &encoded,
                                              &encoded_size, &error) == UASSET_OK);
    CHECK(encoded != nullptr && encoded_size == unsorted.size);
    uasset_blueprint_editor_tags* reparsed = nullptr;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, encoded, encoded_size, &context,
                                              &reparsed, &consumed, &error) == UASSET_OK);
    CHECK(reparsed != nullptr && consumed == encoded_size);
    for (uint32_t index = 0; index < 3U; ++index) {
        uasset_blueprint_editor_tags_entry entry;
        std::memset(&entry, 0, sizeof(entry));
        CHECK(uasset_blueprint_editor_tags_get_entry(reparsed, index, &entry, &error) == UASSET_OK);
        CHECK(entry.name_text.data != nullptr &&
              std::strcmp(entry.name_text.data, expected_keys[index]) == 0);
        uasset_blueprint_editor_tags_entry_release(&entry);
    }
    uasset_blueprint_editor_tags_release(reparsed);
    uasset_buffer_release(encoded);
    for (uasset_blueprint_editor_tags_entry& entry : entries) {
        uasset_blueprint_editor_tags_entry_release(&entry);
    }
    uasset_blueprint_editor_tags_release(tags);

    /* Gate / filtered rejection: no cooked admission. */
    context.fortnite_main_branch_version = 56;
    tags = reinterpret_cast<uasset_blueprint_editor_tags*>(static_cast<std::uintptr_t>(1U));
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, unsorted.data, unsorted.size, &context,
                                              &tags, &consumed,
                                              &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(tags == reinterpret_cast<uasset_blueprint_editor_tags*>(static_cast<std::uintptr_t>(1U)));
    context.fortnite_main_branch_version = 57;
    context.editor_only_filtered = 0U;
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, unsorted.data, unsorted.size, &context,
                                              &tags, &consumed,
                                              &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    context.editor_only_filtered = 1U;

    /* Duplicate key and trailing bytes are malformed. */
    blueprint_fixture_buf duplicate = unsorted;
    duplicate.size = 0U;
    blueprint_fixture_put_i32(&duplicate, 2);
    blueprint_fixture_put_name(&duplicate, n_type_key);
    blueprint_fixture_put_fstring(&duplicate, "A");
    blueprint_fixture_put_name(&duplicate, n_type_key);
    blueprint_fixture_put_fstring(&duplicate, "B");
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, duplicate.data, duplicate.size, &context,
                                              &tags, &consumed,
                                              &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<std::uint8_t> trailing(unsorted.data, unsorted.data + unsorted.size);
    trailing.push_back(0xAAU);
    CHECK(uasset_blueprint_decode_editor_tags(pkg.package, trailing.data(), trailing.size(),
                                              &context, &tags, &consumed,
                                              &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    blueprint_fixture_release_package(&pkg);
}

void test_pin_legacy_terminal_and_flags() {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    const uint32_t n_cat = blueprint_fixture_tag_name(&pkg, "PinCategory");
    const uint32_t n_sub = blueprint_fixture_tag_name(&pkg, "PinSubCategory");
    const uint32_t n_tcat = blueprint_fixture_tag_name(&pkg, "TerminalCategory");
    const uint32_t n_tsub = blueprint_fixture_tag_name(&pkg, "TerminalSubCategory");
    const uint32_t n_pin = blueprint_fixture_tag_name(&pkg, "PinName");

    /* Framework 30: pre-PinsStoreFName terminal/category names use FString. */
    uasset_blueprint_format legacy = make_format(30);
    uasset_blueprint_pin_type_desc pin_type{};
    pin_type.struct_size = static_cast<std::uint32_t>(sizeof(pin_type));
    pin_type.pin_category.index = n_cat;
    pin_type.pin_sub_category.index = n_sub;
    pin_type.container_type = 3U; /* Map */
    pin_type.terminal.category.index = n_tcat;
    pin_type.terminal.sub_category.index = n_tsub;
    uasset_error error{};
    uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin_type(pkg.package, &pin_type, &legacy, &encoded, &encoded_size,
                                           &error) == UASSET_OK);
    CHECK(encoded != nullptr && encoded_size > 4U);
    if (encoded != nullptr && encoded_size > 4U) {
        std::int32_t count = 0;
        std::memcpy(&count, encoded, 4U);
        CHECK(count == static_cast<std::int32_t>(std::strlen("PinCategory") + 1U));
    }
    uasset_blueprint_pin_type decoded{};
    std::size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(pkg.package, encoded, encoded_size, &legacy, &decoded,
                                           &consumed, &error) == UASSET_OK);
    CHECK(consumed == encoded_size && decoded.pin_category_is_fname == 0U);
    CHECK(decoded.pin_category.data != nullptr &&
          std::strcmp(decoded.pin_category.data, "PinCategory") == 0);
    CHECK(decoded.terminal_category.data != nullptr &&
          std::strcmp(decoded.terminal_category.data, "TerminalCategory") == 0);
    CHECK(decoded.terminal_sub_category.data != nullptr &&
          std::strcmp(decoded.terminal_sub_category.data, "TerminalSubCategory") == 0);
    uasset_blueprint_pin_type_release(&decoded);
    uasset_buffer_release(encoded);

    /* Raw Pin Flags preserve unknown/transacting-only bits through encode/decode. */
    uasset_blueprint_format modern = make_format(40);
    blueprint_fixture_buf ftext{};
    blueprint_fixture_put_ftext_none(&ftext, nullptr);
    uasset_blueprint_pin_desc pin{};
    pin.struct_size = static_cast<std::uint32_t>(sizeof(pin));
    pin.owning_node = -1;
    for (int byte = 0; byte < 16; ++byte) {
        pin.pin_id[byte] = static_cast<std::uint8_t>(byte + 1);
        pin.persistent_guid[byte] = static_cast<std::uint8_t>(0xF0U - byte);
    }
    pin.pin_name.index = n_pin;
    pin.pin_name_text = "PinName";
    pin.pin_name_text_size = std::strlen("PinName");
    pin.friendly_name = ftext.data;
    pin.friendly_name_size = ftext.size;
    pin.source_index = 3;
    pin.pin_tool_tip = "Tip";
    pin.pin_tool_tip_size = std::strlen("Tip");
    pin.direction = 1U;
    pin.pin_type.struct_size = static_cast<std::uint32_t>(sizeof(pin.pin_type));
    pin.pin_type.pin_category.index = n_cat;
    pin.pin_type.pin_sub_category.index = n_sub;
    pin.pin_type.container_type = 0U;
    pin.default_value = "D";
    pin.default_value_size = 1U;
    pin.autogenerated_default_value = "A";
    pin.autogenerated_default_value_size = 1U;
    pin.default_text_value = ftext.data;
    pin.default_text_value_size = ftext.size;
    pin.parent_pin.struct_size = static_cast<std::uint32_t>(sizeof(pin.parent_pin));
    pin.parent_pin.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    pin.reference_pass_through_connection.struct_size =
        static_cast<std::uint32_t>(sizeof(pin.reference_pass_through_connection));
    pin.reference_pass_through_connection.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    /* Transacting-only bit 8 is refused on ordinary package encode. */
    pin.flags = 0x101U;
    encoded = nullptr;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin(pkg.package, &pin, &modern, &encoded, &encoded_size,
                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(encoded == nullptr && encoded_size == 0U);
    /* Persistent bits round-trip exactly. */
    pin.flags = 0x81U; /* snapped parent + hidden */
    encoded = nullptr;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin(pkg.package, &pin, &modern, &encoded, &encoded_size,
                                      &error) == UASSET_OK);
    uasset_blueprint_pin out{};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(pkg.package, encoded, encoded_size, &modern, &out, &consumed,
                                      &error) == UASSET_OK);
    CHECK(consumed == encoded_size && out.flags == 0x81U && out.has_flags == 1U);
    CHECK(out.is_hidden == 1U && out.has_snapped_parent == 1U);
    /* Decoder keeps raw unknown/transacting bits (no silent drop). */
    encoded[encoded_size - 4U] = 0x07U;
    encoded[encoded_size - 3U] = 0x01U;
    uasset_blueprint_pin raw{};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(pkg.package, encoded, encoded_size, &modern, &raw, &consumed,
                                      &error) == UASSET_OK);
    CHECK(consumed == encoded_size && raw.flags == 0x107U);
    uasset_blueprint_pin_release(&raw);
    uasset_blueprint_pin_release(&out);
    uasset_buffer_release(encoded);
    blueprint_fixture_release_package(&pkg);
}

} // namespace

int main() {
    test_blueprint_guid_states();
    test_editor_tags_codec();
    test_pin_legacy_terminal_and_flags();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
