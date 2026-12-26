#include <array>
#include <iostream>
#include <utility>

#include "package/package.h"
#include "property/property_container_layout.h"

namespace {

/** Makes a synthetic already-resolved schema node for the value-only reader. */
libuasset::TypeNameNode type(std::string name, std::vector<libuasset::TypeNameNode> children = {}) {
    libuasset::TypeNameNode result;
    result.name_text = std::move(name);
    result.inner_count = static_cast<std::int32_t>(children.size());
    result.children = std::move(children);
    return result;
}

/** Verifies swapped FName archive words and a directly adjacent one-byte Bool. */
bool check_fixed_values() {
    libuasset::ValueResult<libuasset::Package> package = libuasset::create_empty_package();
    std::uint32_t name_index = 0U;
    if (!package || !package->add_name("FixtureName", name_index) || name_index != 1U) {
        return false;
    }
    package->byte_swapped = true;
    const libuasset::TypeNameNode schema = type(
        "MapProperty", {type("NameProperty"), type("OptionalProperty", {type("BoolProperty")})});
    const std::array<std::uint8_t, 21> swapped{
        0U,    0U,    0U,    0U,    // No removals.
        0U,    0U,    0U,    1U,    // One pair.
        0U,    0U,    0U,    1U,    // FName index.
        0xFFU, 0xFFU, 0xFFU, 0xF9U, // FName signed number (-7).
        0U,    0U,    0U,    1U,    // Present optional.
        1U,                         // The nested Bool itself is one byte in either byte order.
    };
    const libuasset::ValueResult<libuasset::ContainerLayout> decoded =
        libuasset::read_container_layout(schema, swapped, true, &*package);
    if (!decoded || decoded->nodes.size() != 5U) {
        return false;
    }
    const uasset_fixed_container_node_info& key = decoded->nodes[2];
    const uasset_fixed_container_node_info& boolean = decoded->nodes[4];
    return key.kind == UASSET_FIXED_CONTAINER_NAME && key.role == UASSET_CONTAINER_MAP_KEY &&
           key.flags == 0U && key.value_offset == 8U && key.value_size == 8U &&
           key.leaf.value.name.index == 1 && key.leaf.value.name.number == -7 &&
           boolean.kind == UASSET_FIXED_CONTAINER_BOOL && boolean.role == UASSET_CONTAINER_OPTIONAL_VALUE &&
           boolean.value_offset == 20U && boolean.value_size == 1U &&
           boolean.leaf.value.boolean == 1U;
}

/** Swaps counts and Unicode code units, but never the bare ANSI bytes. */
bool check_swapped_strings() {
    const libuasset::TypeNameNode schema = type("ArrayProperty", {type("StrProperty")});
    const std::array<std::uint8_t, 18> swapped{
        0U,    0U,    0U,    2U,                          // Array count.
        0U,    0U,    0U,    2U,    0xA3U, 0U,            // One ANSI byte.
        0xFFU, 0xFFU, 0xFFU, 0xFEU, 0x03U, 0xA9U, 0U, 0U, // UTF-16 U+03A9.
    };
    const libuasset::ValueResult<libuasset::ContainerLayout> decoded =
        libuasset::read_container_layout(schema, swapped, true, nullptr, true);
    return decoded && decoded->nodes.size() == 3U && decoded->strings.size() == 2U &&
           decoded->string_wire_bytes == 14U &&
           decoded->nodes[1].kind == UASSET_STRING_CONTAINER_FSTRING &&
           decoded->nodes[1].value_offset == 4U && decoded->nodes[1].value_size == 6U &&
           decoded->strings[0].form == UASSET_FSTRING_ANSI && decoded->strings[0].units == 1U &&
           decoded->nodes[2].value_offset == 10U && decoded->nodes[2].value_size == 8U &&
           decoded->strings[1].form == UASSET_FSTRING_UTF16 && decoded->strings[1].units == 1U;
}

} // namespace

int main() {
    const libuasset::TypeNameNode schema =
        type("OptionalProperty", {type("ArrayProperty", {type("Int16Property")})});
    const std::array<std::uint8_t, 12> swapped{
        0U,    0U,    0U,    1U, // Present, big endian.
        0U,    0U,    0U,    2U, // Two elements.
        0x01U, 0x02U, 0xFFU, 0xF8U,
    };
    const libuasset::ValueResult<libuasset::ContainerLayout> decoded =
        libuasset::read_container_layout(schema, swapped, true, nullptr);
    if (!decoded || decoded->nodes.size() != 4U ||
        decoded->nodes[0].kind != UASSET_FIXED_CONTAINER_OPTIONAL ||
        decoded->nodes[0].flags != UASSET_FIXED_CONTAINER_OPTIONAL_PRESENT ||
        decoded->nodes[1].kind != UASSET_FIXED_CONTAINER_ARRAY || decoded->nodes[1].child_count != 2U ||
        decoded->nodes[2].leaf.value.numeric.kind != UASSET_NUMERIC_INT16 ||
        decoded->nodes[2].leaf.value.numeric.value.i16 != 258 ||
        decoded->nodes[3].leaf.value.numeric.kind != UASSET_NUMERIC_INT16 ||
        decoded->nodes[3].leaf.value.numeric.value.i16 != -8) {
        std::cerr << "Byte-swapped optional array count or numeric leaves failed\n";
        return 1;
    }
    if (!check_fixed_values()) {
        std::cerr << "Byte-swapped Name/Bool nested values failed\n";
        return 1;
    }
    if (!check_swapped_strings()) {
        std::cerr << "Byte-swapped nested FString spans failed\n";
        return 1;
    }
    return 0;
}
