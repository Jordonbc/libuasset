#include <array>
#include <iostream>
#include <utility>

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

} // namespace

int main() {
    const libuasset::TypeNameNode schema =
        type("OptionalProperty", {type("ArrayProperty", {type("Int16Property")})});
    const std::array<std::uint8_t, 12> swapped{
        0U, 0U, 0U, 1U, // Present, big endian.
        0U, 0U, 0U, 2U, // Two elements.
        0x01U, 0x02U, 0xFFU, 0xF8U,
    };
    const libuasset::ValueResult<std::vector<lu_container_node_info>> decoded =
        libuasset::read_numeric_container_layout(schema, swapped, true);
    if (!decoded || decoded->size() != 4U || (*decoded)[0].kind != LU_CONTAINER_OPTIONAL ||
        (*decoded)[0].flags != LU_CONTAINER_OPTIONAL_PRESENT ||
        (*decoded)[1].kind != LU_CONTAINER_ARRAY || (*decoded)[1].child_count != 2U ||
        (*decoded)[2].numeric.kind != LU_NUMERIC_INT16 || (*decoded)[2].numeric.value.i16 != 258 ||
        (*decoded)[3].numeric.kind != LU_NUMERIC_INT16 || (*decoded)[3].numeric.value.i16 != -8) {
        std::cerr << "Byte-swapped optional array count or numeric leaves failed\n";
        return 1;
    }
    return 0;
}
