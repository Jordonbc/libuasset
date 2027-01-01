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
constexpr int32_t GUE5_PRE_LWC = 1003;

uasset_native_struct_format format(uint32_t kind, bool swapped = false, int32_t ue5 = GUE5) {
    uasset_native_struct_format result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.kind = kind;
    result.file_version_ue4 = GUE4;
    result.file_version_ue5 = ue5;
    result.swapped = swapped ? 1U : 0U;
    return result;
}

void append_u16(std::vector<uint8_t>& out, uint16_t value, bool swapped = false) {
    for (size_t i = 0; i < 2U; ++i) {
        const size_t shift = swapped ? (1U - i) * 8U : i * 8U;
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
    }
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

void append_u64(std::vector<uint8_t>& out, uint64_t value, bool swapped = false) {
    for (size_t i = 0; i < 8U; ++i) {
        const size_t shift = swapped ? (7U - i) * 8U : i * 8U;
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_name(std::vector<uint8_t>& out, int32_t index, int32_t number, bool swapped = false) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_fstring(std::vector<uint8_t>& out, const char* text, bool swapped = false) {
    const size_t length = std::strlen(text);
    append_i32(out, static_cast<int32_t>(length + 1U), swapped);
    for (size_t i = 0; i < length; ++i) {
        out.push_back(static_cast<uint8_t>(text[i]));
    }
    out.push_back(0U);
}

void roundtrip_exact(const uasset_native_struct_format& fmt, const std::vector<uint8_t>& wire,
                     const uasset_native_struct_value* expected_fields = nullptr) {
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded == nullptr) {
        return;
    }
    uasset_native_struct_value value{};
    CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
    if (expected_fields != nullptr) {
        CHECK(value.kind == expected_fields->kind);
    }
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() &&
          (wire.empty() || std::memcmp(encoded, wire.data(), wire.size()) == 0));
    if (encoded != nullptr) {
        uasset_buffer_release(encoded);
    }
    uasset_native_struct_release(decoded);
}

void selection_table() {
    uasset_native_struct_selection_info info{};
    CHECK(uasset_native_struct_select("FPCGDataPtrWrapper", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PCG_DATA_PTR_WRAPPER);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FPCGSourceDataContainer", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PCG_SOURCE_DATA_CONTAINER);
    CHECK(uasset_native_struct_select("FNodeID", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_UAF_NODE_ID && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FDataCacheDuplicatedObjectData", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_DATA_CACHE_DUPLICATED_OBJECT_DATA &&
          info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FOverriddenPropertyNode", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_OVERRIDDEN_PROPERTY_NODE && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FInstancedPropertyBag", &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG && info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FStateTreeTasksCompletionStatus", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_STATE_TREE_TASKS_COMPLETION_STATUS);

    CHECK(uasset_native_struct_select("FPerPlatformERigLogicCalculationType", &info, nullptr) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PER_PLATFORM_INT);
    CHECK(uasset_native_struct_select("FStateTreeReference", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH &&
          info.has_post_serialize == 1U && info.has_wire_codec == 0U);
    CHECK(uasset_native_struct_select("FControlRigOverrideValue", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER && info.has_wire_codec == 0U);
    CHECK(uasset_native_struct_select("FTG_GraphEvaluation", &info, nullptr) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_TAGGED_ONLY);
}

void pcg_and_snapshot(bool swapped) {
    // PCGDataPtrWrapper.
    uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_PCG_DATA_PTR_WRAPPER, swapped);
    std::vector<uint8_t> wrapper;
    append_i32(wrapper, -17, swapped);
    roundtrip_exact(fmt, wrapper);

    // PCGSourceDataContainer: generation, 2 entries with instanced carriers.
    fmt = format(UASSET_NATIVE_STRUCT_PCG_SOURCE_DATA_CONTAINER, swapped);
    std::vector<uint8_t> container;
    append_u32(container, 0xAABBCCDDU, swapped);
    append_i32(container, 2, swapped);
    append_name(container, 7, 1, swapped);
    append_u64(container, 0x1122334455667788ULL, swapped);
    append_i32(container, -3, swapped);
    append_i32(container, 2, swapped);
    container.insert(container.end(), {0xAAU, 0xBBU});
    append_name(container, 8, 0, swapped);
    append_u64(container, 0x99AABBCCDDEEFF00ULL, swapped);
    append_i32(container, 5, swapped);
    append_i32(container, 0, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, container.data(), container.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.default_bits == 0xAABBCCDDU && value.entry_count == 2U);
        CHECK(value.entries[0].name_key.index == 7 && value.entries[0].name_key.number == 1);
        CHECK(value.entries[0].value_bits == 0x1122334455667788ULL);
        CHECK(value.entries[0].int_key == -3 && value.entries[0].serial_size == 2);
        CHECK(value.entries[0].payload_size == 2U);
        CHECK(value.entries[1].int_key == 5 && value.entries[1].payload_size == 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == container.size() &&
              std::memcmp(encoded, container.data(), container.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Negative count and truncated payload rejected.
    std::vector<uint8_t> bad_count;
    append_u32(bad_count, 0U, swapped);
    append_i32(bad_count, -1, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_count.data(), bad_count.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> truncated(container.begin(), container.end() - 1U);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, truncated.data(), truncated.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

    // ActorSnapshotHash.
    fmt = format(UASSET_NATIVE_STRUCT_ACTOR_SNAPSHOT_HASH, swapped);
    std::vector<uint8_t> hash;
    append_u64(hash, 0x400921FB54442D18ULL, swapped);
    append_u64(hash, 0xC00921FB54442D18ULL, swapped);
    append_i32(hash, 1234, swapped);
    append_i32(hash, 4321, swapped);
    append_u32(hash, 0xDEADBEEFU, swapped);
    for (uint8_t i = 0; i < 16U; ++i) {
        hash.push_back(i == 0U ? 0xAAU : i);
    }
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, hash.data(), hash.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.default_bits == 0x400921FB54442D18ULL);
        CHECK(static_cast<uint32_t>(value.int_values[0]) == 0x54442D18U);
        CHECK(static_cast<uint32_t>(value.int_values[1]) == 0xC00921FBU);
        CHECK(value.int_values[2] == 1234 && value.int_values[3] == 4321);
        CHECK(static_cast<uint32_t>(value.int_values[4]) == 0xDEADBEEFU);
        CHECK(value.payload_size == 16U && value.payload[0] == 0xAAU);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == hash.size() && std::memcmp(encoded, hash.data(), hash.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Wrong digest size rejected on encode.
    {
        uasset_native_struct* ok = nullptr;
        CHECK(uasset_native_struct_decode(&fmt, hash.data(), hash.size(), &ok, nullptr) ==
              UASSET_OK);
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(ok, &value, nullptr) == UASSET_OK);
        value.payload_size = 15U;
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_native_struct_release(ok);
    }
}

void toolset_scribble_and_uaf(bool swapped) {
    // ToolsetJsonSchemaProperty: exact FString wire.
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_TOOLSET_JSON_SCHEMA_PROPERTY, swapped);
    std::vector<uint8_t> schema;
    append_fstring(schema, "{\"type\":\"object\"}", swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, schema.data(), schema.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.text_wire_size == schema.size());
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == schema.size() &&
              std::memcmp(encoded, schema.data(), schema.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    std::vector<uint8_t> bad_schema = schema;
    bad_schema.pop_back();
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_schema.data(), bad_schema.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

    // ScribbleNode fixed 48-byte layout.
    fmt = format(UASSET_NATIVE_STRUCT_SCRIBBLE_NODE, swapped);
    std::vector<uint8_t> node;
    append_u32(node, 0x11223344U, swapped);
    append_u32(node, 0x55667788U, swapped);
    append_u32(node, 0x99AABBCCU, swapped);
    append_u32(node, 0xDDEEFF00U, swapped);
    append_name(node, 12, 0, swapped);
    for (uint32_t bits = 0; bits < 6U; ++bits) {
        append_u32(node, 0x3F800000U + bits, swapped);
    }
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, node.data(), node.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(static_cast<uint32_t>(value.int_values[0]) == 0x11223344U);
        CHECK(static_cast<uint32_t>(value.int_values[3]) == 0xDDEEFF00U);
        CHECK(value.name_value.index == 12);
        CHECK(value.float_bits[0] == 0x3F800000U && value.float_bits[3] == 0x3F800003U);
        CHECK(static_cast<uint32_t>(value.int_values[4]) == 0x3F800004U);
        CHECK(static_cast<uint32_t>(value.int_values[5]) == 0x3F800005U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == node.size() && std::memcmp(encoded, node.data(), node.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // UAF fixed-layout helpers.
    fmt = format(UASSET_NATIVE_STRUCT_UAF_NODE_ID, swapped);
    std::vector<uint8_t> node_id;
    append_u16(node_id, 0xABCDU, swapped);
    roundtrip_exact(fmt, node_id);

    fmt = format(UASSET_NATIVE_STRUCT_UAF_LATENT_PROPERTY_METADATA, swapped);
    std::vector<uint8_t> metadata;
    append_name(metadata, 9, 2, swapped);
    append_u16(metadata, 42U, swapped);
    append_u32(metadata, 1U, swapped);
    append_u32(metadata, 0U, swapped);
    append_u32(metadata, 1U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, metadata.data(), metadata.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.name_value.index == 9 && value.name_value.number == 2);
        CHECK(value.int_values[0] == 42 && value.byte_values[0] == 1U &&
              value.byte_values[1] == 0U && value.byte_values[2] == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == metadata.size() &&
              std::memcmp(encoded, metadata.data(), metadata.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    std::vector<uint8_t> bad_metadata = metadata;
    bad_metadata[metadata.size() - 8U] = 2U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_metadata.data(), bad_metadata.size(), &decoded,
                                      nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

    fmt = format(UASSET_NATIVE_STRUCT_UAF_LATENT_PROPERTY_HANDLE, swapped);
    std::vector<uint8_t> handle;
    append_u16(handle, 7U, swapped);
    append_u16(handle, 0xFFFEU, swapped);
    roundtrip_exact(fmt, handle);

    fmt = format(UASSET_NATIVE_STRUCT_UAF_ANIM_NEXT_TRAIT_HANDLE, swapped);
    std::vector<uint8_t> trait;
    append_u32(trait, 0x80123456U, swapped);
    roundtrip_exact(fmt, trait);

    fmt = format(UASSET_NATIVE_STRUCT_NIAGARA_VARIABLE_COMMON_REFERENCE, swapped);
    std::vector<uint8_t> niagara;
    append_name(niagara, 4, 0, swapped);
    append_i32(niagara, -6, swapped);
    roundtrip_exact(fmt, niagara);
}

void dmx_wrappers(bool swapped) {
    // Optional bool unset and set.
    uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_BOOL, swapped);
    std::vector<uint8_t> unset;
    append_u32(unset, 0U, swapped);
    roundtrip_exact(fmt, unset);
    std::vector<uint8_t> set_bool;
    append_u32(set_bool, 1U, swapped);
    append_u32(set_bool, 1U, swapped);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, set_bool.data(), set_bool.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.default_bits == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == set_bool.size() &&
              std::memcmp(encoded, set_bool.data(), set_bool.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    std::vector<uint8_t> bad_bool;
    append_u32(bad_bool, 2U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, bad_bool.data(), bad_bool.size(), &decoded, nullptr) ==
          UASSET_ERROR_MALFORMED_PROPERTY);

    // Optional int32 and float.
    fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_INT32, swapped);
    std::vector<uint8_t> set_int;
    append_u32(set_int, 1U, swapped);
    append_i32(set_int, -123456, swapped);
    roundtrip_exact(fmt, set_int);
    fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_FLOAT, swapped);
    std::vector<uint8_t> set_float;
    append_u32(set_float, 1U, swapped);
    append_u32(set_float, 0x3F800000U, swapped);
    roundtrip_exact(fmt, set_float);

    // Optional Guid.
    fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_GUID, swapped);
    std::vector<uint8_t> set_guid;
    append_u32(set_guid, 1U, swapped);
    append_u32(set_guid, 1U, swapped);
    append_u32(set_guid, 2U, swapped);
    append_u32(set_guid, 3U, swapped);
    append_u32(set_guid, 4U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, set_guid.data(), set_guid.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.int_values[0] == 1 && value.int_values[3] == 4);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == set_guid.size() &&
              std::memcmp(encoded, set_guid.data(), set_guid.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // Optional Vector2D is LWC width gated.
    for (const int32_t ue5 : {GUE5, GUE5_PRE_LWC}) {
        fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_VECTOR2D, swapped, ue5);
        const size_t lanes = ue5 >= 1004 ? 16U : 8U;
        std::vector<uint8_t> set_vector;
        append_u32(set_vector, 1U, swapped);
        for (size_t i = 0; i < lanes; ++i) {
            set_vector.push_back(static_cast<uint8_t>(0x10U + i));
        }
        decoded = nullptr;
        CHECK(uasset_native_struct_decode(&fmt, set_vector.data(), set_vector.size(), &decoded,
                                          nullptr) == UASSET_OK);
        if (decoded != nullptr) {
            uasset_native_struct_value value{};
            CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
            CHECK(value.payload_size == lanes && value.payload[0] == 0x10U);
            uint8_t* encoded = nullptr;
            size_t encoded_size = 0U;
            CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
                  UASSET_OK);
            CHECK(encoded_size == set_vector.size() &&
                  std::memcmp(encoded, set_vector.data(), set_vector.size()) == 0);
            uasset_buffer_release(encoded);
            uasset_native_struct_release(decoded);
        }
    }

    // Optional String.
    fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_STRING, swapped);
    std::vector<uint8_t> set_string;
    append_u32(set_string, 1U, swapped);
    append_fstring(set_string, "gobo.tiff", swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, set_string.data(), set_string.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.text_wire_size > 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == set_string.size() &&
              std::memcmp(encoded, set_string.data(), set_string.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // FDMXMVRFixtureGobo and optional wrapper.
    fmt = format(UASSET_NATIVE_STRUCT_DMX_MVR_FIXTURE_GOBO, swapped);
    std::vector<uint8_t> gobo;
    append_fstring(gobo, "gobo.tiff", swapped);
    append_u32(gobo, 1U, swapped);
    append_u32(gobo, 0x40400000U, swapped);
    roundtrip_exact(fmt, gobo);

    fmt = format(UASSET_NATIVE_STRUCT_DMX_OPTIONAL_MVR_FIXTURE_GOBO, swapped);
    std::vector<uint8_t> optional_unset;
    append_u32(optional_unset, 0U, swapped);
    roundtrip_exact(fmt, optional_unset);
    std::vector<uint8_t> optional_gobo;
    append_u32(optional_gobo, 1U, swapped);
    append_fstring(optional_gobo, "gobo.tiff", swapped);
    append_u32(optional_gobo, 0U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, optional_gobo.data(), optional_gobo.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.byte_values[1] == 0U &&
              value.text_wire_size > 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == optional_gobo.size() &&
              std::memcmp(encoded, optional_gobo.data(), optional_gobo.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
}

void riglogic_alias() {
    // RigLogic structs inherit the FPerPlatformInt bCooked/Default/map layout.
    const uasset_native_struct_format fmt = format(UASSET_NATIVE_STRUCT_PER_PLATFORM_INT, false);
    std::vector<uint8_t> wire;
    append_u32(wire, 0U); // cooked false
    append_i32(wire, 3);  // Default
    append_i32(wire, 1);  // map count
    append_name(wire, 5, 0);
    append_i32(wire, 4);
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, wire.data(), wire.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.cooked == 0U && value.default_bits == 3U && value.entry_count == 1U);
        uasset_native_struct_release(decoded);
    }
}

void property_value_dispatch() {
    const std::vector<uint8_t> value_bytes = {0xED, 0xFF, 0xFF, 0xFF}; // Data ref -19
    static const char* const extra_names[] = {"StructProperty", "FPCGDataPtrWrapper", "Prop"};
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
    if (decoded != nullptr) {
        CHECK(uasset_property_value_node_count(decoded) == 1U);
        uasset_value_node_info root{};
        root.struct_size = static_cast<uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(decoded, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_STRUCT &&
              (root.flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) != 0U);
        CHECK(root.value_size == value_bytes.size());
        uasset_property_value_release(decoded);
    }
    uasset_package_release(fixture.package);
    std::free(fixture.payload);
}

void caller_schema_extensions(bool swapped) {
    // FDataCacheDuplicatedObjectData with caller-supplied Latest.
    uasset_native_struct_format fmt =
        format(UASSET_NATIVE_STRUCT_DATA_CACHE_DUPLICATED_OBJECT_DATA, swapped);
    std::vector<uint8_t> cache;
    cache.push_back(1U); // Version
    append_fstring(cache, "ClassPath", swapped);
    append_fstring(cache, "OuterPath", swapped);
    append_name(cache, 3, 1, swapped);
    append_u32(cache, 0x12345678U, swapped);
    append_i32(cache, 3, swapped);
    cache.insert(cache.end(), {0xAAU, 0xBBU, 0xCCU});
    uasset_native_struct_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.data_cache_latest_version = 1;
    options.property_bag_version = -1;
    uasset_native_struct* decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, cache.data(), cache.size(), &decoded, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(uasset_native_struct_decode_with_options(&fmt, &options, cache.data(), cache.size(),
                                                   &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.name_value.index == 3 &&
              value.name_value.number == 1);
        CHECK(value.default_bits == 0x12345678U);
        CHECK(value.entry_count == 2U);
        CHECK(value.entries[0].payload_size == 14U);
        CHECK(value.entries[1].payload_size == 3U && value.entries[1].payload[0] == 0xAAU);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&fmt, &options, &value, &encoded,
                                                       &encoded_size, nullptr) == UASSET_OK);
        CHECK(encoded_size == cache.size() &&
              std::memcmp(encoded, cache.data(), cache.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Version 2 exceeds caller latest 1.
    std::vector<uint8_t> newer = cache;
    newer[0] = 2U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &options, newer.data(), newer.size(),
                                                   &decoded,
                                                   nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    // Missing option fails closed (default Latest is 0).
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, cache.data(), cache.size(), &decoded, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);

    // FOverriddenPropertyNode recursive layout with caller node-id size.
    fmt = format(UASSET_NATIVE_STRUCT_OVERRIDDEN_PROPERTY_NODE, swapped);
    std::vector<uint8_t> tree;
    // root id [1,2], op 1, children 2
    tree.insert(tree.end(), {1U, 2U, 1U});
    append_i32(tree, 2, swapped);
    // child 1 id [3,4], op 0, children 0
    tree.insert(tree.end(), {3U, 4U, 0U});
    append_i32(tree, 0, swapped);
    // child 2 id [5,6], op 2, children 1
    tree.insert(tree.end(), {5U, 6U, 2U});
    append_i32(tree, 1, swapped);
    // grandchild id [7,8], op 6, children 0
    tree.insert(tree.end(), {7U, 8U, 6U});
    append_i32(tree, 0, swapped);
    uasset_native_struct_options node_options{};
    node_options.struct_size = static_cast<uint32_t>(sizeof(node_options));
    node_options.overridden_node_id_size = 2;
    node_options.property_bag_version = -1;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, tree.data(), tree.size(), &decoded, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_native_struct_decode_with_options(&fmt, &node_options, tree.data(), tree.size(),
                                                   &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 4U);
        CHECK(value.entries[0].int_key == 1 && value.entries[0].value_bits == 2U &&
              value.entries[0].payload_size == 2U && value.entries[0].payload[0] == 1U);
        CHECK(value.entries[1].int_key == 0 && value.entries[1].value_bits == 0U);
        CHECK(value.entries[2].int_key == 2 && value.entries[2].value_bits == 1U);
        CHECK(value.entries[3].int_key == 6 && value.entries[3].value_bits == 0U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&fmt, &node_options, &value, &encoded,
                                                       &encoded_size, nullptr) == UASSET_OK);
        CHECK(encoded_size == tree.size() && std::memcmp(encoded, tree.data(), tree.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Operation 7 is outside 0..6.
    std::vector<uint8_t> bad_op = tree;
    bad_op[2] = 7U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &node_options, bad_op.data(),
                                                   bad_op.size(), &decoded,
                                                   nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

    // FInstancedPropertyBag current form with caller desc size.
    fmt = format(UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG, swapped);
    std::vector<uint8_t> bag;
    append_u32(bag, 1U, swapped); // bHasData
    append_i32(bag, 2, swapped);  // desc count
    for (uint8_t i = 1U; i <= 8U; ++i) {
        bag.push_back(i);
    }
    append_i32(bag, 3, swapped); // SerialSize
    bag.insert(bag.end(), {0xA1U, 0xA2U, 0xA3U});
    uasset_native_struct_options bag_options{};
    bag_options.struct_size = static_cast<uint32_t>(sizeof(bag_options));
    bag_options.property_bag_desc_size = 4;
    bag_options.property_bag_version = -1;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &bag_options, bag.data(), bag.size(),
                                                   &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.entry_count == 2U);
        CHECK(value.int_values[0] == 3 && value.payload_size == 3U && value.payload[0] == 0xA1U);
        CHECK(value.entries[0].payload_size == 4U && value.entries[0].payload[0] == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&fmt, &bag_options, &value, &encoded,
                                                       &encoded_size, nullptr) == UASSET_OK);
        CHECK(encoded_size == bag.size() && std::memcmp(encoded, bag.data(), bag.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Missing descriptor size fails closed when data is present.
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, nullptr, bag.data(), bag.size(), &decoded,
                                                   nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    // hasData false is self-delimiting without descriptor schema.
    std::vector<uint8_t> empty_bag;
    append_u32(empty_bag, 0U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, empty_bag.data(), empty_bag.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 0U && value.entry_count == 0U);
        uasset_native_struct_release(decoded);
    }
    // Inspector form: FName BagStructName followed by raw payload.
    std::vector<uint8_t> inspector;
    append_name(inspector, 6, 0, swapped);
    inspector.insert(inspector.end(), {0xB1U, 0xB2U});
    uasset_native_struct_options inspector_options{};
    inspector_options.struct_size = static_cast<uint32_t>(sizeof(inspector_options));
    inspector_options.property_bag_version = -1;
    inspector_options.property_bag_inspector = 1U;
    decoded = nullptr;
    CHECK(uasset_native_struct_decode_with_options(&fmt, &inspector_options, inspector.data(),
                                                   inspector.size(), &decoded,
                                                   nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[2] == 1U && value.name_value.index == 6 &&
              value.payload_size == 2U && value.payload[0] == 0xB1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode_with_options(&fmt, &inspector_options, &value, &encoded,
                                                       &encoded_size, nullptr) == UASSET_OK);
        CHECK(encoded_size == inspector.size() &&
              std::memcmp(encoded, inspector.data(), inspector.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // FStateTreeTasksCompletionStatus general and inline mask forms.
    fmt = format(UASSET_NATIVE_STRUCT_STATE_TREE_TASKS_COMPLETION_STATUS, swapped);
    std::vector<uint8_t> status;
    status.push_back(2U); // BufferNum
    append_u32(status, 0x11111111U, swapped);
    append_u32(status, 0x22222222U, swapped);
    append_u32(status, 0x33333333U, swapped);
    append_u32(status, 0x44444444U, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, status.data(), status.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 2U && value.entry_count == 4U && value.flags == 0U);
        CHECK(value.entries[3].value_bits == 0x44444444U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == status.size() &&
              std::memcmp(encoded, status.data(), status.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    uasset_native_struct_format inline_fmt = fmt;
    inline_fmt.flags = UASSET_NATIVE_STRUCT_FLAG_STATE_TREE_TASKS_INLINE;
    std::vector<uint8_t> inline_mask;
    inline_mask.push_back(1U);
    append_u32(inline_mask, 0xAAAAAAAAU, swapped);
    append_u32(inline_mask, 0xBBBBBBBBU, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&inline_fmt, inline_mask.data(), inline_mask.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.byte_values[0] == 1U && value.entry_count == 2U && value.flags == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&inline_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == inline_mask.size() &&
              std::memcmp(encoded, inline_mask.data(), inline_mask.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }

    // FFieldPath historical ownerless byte preservation.
    fmt = format(UASSET_NATIVE_STRUCT_FIELD_PATH, swapped);
    fmt.flags = UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_HISTORICAL_OWNERLESS;
    std::vector<uint8_t> path;
    append_i32(path, 2, swapped);
    append_name(path, 4, 0, swapped);
    append_name(path, 5, 1, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, path.data(), path.size(), &decoded, nullptr) ==
          UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 2U && value.entries[1].name_key.index == 5 &&
              value.entries[1].name_key.number == 1);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == path.size() && std::memcmp(encoded, path.data(), path.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Current save form always emits Owner, including nonempty path and empty/null-owner.
    uasset_native_struct_format owner_fmt = format(UASSET_NATIVE_STRUCT_FIELD_PATH, swapped);
    owner_fmt.flags = UASSET_NATIVE_STRUCT_FLAG_FIELD_PATH_OWNER;
    std::vector<uint8_t> owned_path = path;
    append_i32(owned_path, -7, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&owner_fmt, owned_path.data(), owned_path.size(), &decoded,
                                      nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.int_values[0] == -7 && value.flags == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&owner_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == owned_path.size() &&
              std::memcmp(encoded, owned_path.data(), owned_path.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    uasset_native_struct_format current_fmt = format(UASSET_NATIVE_STRUCT_FIELD_PATH, swapped);
    std::vector<uint8_t> empty_current;
    append_i32(empty_current, 0, swapped);
    append_i32(empty_current, 0, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&current_fmt, empty_current.data(), empty_current.size(),
                                      &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        CHECK(value.entry_count == 0U && value.int_values[0] == 0 && value.flags == 1U);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&current_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == empty_current.size() &&
              std::memcmp(encoded, empty_current.data(), empty_current.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Current save with no flag still emits Owner for a nonempty path.
    std::vector<uint8_t> current_nonempty = path;
    append_i32(current_nonempty, -7, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&current_fmt, current_nonempty.data(),
                                      current_nonempty.size(), &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&current_fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == current_nonempty.size() &&
              std::memcmp(encoded, current_nonempty.data(), current_nonempty.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
    // Historical ownerless empty path remains 4 bytes only.
    std::vector<uint8_t> empty_historical;
    append_i32(empty_historical, 0, swapped);
    decoded = nullptr;
    CHECK(uasset_native_struct_decode(&fmt, empty_historical.data(), empty_historical.size(),
                                      &decoded, nullptr) == UASSET_OK);
    if (decoded != nullptr) {
        uasset_native_struct_value value{};
        CHECK(uasset_native_struct_get_value(decoded, &value, nullptr) == UASSET_OK);
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_native_struct_encode(&fmt, &value, &encoded, &encoded_size, nullptr) ==
              UASSET_OK);
        CHECK(encoded_size == empty_historical.size() &&
              std::memcmp(encoded, empty_historical.data(), empty_historical.size()) == 0);
        uasset_buffer_release(encoded);
        uasset_native_struct_release(decoded);
    }
}

} // namespace

int main() {
    selection_table();
    for (const bool swapped : {false, true}) {
        pcg_and_snapshot(swapped);
        toolset_scribble_and_uaf(swapped);
        dmx_wrappers(swapped);
        caller_schema_extensions(swapped);
    }
    riglogic_alias();
    property_value_dispatch();
    return GFailures == 0 ? 0 : 1;
}
