// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_structs.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../support/property/property_value_fixture.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr int32_t GUE4 = 522;
constexpr int32_t GUE5 = 1018;
constexpr uint32_t GCountable = UASSET_NATIVE_STRUCT_FLAG_COUNTING_OR_REF_COLLECTOR;
constexpr uint32_t GNonSeekable = UASSET_NATIVE_STRUCT_FLAG_NON_SEEKABLE;
constexpr uint32_t GLegacyColor = UASSET_NATIVE_STRUCT_FLAG_LEGACY_COLOR_MATERIAL_INPUT;

uasset_native_struct_format format(uint32_t kind, uint32_t flags = 0U, uint32_t swapped = 0U) {
    uasset_native_struct_format result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.kind = kind;
    result.file_version_ue4 = GUE4;
    result.file_version_ue5 = GUE5;
    result.swapped = swapped;
    result.flags = flags;
    return result;
}

void append_u8(std::vector<uint8_t>& out, uint8_t value) {
    out.push_back(value);
}

void append_u32(std::vector<uint8_t>& out, uint32_t value, bool swapped = false) {
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<uint8_t>& out, int32_t value, bool swapped = false) {
    append_u32(out, static_cast<uint32_t>(value), swapped);
}

void append_name(std::vector<uint8_t>& out, int32_t index, int32_t number, bool swapped = false) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_bool(std::vector<uint8_t>& out, bool swapped = false) {
    append_u32(out, 0U, swapped);
}

void append_fstring(std::vector<uint8_t>& out, const char* text, bool swapped = false) {
    const size_t length = std::strlen(text);
    append_i32(out, static_cast<int32_t>(length + 1U), swapped);
    for (size_t i = 0; i < length; ++i) {
        out.push_back(static_cast<uint8_t>(text[i]));
    }
    out.push_back(0U);
}

