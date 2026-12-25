#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "c_api_internal.h"
#include <libuasset/libuasset_world_composition.h>
#include <libuasset/libuasset_world_serialization.h>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

struct BufferOwner {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    ~BufferOwner() {
        lu_buffer_release(data);
    }
};

void append_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text) + 1U);
    append_word(out, length, swapped);
    out.insert(out.end(), text, text + std::strlen(text));
    out.push_back(0U);
}

void append_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
                 bool swapped) {
    append_word(out, index, swapped);
    append_word(out, number, swapped);
}

void append_guid(std::vector<std::uint8_t>& out, std::uint32_t a, std::uint32_t b, std::uint32_t c,
                 std::uint32_t d, bool swapped) {
    append_word(out, a, swapped);
    append_word(out, b, swapped);
    append_word(out, c, swapped);
    append_word(out, d, swapped);
}

void append_modern_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                       std::uint32_t payload_size, std::uint8_t flags, const std::uint8_t* value,
                       std::size_t value_size, bool swapped) {
    append_name(out, name, 0U, swapped);
    append_name(out, type, 0U, swapped);
    append_word(out, 0U, swapped);
    append_word(out, payload_size, swapped);
    out.push_back(flags);
    if (value_size != 0U) {
        out.insert(out.end(), value, value + value_size);
    }
}

void test_world_composition_tiles_writer() {
    for (const bool swapped : {false, true}) {
        lu_fstring_view layer{};
        layer.form = LU_FSTRING_ANSI;
        layer.units = 5U;
        layer.ansi = reinterpret_cast<const std::uint8_t*>("Layer");
        lu_fstring_value* layer_value = nullptr;
        CHECK(lu_fstring_create(&layer, &layer_value, nullptr) == LU_OK);
        layer.units = 6U;
        layer.ansi = reinterpret_cast<const std::uint8_t*>("Parent");
        lu_fstring_value* parent_value = nullptr;
        CHECK(lu_fstring_create(&layer, &parent_value, nullptr) == LU_OK);

        lu_world_tile_lod_info lod{};
        lod.struct_size = sizeof(lod);
        lod.relative_streaming_distance = 21;
        lod.reserved0 = 0.25F;
        lod.reserved1 = -1.5F;
        lod.reserved2 = 22;
        lod.reserved3 = 23;
        const lu_name_ref lod_names[] = {{4, 0}, {5, 1}};
        lu_world_tile_info_data info{};
        info.struct_size = sizeof(info);
        info.position_x = 12;
        info.position_y = -5;
        info.position_z = 3;
        const float bounds[6] = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
        for (std::uint32_t index = 0U; index < 6U; ++index) {
            info.bounds[index] = bounds[index];
        }
        info.layer_reserved0 = 7;
        info.layer_reserved1_x = 8;
        info.layer_reserved1_y = 9;
        info.layer_streaming_distance = 10;
        info.z_order = 11;
        info.layer_distance_streaming_enabled = 1U;
        info.hide_in_tile_view = 1U;
        info.has_3d_position = 1U;
        info.lod_count = 1U;
        lu_world_composition_tile_desc tile{};
        tile.struct_size = sizeof(tile);
        tile.package_name = lu_name_ref{1, 0};
        tile.info = info;
        tile.layer_name = layer_value;
        tile.parent_name = parent_value;
        tile.lods = &lod;
        tile.lod_count = 1U;
        tile.lod_names = lod_names;
        tile.lod_name_count = 2U;
        BufferOwner encoded;
        CHECK(lu_world_composition_tiles_encode(swapped ? 1U : 0U, 3U, &tile, 1U, &encoded.data,
                                                &encoded.size, nullptr) == LU_OK);
        std::vector<std::uint8_t> expected;
        append_word(expected, 1U, swapped);
        append_name(expected, 1U, 0U, swapped);
        append_word(expected, 12U, swapped);
        append_word(expected, static_cast<std::uint32_t>(-5), swapped);
        append_word(expected, 3U, swapped);
        for (const float bound : bounds) {
            std::uint32_t bits = 0U;
            std::memcpy(&bits, &bound, sizeof(bits));
            append_word(expected, bits, swapped);
        }
        append_fstring(expected, "Layer", swapped);
        append_word(expected, 7U, swapped);
        append_word(expected, 8U, swapped);
        append_word(expected, 9U, swapped);
        append_word(expected, 10U, swapped);
        append_word(expected, 1U, swapped);
        append_word(expected, 1U, swapped);
        append_fstring(expected, "Parent", swapped);
        append_word(expected, 1U, swapped);
        append_word(expected, 21U, swapped);
        std::uint32_t bits = 0U;
        std::memcpy(&bits, &lod.reserved0, sizeof(bits));
        append_word(expected, bits, swapped);
        std::memcpy(&bits, &lod.reserved1, sizeof(bits));
        append_word(expected, bits, swapped);
        append_word(expected, 22U, swapped);
        append_word(expected, 23U, swapped);
        append_word(expected, 11U, swapped);
        append_word(expected, 2U, swapped);
        append_name(expected, 4U, 0U, swapped);
        append_name(expected, 5U, 1U, swapped);
        CHECK(encoded.data != nullptr && encoded.size == expected.size() &&
              std::memcmp(encoded.data, expected.data(), expected.size()) == 0);

        lu_world_composition_tiles* decoded = nullptr;
        size_t consumed = 0U;
        CHECK(lu_world_composition_tiles_decode(swapped ? 1U : 0U, encoded.data, encoded.size, 3U,
                                                &decoded, &consumed, nullptr) == LU_OK);
        CHECK(decoded != nullptr && consumed == expected.size() &&
              lu_world_composition_tiles_count(decoded) == 1U);
        lu_world_composition_tiles_release(decoded);

        BufferOwner empty;
        CHECK(lu_world_composition_tiles_encode(swapped ? 1U : 0U, 3U, nullptr, 0U, &empty.data,
                                                &empty.size, nullptr) == LU_OK);
        CHECK(empty.data != nullptr && empty.size == 4U && empty.data[0] == 0U &&
              empty.data[1] == 0U && empty.data[2] == 0U && empty.data[3] == 0U);

        std::uint8_t* untouched = reinterpret_cast<std::uint8_t*>(&GFailures);
        std::size_t untouched_size = 19U;
        CHECK(lu_world_composition_tiles_encode(swapped ? 1U : 0U, 4U, &tile, 1U, &untouched,
                                                &untouched_size,
                                                nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
        CHECK(untouched == reinterpret_cast<std::uint8_t*>(&GFailures) && untouched_size == 19U);
        lu_world_composition_tile_desc bad = tile;
        bad.struct_size = 0U;
        CHECK(lu_world_composition_tiles_encode(swapped ? 1U : 0U, 3U, &bad, 1U, &untouched,
                                                &untouched_size,
                                                nullptr) == LU_ERROR_INVALID_ARGUMENT);
        CHECK(untouched == reinterpret_cast<std::uint8_t*>(&GFailures) && untouched_size == 19U);
        lu_fstring_release(layer_value);
        lu_fstring_release(parent_value);
    }
}

} // namespace

int main() {
    test_world_composition_tiles_writer();
    return GFailures == 0 ? 0 : 1;
}
