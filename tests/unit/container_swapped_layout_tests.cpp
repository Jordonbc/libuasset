#include <array>
#include <iostream>
#include <utility>

#include "package.h"
#include "property_container_layout.h"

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
    const libuasset::TypeNameNode schema =
        type("MapProperty", {type("NameProperty"), type("OptionalProperty", {type("BoolProperty")})});
    const std::array<std::uint8_t, 21> swapped{
        0U, 0U, 0U, 0U, // No removals.
        0U, 0U, 0U, 1U, // One pair.
        0U, 0U, 0U, 1U, // FName index.
        0xFFU, 0xFFU, 0xFFU, 0xF9U, // FName signed number (-7).
        0U, 0U, 0U, 1U, // Present optional.
        1U, // The nested Bool itself is one byte in either byte order.
    };
    const libuasset::ValueResult<std::vector<lu_fixed_container_node_info>> decoded =
        libuasset::read_container_layout(schema, swapped, true, &*package);
    if (!decoded || decoded->size() != 5U) {
        return false;
    }
    const lu_fixed_container_node_info& key = (*decoded)[2];
    const lu_fixed_container_node_info& boolean = (*decoded)[4];
    return key.kind == LU_FIXED_CONTAINER_NAME && key.role == LU_CONTAINER_MAP_KEY &&
           key.flags == 0U && key.value_offset == 8U && key.value_size == 8U &&
           key.leaf.value.name.index == 1 && key.leaf.value.name.number == -7 &&
           boolean.kind == LU_FIXED_CONTAINER_BOOL && boolean.role == LU_CONTAINER_OPTIONAL_VALUE &&
           boolean.value_offset == 20U && boolean.value_size == 1U &&
           boolean.leaf.value.boolean == 1U;
}

} // namespace

int main() {
    const libuasset::TypeNameNode schema =
        type("OptionalProperty", {type("ArrayProperty", {type("Int16Property")})});
    const std::array<std::uint8_t, 12> swapped{
        0U, 0U, 0U, 1U, // Present, big endian.
        0U, 0U, 0U, 2U, // Two elements.
        0x01U, 0x02U, 0xFFU, 0xF8U,
    };
    const libuasset::ValueResult<std::vector<lu_fixed_container_node_info>> decoded =
        libuasset::read_container_layout(schema, swapped, true, nullptr);
    if (!decoded || decoded->size() != 4U || (*decoded)[0].kind != LU_FIXED_CONTAINER_OPTIONAL ||
        (*decoded)[0].flags != LU_FIXED_CONTAINER_OPTIONAL_PRESENT ||
        (*decoded)[1].kind != LU_FIXED_CONTAINER_ARRAY || (*decoded)[1].child_count != 2U ||
        (*decoded)[2].leaf.value.numeric.kind != LU_NUMERIC_INT16 || (*decoded)[2].leaf.value.numeric.value.i16 != 258 ||
        (*decoded)[3].leaf.value.numeric.kind != LU_NUMERIC_INT16 || (*decoded)[3].leaf.value.numeric.value.i16 != -8) {
        std::cerr << "Byte-swapped optional array count or numeric leaves failed\n";
        return 1;
    }
    if (!check_fixed_values()) {
        std::cerr << "Byte-swapped Name/Bool nested values failed\n";
        return 1;
    }
    return 0;
}