void selection_table() {
    uasset_native_struct_selection_info info{};
    CHECK(uasset_native_struct_select("FInstancedStruct", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_INSTANCED_STRUCT);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("PerPlatformInt", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PER_PLATFORM_INT && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FSharedStruct", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_TAGGED_ONLY && info.has_wire_codec == 0U);
    CHECK(uasset_native_struct_select("FAlphaBlendArgs", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH &&
          info.has_post_serialize == 1U);
    CHECK(uasset_native_struct_select("FUnknownType", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_NONE);
    // 13.4 plugin dispatch shares the same classification gateway.
    CHECK(uasset_native_struct_select("FNodeID", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FEditorOnlyAssetReference", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH);
    CHECK(uasset_native_struct_select("FDataCacheDuplicatedObjectData", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_DATA_CACHE_DUPLICATED_OBJECT_DATA &&
          info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FOverriddenPropertyNode", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_OVERRIDDEN_PROPERTY_NODE && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FInstancedPropertyBag", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FFieldPath", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_FIELD_PATH && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FPerPlatformFrameRate", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PER_PLATFORM_FRAME_RATE && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FStateTreeTasksCompletionStatus", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_STATE_TREE_TASKS_COMPLETION_STATUS);
    CHECK(uasset_native_struct_select(nullptr, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void instanced_struct_roundtrip(bool swapped) {
    uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT, 0U, swapped);
    std::vector<uint8_t> wire;
    append_i32(wire, -3, swapped);
    append_i32(wire, 4, swapped);
    wire.insert(wire.end(), {1U, 2U, 3U, 4U});
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.kind == UASSET_NATIVE_STRUCT_INSTANCED_STRUCT && value.object_ref == -3);
    CHECK(value.serial_size == 4 && value.payload_size == 4U);
    CHECK(value.payload[0] == 1U && value.payload[3] == 4U);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // Counting/ref-collector and non-seekable branches omit the size word.
    for (const uint32_t flags : {GCountable, GNonSeekable}) {
        uasset_native_struct_format no_size =
            format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT, flags, swapped);
        std::vector<uint8_t> bare;
        append_i32(bare, 7, swapped);
        bare.insert(bare.end(), {9U, 8U});
        decoded = nullptr;
        CHECK(uasset_native_struct_decode(&no_size, bare.data(), bare.size(), &decoded, nullptr) ==
              UASSET_OK);
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.object_ref == 7 && value.payload_size == 2U && value.serial_size == 0);
        encoded = nullptr;
        CHECK(uasset_native_struct_encode(&no_size, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == bare.size() && std::memcmp(encoded, bare.data(), bare.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // Legacy magic header is preserved losslessly.
    uasset_native_struct_format legacy_fmt =
        format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT, 0U, swapped);
    std::vector<uint8_t> legacy;
    append_u32(legacy, 0xABABABABU, swapped);
    append_u8(legacy, 2U);
    append_i32(legacy, 0, swapped);
    append_i32(legacy, 1, swapped);
    append_u8(legacy, 0x55U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&legacy_fmt, legacy.data(), legacy.size(), &decoded,
                                      nullptr) == UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.legacy_header == 1U && value.legacy_version == 2U && value.serial_size == 1);
    encoded = nullptr;
    CHECK(uasset_native_struct_encode(&legacy_fmt, &value, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded_size == legacy.size() && std::memcmp(encoded, legacy.data(), legacy.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // Truncated payload and trailing bytes are rejected.
    std::vector<uint8_t> truncated(wire.begin(), wire.end() - 1U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, truncated.data(), truncated.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> trailing = wire;
    trailing.push_back(0U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, trailing.data(), trailing.size(), &decoded, nullptr) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
}

void instanced_container_and_gates(bool swapped) {
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT_CONTAINER, 0U, swapped);
    std::vector<uint8_t> wire;
    append_u8(wire, 0U);
    append_i32(wire, 2, swapped);
    append_i32(wire, 10, swapped);
    append_i32(wire, -4, swapped);
    append_i32(wire, 1, swapped);
    append_u8(wire, 0xAAU);
    append_i32(wire, 2, swapped);
    append_u8(wire, 0xBBU);
    append_u8(wire, 0xCCU);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.entry_count == 2U);
    CHECK(value.entries[0].int_key == 10 && value.entries[0].payload_size == 1U);
    CHECK(value.entries[1].int_key == -4 && value.entries[1].serial_size == 2);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
    // Unsupported container version.
    std::vector<uint8_t> bad_version = wire;
    bad_version[0] = 1U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_version.data(), bad_version.size(), &decoded,
                                      nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
}

void per_platform_and_quality(bool swapped) {
    // PerPlatformInt with map.
    uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_PER_PLATFORM_INT, 0U, swapped);
    std::vector<uint8_t> wire;
    append_bool(wire, swapped);
    append_i32(wire, -2, swapped);
    append_i32(wire, 1, swapped);
    append_name(wire, 4, 0, swapped);
    append_i32(wire, 9, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.cooked == 0U && static_cast<int32_t>(value.default_bits) == -2);
    CHECK(value.entry_count == 1U && value.entries[0].name_key.index == 4 &&
          static_cast<int32_t>(value.entries[0].value_bits) == 9);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // PerPlatformBool cooked omits map.
    fmt = format(UASSET_NATIVE_STRUCT_PER_PLATFORM_BOOL, 0U, swapped);
    std::vector<uint8_t> cooked_wire;
    append_u32(cooked_wire, 1U, swapped);
    append_u32(cooked_wire, 1U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, cooked_wire.data(), cooked_wire.size(), &decoded,
                                      nullptr) == UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.cooked == 1U && value.default_bits == 1U && value.entry_count == 0U);
    uasset_native_struct_release(decoded);
    // Invalid bool value is malformed.
    std::vector<uint8_t> bad_bool = cooked_wire;
    bad_bool[0] = 2U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_bool.data(), bad_bool.size(), &decoded, nullptr) ==
          UASSET_ERROR_MALFORMED_PROPERTY);

    // PerQualityLevelFloat with map entry.
    fmt = format(UASSET_NATIVE_STRUCT_PER_QUALITY_LEVEL_FLOAT, 0U, swapped);
    std::vector<uint8_t> quality;
    append_u32(quality, 1U, swapped);
    append_u32(quality, 0x3F800000U, swapped);
    append_i32(quality, 1, swapped);
    append_i32(quality, 3, swapped);
    append_u32(quality, 0x40000000U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, quality.data(), quality.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.default_bits == 0x3F800000U && value.entry_count == 1U);
    CHECK(value.entries[0].int_key == 3 && value.entries[0].value_bits == 0x40000000U);
    uasset_native_struct_release(decoded);
}

void remaining_fixed_and_variable(bool swapped) {
    // CompressedRichCurve.
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_COMPRESSED_RICH_CURVE, 0U, swapped);
    std::vector<uint8_t> curve;
    curve.insert(curve.end(), {1U, 2U, 3U, 4U});
    append_i32(curve, 7, swapped);
    append_i32(curve, 3, swapped);
    curve.insert(curve.end(), {0xAAU, 0xBBU, 0xCCU});
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, curve.data(), curve.size(), &decoded, nullptr) ==
          UASSET_OK);
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.byte_values[0] == 1U && value.byte_values[3] == 4U);
    CHECK(value.int_values[0] == 7 && value.payload_size == 3U);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == curve.size() && std::memcmp(encoded, curve.data(), curve.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // NavAgentSelector and movie scene identifiers.
    fmt = format(UASSET_NATIVE_STRUCT_NAV_AGENT_SELECTOR, 0U, swapped);
    std::vector<uint8_t> nav;
    append_u32(nav, 0x12345678U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, nav.data(), nav.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.default_bits == 0x12345678U);
    uasset_native_struct_release(decoded);

    fmt = format(UASSET_NATIVE_STRUCT_MOVIE_SCENE_SEGMENT_IDENTIFIER, 0U, swapped);
    std::vector<uint8_t> segment;
    append_i32(segment, -9, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, segment.data(), segment.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.int_values[0] == -9);
    uasset_native_struct_release(decoded);

    fmt = format(UASSET_NATIVE_STRUCT_MOVIE_SCENE_SEQUENCE_ID, 0U, swapped);
    std::vector<uint8_t> sequence;
    append_u32(sequence, 0xDEADBEEFU, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, sequence.data(), sequence.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.default_bits == 0xDEADBEEFU);
    uasset_native_struct_release(decoded);

    // MovieSceneNumericVariant both branches.
    fmt = format(UASSET_NATIVE_STRUCT_MOVIE_SCENE_NUMERIC_VARIANT, 0U, swapped);
    std::vector<uint8_t> variant;
    append_u8(variant, 0U);
    append_i32(variant, -12, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, variant.data(), variant.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.byte_values[0] == 0U && value.object_ref == -12);
    uasset_native_struct_release(decoded);
    std::vector<uint8_t> numeric;
    append_u8(numeric, 3U);
    numeric.insert(numeric.end(), {1U, 2U, 3U, 4U, 5U, 6U});
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, numeric.data(), numeric.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.byte_values[0] == 3U && value.payload_size == 6U && value.byte_values[6] == 6U);
    uasset_native_struct_release(decoded);

    // DataflowImage.
    fmt = format(UASSET_NATIVE_STRUCT_DATAFLOW_IMAGE, 0U, swapped);
    std::vector<uint8_t> image;
    append_i32(image, 2, swapped);
    append_i32(image, 3, swapped);
    append_i32(image, 1, swapped);
    image.insert(image.end(), {4U, 1U});
    append_i32(image, 2, swapped);
    image.insert(image.end(), {0x10U, 0x20U});
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, image.data(), image.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.int_values[0] == 2 && value.int_values[2] == 1 && value.payload_size == 2U);
    uasset_native_struct_release(decoded);
}

void material_inputs_and_font(bool swapped) {
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_VECTOR2_MATERIAL_INPUT, 0U, swapped);
    std::vector<uint8_t> wire;
    append_i32(wire, -1, swapped); // expression
    append_i32(wire, 2, swapped);  // output
    append_name(wire, 3, 1, swapped);
    for (int32_t mask : {1, 2, 3, 4, 5}) {
        append_i32(wire, mask, swapped);
    }
    append_u32(wire, 1U, swapped); // use constant
    append_u32(wire, 0x3F800000U, swapped);
    append_u32(wire, 0x40000000U, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.object_ref == -1 && value.int_values[0] == 2 && value.name_value.index == 3);
    CHECK(value.int_values[5] == 5 && value.byte_values[0] == 1U);
    CHECK(value.float_bits[0] == 0x3F800000U && value.float_bits[1] == 0x40000000U);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // FColorMaterialInput modern linear color vs legacy packed FColor word.
    for (const bool legacy : {false, true}) {
        fmt =
            format(UASSET_NATIVE_STRUCT_COLOR_MATERIAL_INPUT, legacy ? GLegacyColor : 0U, swapped);
        std::vector<uint8_t> color;
        append_i32(color, 0, swapped);
        append_i32(color, 0, swapped);
        append_name(color, 0, 0, swapped);
        for (int32_t i = 0; i < 5; ++i) {
            append_i32(color, 0, swapped);
        }
        append_u32(color, 1U, swapped);
        if (legacy) {
            append_u32(color, 0xFF00FF00U, swapped);
        } else {
            for (uint32_t lane : {0U, 0x3F800000U, 0U, 0x3F800000U}) {
                append_u32(color, lane, swapped);
            }
        }
        decoded = nullptr;
        CHECK(uasset_native_struct_decode(&fmt, color.data(), color.size(), &decoded, nullptr) ==
              UASSET_OK);
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        if (legacy) {
            CHECK(value.default_bits == 0xFF00FF00U && (value.flags & 1U) != 0U);
        } else {
            CHECK(value.float_bits[1] == 0x3F800000U && value.float_bits[3] == 0x3F800000U);
        }
        encoded = nullptr;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == color.size() &&
              std::memcmp(encoded, color.data(), color.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // ExpressionInput has no constant tail.
    fmt = format(UASSET_NATIVE_STRUCT_EXPRESSION_INPUT, 0U, swapped);
    std::vector<uint8_t> expression;
    append_i32(expression, -2, swapped);
    append_i32(expression, 1, swapped);
    append_name(expression, 5, 0, swapped);
    for (int32_t i = 0; i < 5; ++i) {
        append_i32(expression, i, swapped);
    }
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, expression.data(), expression.size(), &decoded,
                                      nullptr) == UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.object_ref == -2 && value.name_value.index == 5);
    uasset_native_struct_release(decoded);

    // FontData: cooked object branch and cooked filename branch.
    fmt = format(UASSET_NATIVE_STRUCT_FONT_DATA, 0U, swapped);
    std::vector<uint8_t> face;
    append_u32(face, 1U, swapped);
    append_i32(face, -4, swapped);
    face.insert(face.end(), {2U, 3U});
    append_i32(face, 7, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, face.data(), face.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.cooked == 1U && value.object_ref == -4 && value.byte_values[1] == 2U &&
          value.byte_values[2] == 3U && value.int_values[0] == 7);
    encoded = nullptr;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == face.size() && std::memcmp(encoded, face.data(), face.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    std::vector<uint8_t> filename;
    append_u32(filename, 1U, swapped);
    append_i32(filename, 0, swapped);
    append_fstring(filename, "font.ttf", swapped);
    filename.insert(filename.end(), {1U, 0U});
    append_i32(filename, 2, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, filename.data(), filename.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.cooked == 1U && value.object_ref == 0 && value.text_wire_size > 0U);
    encoded = nullptr;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == filename.size() &&
          std::memcmp(encoded, filename.data(), filename.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    // Uncooked: only flag and SubFaceIndex.
    std::vector<uint8_t> uncooked;
    append_u32(uncooked, 0U, swapped);
    append_i32(uncooked, 5, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, uncooked.data(), uncooked.size(), &decoded, nullptr) ==
          UASSET_OK);
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    CHECK(value.cooked == 0U && value.int_values[0] == 5);
    uasset_native_struct_release(decoded);
}

void property_value_dispatch() {
    const std::vector<uint8_t> value_bytes = {
        0x00U, 0x00U, 0x00U, 0x00U, // bCooked = false
        0x2AU, 0x00U, 0x00U, 0x00U, // Default = 42
        0x00U, 0x00U, 0x00U, 0x00U, // map count 0
    };
    static const char* const extra_names[] = {"StructProperty", "FPerPlatformInt", "Prop"};
    std::vector<uint8_t> stream(256U, 0U);
    const pv_type_node nodes[] = {{6U, 1U}, {7U, 1U}, {PV_CORE, 0U}};
    size_t pos =
        pv_tag(stream.data(), 0U, 8U, nodes, 3U, 0x08U, value_bytes.data(), value_bytes.size());
    pos = pv_terminator(stream.data(), pos);
    pv_package fixture = pv_make_package(extra_names, 3U, stream.data(), pos, pos);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_property_value* decoded = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.package, &fixture.range, 0U, &decoded,
                                               nullptr) == UASSET_OK);
    CHECK(decoded != nullptr);
    if (decoded != nullptr) {
        CHECK(uasset_property_value_node_count(decoded) == 4U);
        uasset_value_node_info root{};
        root.struct_size = static_cast<uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(decoded, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_STRUCT &&
              (root.flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) != 0U);
        CHECK(root.child_count == 3U);
        uasset_property_value_release(decoded);
    }
    uasset_package_release(fixture.package);
    std::free(fixture.payload);
}

void material_input_tail_and_gates(bool swapped) {
    struct TailCase {
        uint32_t kind;
        std::size_t words;
        bool legacy_color;
    };
    const TailCase cases[] = {
        {UASSET_NATIVE_STRUCT_COLOR_MATERIAL_INPUT, 4U, false},
        {UASSET_NATIVE_STRUCT_COLOR_MATERIAL_INPUT, 1U, true},
        {UASSET_NATIVE_STRUCT_SCALAR_MATERIAL_INPUT, 1U, false},
        {UASSET_NATIVE_STRUCT_SHADING_MODEL_MATERIAL_INPUT, 1U, false},
        {UASSET_NATIVE_STRUCT_SUBSTRATE_MATERIAL_INPUT, 1U, false},
        {UASSET_NATIVE_STRUCT_VECTOR_MATERIAL_INPUT, 3U, false},
        {UASSET_NATIVE_STRUCT_VECTOR2_MATERIAL_INPUT, 2U, false},
    };
    for (const TailCase& item : cases) {
        uasset_native_struct_format fmt =
            format(item.kind, item.legacy_color ? GLegacyColor : 0U, swapped);
        std::vector<uint8_t> wire;
        append_i32(wire, -1, swapped);
        append_i32(wire, 2, swapped);
        append_name(wire, 3, 1, swapped);
        for (int32_t mask : {1, 2, 3, 4, 5}) {
            append_i32(wire, mask, swapped);
        }
        append_u32(wire, 0U, swapped); // UseConstant false; constants still present
        for (std::size_t index = 0; index < item.words; ++index) {
            append_u32(wire, 0x3F800000U + static_cast<uint32_t>(index), swapped);
        }
        uasset_native_struct* decoded = nullptr;
        CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
              UASSET_OK);
        if (decoded != nullptr) {
            uasset_native_struct_value value{};
            CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
            CHECK(value.byte_values[0] == 0U);
            const bool is_float =
                (item.kind == UASSET_NATIVE_STRUCT_COLOR_MATERIAL_INPUT && !item.legacy_color) ||
                item.kind == UASSET_NATIVE_STRUCT_SCALAR_MATERIAL_INPUT ||
                item.kind == UASSET_NATIVE_STRUCT_VECTOR_MATERIAL_INPUT ||
                item.kind == UASSET_NATIVE_STRUCT_VECTOR2_MATERIAL_INPUT;
            if (is_float) {
                for (std::size_t index = 0; index < item.words; ++index) {
                    CHECK(value.float_bits[index] == 0x3F800000U + static_cast<uint32_t>(index));
                }
            } else {
                CHECK(value.default_bits == 0x3F800000U);
            }
            uint8_t* encoded = nullptr;
            size_t encoded_size = 0U;
            CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
                  UASSET_OK);
            CHECK(encoded_size == wire.size() &&
                  std::memcmp(encoded, wire.data(), wire.size()) == 0);
            uasset_buffer_release(encoded);
            uasset_native_struct_release(decoded);
        }
        std::vector<uint8_t> truncated(wire.begin(), wire.end() - 1U);
        decoded = nullptr;
        CHECK(uasset_native_struct_decode(&fmt, truncated.data(), truncated.size(), &decoded,
                                          nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    }

    // Framework < PinsStoreFName: legacy FString InputName wire preservation.
    uasset_native_struct_format legacy_fmt =
        format(UASSET_NATIVE_STRUCT_EXPRESSION_INPUT, 0U, swapped);
    std::vector<uint8_t> legacy_wire;
    append_i32(legacy_wire, -1, swapped);
    append_i32(legacy_wire, 2, swapped);
    append_fstring(legacy_wire, "InputName", swapped);
    for (int32_t mask : {1, 2, 3, 4, 5}) {
        append_i32(legacy_wire, mask, swapped);
    }
    uasset_native_struct_options legacy_options{};
    legacy_options.struct_size = static_cast<uint32_t>(sizeof(legacy_options));
    legacy_options.property_bag_version = -1;
    legacy_options.flags = UASSET_NATIVE_STRUCT_OPTION_LEGACY_INPUT_NAME_FSTRING;
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&legacy_fmt, &legacy_options, legacy_wire.data(),
                                                   legacy_wire.size(), &decoded,
                                                   nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK((value.flags & 2U) != 0U && value.payload_size == 14U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&legacy_fmt, &legacy_options, &value,
                                                       &encoded, &encoded_size,
                                                       nullptr) == UASSET_OK);
        CHECK(encoded_size == legacy_wire.size() &&
              std::memcmp(encoded, legacy_wire.data(), legacy_wire.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Legacy FString path also works when selected via format flag.
    legacy_fmt.flags = UASSET_NATIVE_STRUCT_FLAG_LEGACY_INPUT_NAME_FSTRING;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&legacy_fmt, legacy_wire.data(), legacy_wire.size(), &decoded,
                                      nullptr) == UASSET_OK);
    uasset_native_struct_release(decoded);

    // Core gate below MaterialInputNativeSerialize must not decode/encode native bytes.
    uasset_native_struct_format gated_fmt =
        format(UASSET_NATIVE_STRUCT_SCALAR_MATERIAL_INPUT, 0U, swapped);
    std::vector<uint8_t> gated_wire;
    append_i32(gated_wire, 0, swapped);
    append_i32(gated_wire, 0, swapped);
    append_name(gated_wire, 0, 0, swapped);
    for (int32_t i = 0; i < 5; ++i) {
        append_i32(gated_wire, 0, swapped);
    }
    append_u32(gated_wire, 0U, swapped);
    append_u32(gated_wire, 0x3F800000U, swapped);
    uasset_native_struct_options off_options{};
    off_options.struct_size = static_cast<uint32_t>(sizeof(off_options));
    off_options.property_bag_version = -1;
    off_options.flags = UASSET_NATIVE_STRUCT_OPTION_MATERIAL_INPUT_CORE_GATE_OFF;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&gated_fmt, &off_options, gated_wire.data(),
                                                   gated_wire.size(), &decoded,
                                                   nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    uasset_native_struct_format off_fmt =
        format(UASSET_NATIVE_STRUCT_SCALAR_MATERIAL_INPUT,
               UASSET_NATIVE_STRUCT_FLAG_MATERIAL_INPUT_CORE_GATE_OFF, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&off_fmt, gated_wire.data(), gated_wire.size(), &decoded,
                                      nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    uasset_native_struct* ok_handle = nullptr;
    CHECK(uasset_native_struct_decode(&gated_fmt, gated_wire.data(), gated_wire.size(), &ok_handle,
                                      nullptr) == UASSET_OK);
    if (ok_handle != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(ok_handle, &value, nullptr) == UASSET_OK);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&gated_fmt, &off_options, &value, &encoded,
                                                       &encoded_size, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        uasset_native_struct_release(ok_handle);
    }
}

void field_path_gate_and_mutation(bool swapped) {
    // Load-side OR is represented by explicit mutually exclusive selectors.
    uasset_native_struct_format owner_fmt = format(
        UASSET_NATIVE_STRUCT_FIELD_PATH, UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER, swapped);
    uasset_native_struct_format historical_fmt =
        format(UASSET_NATIVE_STRUCT_FIELD_PATH,
               UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS, swapped);
    uasset_native_struct_format both_fmt =
        format(UASSET_NATIVE_STRUCT_FIELD_PATH,
               UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER |
                   UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS,
               swapped);
    std::vector<uint8_t> owned;
    append_i32(owned, 2, swapped);
    append_name(owned, 4, 0, swapped);
    append_name(owned, 5, 3, swapped);
    append_i32(owned, -9, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&both_fmt, owned.data(), owned.size(), &decoded, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_native_struct_decode(&owner_fmt, owned.data(), owned.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 2U && value.int_values[0] == -9 && value.flags == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&owner_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == owned.size() &&
              std::memcmp(encoded, owned.data(), owned.size()) == 0);
        uasset_buffer_release(encoded);
        // Mutation: owner index changes without altering the path segments.
        value.int_values[0] = 7;
        CHECK(uasset_native_struct_encode(&owner_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == owned.size());
        if (encoded_size == owned.size()) {
            std::vector<uint8_t> expected;
            append_i32(expected, 2, swapped);
            append_name(expected, 4, 0, swapped);
            append_name(expected, 5, 3, swapped);
            append_i32(expected, 7, swapped);
            CHECK(std::memcmp(encoded, expected.data(), expected.size()) == 0);
        }
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // A null owner resolves to empty Path on load and emits empty Path + null owner on save.
    std::vector<uint8_t> path_only(owned.begin(), owned.end() - 4U);
    path_only.insert(path_only.end(), {0U, 0U, 0U, 0U});
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&owner_fmt, path_only.data(), path_only.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 0U && value.int_values[0] == 0 && value.flags == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&owner_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == 8U);
        if (encoded_size == 8U) {
            std::vector<uint8_t> canonical;
            append_i32(canonical, 0, swapped);
            append_i32(canonical, 0, swapped);
            CHECK(std::memcmp(encoded, canonical.data(), 8U) == 0);
        }
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Historical ownerless path-only form; both format flag and option select it.
    std::vector<uint8_t> historical(path_only.begin(), path_only.end() - 4U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&historical_fmt, historical.data(), historical.size(),
                                      &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 2U && value.entries[1].name_key.number == 3 &&
              value.flags == 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&historical_fmt, &value, &encoded, &encoded_size,
                                          nullptr) == UASSET_OK);
        CHECK(encoded_size == historical.size() &&
              std::memcmp(encoded, historical.data(), historical.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    uasset_native_struct_options hist_options{};
    hist_options.struct_size = static_cast<uint32_t>(sizeof(hist_options));
    hist_options.property_bag_version = -1;
    hist_options.flags = UASSET_NATIVE_STRUCT_OPTION_FIELD_PATH_HISTORICAL_OWNERLESS;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&historical_fmt, &hist_options,
                                                   historical.data(), historical.size(), &decoded,
                                                   nullptr) == UASSET_OK);
    uasset_native_struct_release(decoded);
    // Owner-present format flag plus ownerless option is rejected.
    CHECK(uasset_native_struct_decode_with_options(&owner_fmt, &hist_options, owned.data(),
                                                   owned.size(), &decoded,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void instanced_struct_legacy_forms(bool swapped) {
    uasset_native_struct_format legacy_fmt =
        format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT,
               UASSET_NATIVE_STRUCT_FLAG_LEGACY_INSTANCED_STRUCT, swapped);
    uasset_native_struct_options legacy_options{};
    legacy_options.struct_size = static_cast<uint32_t>(sizeof(legacy_options));
    legacy_options.property_bag_version = -1;
    legacy_options.flags = UASSET_NATIVE_STRUCT_OPTION_LEGACY_INSTANCED_STRUCT;
    // Magic + uint8 version + int32 ScriptStruct ref + int32 SerialSize + payload.
    std::vector<uint8_t> magic;
    append_u32(magic, 0xABABABABU, swapped);
    append_u8(magic, 3U);
    append_i32(magic, -2, swapped);
    append_i32(magic, 2, swapped);
    magic.insert(magic.end(), {0x11U, 0x22U});
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&legacy_fmt, &legacy_options, magic.data(),
                                                   magic.size(), &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.legacy_header == 1U && value.legacy_version == 3U && value.object_ref == -2);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&legacy_fmt, &legacy_options, &value,
                                                       &encoded, &encoded_size,
                                                       nullptr) == UASSET_OK);
        CHECK(encoded_size == magic.size() &&
              std::memcmp(encoded, magic.data(), magic.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Non-magic first word rewinds; uint8 version precedes normal framing.
    std::vector<uint8_t> version_only;
    append_u8(version_only, 1U);
    append_i32(version_only, -5, swapped);
    append_i32(version_only, 1, swapped);
    append_u8(version_only, 0x9AU);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&legacy_fmt, &legacy_options,
                                                   version_only.data(), version_only.size(),
                                                   &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.legacy_header == 0U && value.legacy_version == 1U && value.object_ref == -5 &&
              (value.flags & 1U) != 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&legacy_fmt, &legacy_options, &value,
                                                       &encoded, &encoded_size,
                                                       nullptr) == UASSET_OK);
        CHECK(encoded_size == version_only.size() &&
              std::memcmp(encoded, version_only.data(), version_only.size()) == 0);
        uasset_buffer_release(encoded);
        // Mutation: version byte changes without changing framing.
        value.legacy_version = 4U;
        CHECK(uasset_native_struct_encode_with_options(&legacy_fmt, &legacy_options, &value,
                                                       &encoded, &encoded_size,
                                                       nullptr) == UASSET_OK);
        CHECK(encoded_size == version_only.size() && encoded[0] == 4U);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Truncated legacy forms fail closed, including 4-byte first word with no version.
    for (size_t count : {size_t{0}, size_t{4}, magic.size() - 1U, version_only.size() - 1U}) {
        decoded = nullptr;
        CHECK(uasset_native_struct_decode_with_options(&legacy_fmt, &legacy_options, magic.data(),
                                                       count, &decoded,
                                                       nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    }
    uasset_native_struct_format current_fmt =
        format(UASSET_NATIVE_STRUCT_INSTANCED_STRUCT, 0U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&current_fmt, version_only.data(), version_only.size(),
                                      &decoded, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
}

void font_data_gate(bool swapped) {
    uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_FONT_DATA, 0U, swapped);
    std::vector<uint8_t> face;
    append_u32(face, 1U, swapped);
    append_i32(face, -4, swapped);
    face.insert(face.end(), {2U, 3U});
    append_i32(face, 7, swapped);
    uasset_native_struct_options off_options{};
    off_options.struct_size = static_cast<uint32_t>(sizeof(off_options));
    off_options.property_bag_version = -1;
    off_options.flags = UASSET_NATIVE_STRUCT_OPTION_FONT_DATA_GATE_OFF;
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &off_options, face.data(), face.size(),
                                                   &decoded,
                                                   nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    uasset_native_struct_format off_fmt = format(
        UASSET_NATIVE_STRUCT_FONT_DATA, UASSET_NATIVE_STRUCT_FLAG_FONT_DATA_GATE_OFF, swapped);
    CHECK(uasset_native_struct_decode(&off_fmt, face.data(), face.size(), &decoded, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(uasset_native_struct_decode(&fmt, face.data(), face.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&fmt, &off_options, &value, &encoded,
                                                       &encoded_size, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(uasset_native_struct_encode(&off_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        uasset_native_struct_release(decoded);
    }
}

void per_platform_frame_rate(bool swapped) {
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_PER_PLATFORM_FRAME_RATE, 0U, swapped);
    // Cooked: flag + FFrameRate(Numerator, Denominator), no map.
    std::vector<uint8_t> cooked;
    append_u32(cooked, 1U, swapped);
    append_u32(cooked, 24000U, swapped);
    append_u32(cooked, 1001U, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, cooked.data(), cooked.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.cooked == 1U &&
              value.default_bits == (24000ULL | (static_cast<uint64_t>(1001U) << 32U)));
        CHECK(value.entry_count == 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == cooked.size() &&
              std::memcmp(encoded, cooked.data(), cooked.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Uncooked: mixed-name TMap<FName, FFrameRate>.
    std::vector<uint8_t> uncooked;
    append_u32(uncooked, 0U, swapped);
    append_u32(uncooked, 30U, swapped);
    append_u32(uncooked, 1U, swapped);
    append_i32(uncooked, 2, swapped);
    append_name(uncooked, 4, 0, swapped);
    append_u32(uncooked, 30000U, swapped);
    append_u32(uncooked, 1001U, swapped);
    append_name(uncooked, 7, 2, swapped);
    append_u32(uncooked, 60U, swapped);
    append_u32(uncooked, 0U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, uncooked.data(), uncooked.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.cooked == 0U && value.entry_count == 2U);
        CHECK(value.entries[0].name_key.index == 4 &&
              value.entries[0].value_bits == (30000ULL | (1001ULL << 32U)));
        CHECK(value.entries[1].name_key.number == 2 &&
              value.entries[1].value_bits == (60ULL | (0ULL << 32U)));
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == uncooked.size());
        if (encoded_size == uncooked.size()) {
            CHECK(std::memcmp(encoded, uncooked.data(), uncooked.size()) == 0);
        }
        uasset_buffer_release(encoded);
        // Mutation: change one map denominator (zero is uncommon, nonzero is explicit).
        uasset_native_struct_entry entries[2] = {value.entries[0], value.entries[1]};
        entries[1].value_bits = 60ULL | (2ULL << 32U);
        value.entries = entries;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == uncooked.size());
        if (encoded_size == uncooked.size()) {
            std::vector<uint8_t> expected;
            append_u32(expected, 0U, swapped);
            append_u32(expected, 30U, swapped);
            append_u32(expected, 1U, swapped);
            append_i32(expected, 2, swapped);
            append_name(expected, 4, 0, swapped);
            append_u32(expected, 30000U, swapped);
            append_u32(expected, 1001U, swapped);
            append_name(expected, 7, 2, swapped);
            append_u32(expected, 60U, swapped);
            append_u32(expected, 2U, swapped);
            CHECK(std::memcmp(encoded, expected.data(), expected.size()) == 0);
        }
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    std::vector<uint8_t> truncated(uncooked.begin(), uncooked.end() - 1U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, truncated.data(), truncated.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
}

void soft_path_forms(bool swapped) {
    uasset_native_struct_selection_info info{};
    CHECK(uasset_native_struct_select("FSoftObjectPath", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_SOFT_OBJECT_PATH &&
          info.form == UASSET_NATIVE_STRUCT_FORM_STRUCTURED_SERIALIZER &&
          info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FSoftClassPath", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_SOFT_CLASS_PATH &&
          info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER && info.has_wire_codec == 1U);

    uasset_native_struct_format modern = format(UASSET_NATIVE_STRUCT_SOFT_OBJECT_PATH, 0U, swapped);
    std::vector<uint8_t> direct;
    append_name(direct, 10, 0, swapped);
    append_name(direct, 11, 1, swapped);
    append_i32(direct, 3, swapped);
    direct.insert(direct.end(), {'S', 'u', 'b'});
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&modern, direct.data(), direct.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 2U && value.entries[0].name_key.index == 10 &&
              value.entries[1].name_key.number == 1 && value.payload_size == 3U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&modern, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == direct.size() &&
              std::memcmp(encoded, direct.data(), direct.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Pre-Utf8SubPaths modern form preserves the raw subpath framing.
    uasset_native_struct_format legacy_sub = modern;
    legacy_sub.flags = UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_LEGACY_SUBPATH;
    std::vector<uint8_t> modern_legacy;
    append_name(modern_legacy, 3, 0, swapped);
    append_name(modern_legacy, 4, 0, swapped);
    append_i32(modern_legacy, -2, swapped); // wide FString: 1 UTF-16 unit + NUL
    append_u32(modern_legacy, 0x4100U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&legacy_sub, modern_legacy.data(), modern_legacy.size(),
                                      &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK((value.flags & 2U) != 0U);
        CHECK(value.payload_size == modern_legacy.size() - 16U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&legacy_sub, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == modern_legacy.size());
        if (encoded_size == modern_legacy.size()) {
            CHECK(std::memcmp(encoded, modern_legacy.data(), modern_legacy.size()) == 0);
        }
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Legacy UE4 >= 514: FName + FString.
    uasset_native_struct_format legacy_fname =
        format(UASSET_NATIVE_STRUCT_SOFT_CLASS_PATH, 0U, swapped);
    legacy_fname.file_version_ue5 = 1006;
    std::vector<uint8_t> fname_wire;
    append_name(fname_wire, 12, 0, swapped);
    append_fstring(fname_wire, "SubObject", swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&legacy_fname, fname_wire.data(), fname_wire.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 1U && value.entries[0].name_key.index == 12 &&
              value.text_wire_size > 0U && (value.flags & 4U) != 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&legacy_fname, &value, &encoded, &encoded_size,
                                          nullptr) == UASSET_OK);
        CHECK(encoded_size == fname_wire.size() &&
              std::memcmp(encoded, fname_wire.data(), fname_wire.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Legacy UE4 < 514: single FString full path.
    uasset_native_struct_format legacy_string = legacy_fname;
    legacy_string.file_version_ue4 = 513;
    std::vector<uint8_t> full_path;
    append_fstring(full_path, "/Game/Folder/Asset.Asset", swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&legacy_string, full_path.data(), full_path.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK((value.flags & 8U) != 0U && value.text_wire_size == full_path.size());
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&legacy_string, &value, &encoded, &encoded_size,
                                          nullptr) == UASSET_OK);
        CHECK(encoded_size == full_path.size() &&
              std::memcmp(encoded, full_path.data(), full_path.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Indexed form: 4-byte soft object path table index.
    uasset_native_struct_format indexed =
        format(UASSET_NATIVE_STRUCT_SOFT_OBJECT_PATH, UASSET_NATIVE_STRUCT_FLAG_SOFT_PATH_INDEXED,
               swapped);
    std::vector<uint8_t> index_wire;
    append_i32(index_wire, 2, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&indexed, index_wire.data(), index_wire.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.int_values[0] == 2 && (value.flags & 1U) != 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&indexed, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == index_wire.size() &&
              std::memcmp(encoded, index_wire.data(), index_wire.size()) == 0);
        uasset_buffer_release(encoded);
        // Mutation: remap index.
        value.int_values[0] = 5;
        CHECK(uasset_native_struct_encode(&indexed, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == 4U);
        if (encoded_size == 4U) {
            std::vector<uint8_t> expected;
            append_i32(expected, 5, swapped);
            CHECK(std::memcmp(encoded, expected.data(), expected.size()) == 0);
        }
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    std::vector<uint8_t> bad_index;
    append_i32(bad_index, -1, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&indexed, bad_index.data(), bad_index.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> truncated(direct.begin(), direct.end() - 1U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&modern, truncated.data(), truncated.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
}

void property_bag_version_forms(bool swapped) {
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG, 0U, swapped);
    uasset_native_struct_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.property_bag_desc_size = 2;
    for (const int32_t version : {0, 1}) {
        options.property_bag_version = version;
        std::vector<uint8_t> wire;
        append_u8(wire, static_cast<uint8_t>(version));
        append_u32(wire, 1U, swapped); // bHasData
        append_i32(wire, 1, swapped);  // one descriptor
        wire.insert(wire.end(), {0xA1U, 0xA2U});
        if (version == 1) {
            append_i32(wire, 2, swapped); // SerialSize
        }
        wire.insert(wire.end(), {0xB1U, 0xB2U});
        uasset_native_struct* decoded = nullptr;
        CHECK(uasset_native_struct_decode_with_options(&fmt, &options, wire.data(), wire.size(),
                                                       &decoded, nullptr) == UASSET_OK);
        if (decoded != nullptr) {
            uasset_native_struct_value value{};
            CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
            CHECK(value.byte_values[1] == static_cast<uint8_t>(version) &&
                  value.entry_count == 1U && value.payload_size == 2U);
            CHECK(value.int_values[0] == (version == 1 ? 2 : 2));
            uint8_t* encoded = nullptr;
            size_t encoded_size = 0U;
            CHECK(uasset_native_struct_encode_with_options(&fmt, &options, &value, &encoded,
                                                           &encoded_size, nullptr) == UASSET_OK);
            CHECK(encoded_size == wire.size() &&
                  std::memcmp(encoded, wire.data(), wire.size()) == 0);
            uasset_buffer_release(encoded);
            // Mutating descriptor bytes preserves the selected version framing.
            uasset_native_struct_entry desc = value.entries[0];
            uint8_t bytes[2] = {0xC1U, 0xC2U};
            desc.payload = bytes;
            desc.payload_size = 2U;
            value.entries = &desc;
            CHECK(uasset_native_struct_encode_with_options(&fmt, &options, &value, &encoded,
                                                           &encoded_size, nullptr) == UASSET_OK);
            CHECK(encoded_size == wire.size());
            if (encoded_size == wire.size()) {
                const bool has_version = version >= 0;
                const size_t desc_offset = (has_version ? 1U : 0U) + 4U + 4U;
                CHECK(std::memcmp(encoded + desc_offset, bytes, sizeof(bytes)) == 0);
            }
            uasset_buffer_release(encoded);
            uasset_native_struct_release(decoded);
        }
    }
    // Decoded EVersion byte must match the selected option; impossible combinations fail.
    std::vector<uint8_t> mismatch;
    append_u8(mismatch, 0U);
    append_u32(mismatch, 0U, swapped);
    options.property_bag_version = 1;
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &options, mismatch.data(), mismatch.size(),
                                                   &decoded,
                                                   nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    // ContainerTypes no-version form rejects a value carrying a leading version byte.
    uasset_native_struct_format current =
        format(UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG, 0U, swapped);
    uasset_native_struct_value value{};
    value.kind = UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG;
    value.byte_values[1] = 1U;
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&current, &value, &encoded, &encoded_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    selection_table();
    for (const bool swapped : {false, true}) {
        instanced_struct_roundtrip(swapped);
        instanced_container_and_gates(swapped);
        per_platform_and_quality(swapped);
        remaining_fixed_and_variable(swapped);
        material_inputs_and_font(swapped);
        material_input_tail_and_gates(swapped);
        field_path_gate_and_mutation(swapped);
        instanced_struct_legacy_forms(swapped);
        font_data_gate(swapped);
        per_platform_frame_rate(swapped);
        soft_path_forms(swapped);
        property_bag_version_forms(swapped);
    }
    property_value_dispatch();
    return GFailures == 0 ? 0 : 1;
}
