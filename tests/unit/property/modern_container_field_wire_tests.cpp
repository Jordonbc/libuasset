#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <span>

#include "api/common/c_api_internal.h"
#include "property/modern_container_field_wire.h"

namespace {

using libuasset::c_api_detail::ModernContainerChildBudget;
using libuasset::c_api_detail::ModernContainerFieldWire;
using libuasset::c_api_detail::ModernContainerTypeNode;
using libuasset::c_api_detail::prepare_modern_container_field;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using StringOwner = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;

bool add_name(uasset_package& package, const char* text, uasset_name_ref& ref) {
    std::uint32_t index = 0U;
    if (uasset_package_add_name(&package, text, &index, nullptr) != UASSET_OK)
        return false;
    ref = {static_cast<std::int32_t>(index), 0};
    return true;
}

uasset_container_write_node node(std::uint32_t kind, std::uint32_t children = 0U) {
    uasset_container_write_node result{};
    result.kind = kind;
    result.child_count = children;
    return result;
}

bool exact_bytes(const ModernContainerFieldWire& wire, std::span<const std::uint8_t> expected) {
    return wire.size == expected.size() && std::ranges::equal(wire.value(), expected);
}

bool unicode_child(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    // Test-only byte-order choice; production follows the actual package.
    package->package.byte_swapped = swapped;
    std::array<uasset_name_ref, 3U> types{};
    CHECK(add_name(*package, "ArrayProperty", types[0]));
    CHECK(add_name(*package, "OptionalProperty", types[1]));
    CHECK(add_name(*package, "StrProperty", types[2]));
    uasset_name_ref wrong{};
    CHECK(add_name(*package, "BoolProperty", wrong));

    const std::array<uasset_container_write_schema_step, 3U> schema{
        {{UASSET_FIXED_CONTAINER_ARRAY, 0U},
         {UASSET_FIXED_CONTAINER_OPTIONAL, 0U},
         {UASSET_STRING_CONTAINER_FSTRING, 0U}}};
    const std::array<std::uint16_t, 1U> unicode{0x03A9U};
    const uasset_fstring_view input{UASSET_FSTRING_UTF16, unicode.size(), nullptr, unicode.data()};
    uasset_fstring_value* raw = nullptr;
    CHECK(uasset_fstring_create(&input, &raw, nullptr) == UASSET_OK);
    StringOwner text(raw, uasset_fstring_release);
    std::array nodes{node(UASSET_FIXED_CONTAINER_ARRAY, 2U), node(UASSET_FIXED_CONTAINER_OPTIONAL),
                     node(UASSET_FIXED_CONTAINER_OPTIONAL, 1U), node(UASSET_STRING_CONTAINER_FSTRING)};
    nodes.back().value.fstring = text.get();

    const std::array<std::uint8_t, 20U> little{2, 0, 0,    0,    0,    0,    0,    0,    1, 0,
                                               0, 0, 0xFE, 0xFF, 0xFF, 0xFF, 0xA9, 0x03, 0, 0};
    const std::array<std::uint8_t, 20U> big{0, 0, 0,    2,    0,    0,    0,    0,    0, 0,
                                            0, 1, 0xFF, 0xFF, 0xFF, 0xFE, 0x03, 0xA9, 0, 0};
    const std::array<std::uint8_t, 20U>& expected = swapped ? big : little;
    // Three modern FName/arity records (36 bytes) plus a 20-byte payload.
    const ModernContainerChildBudget exact{3U, 4U, 56U};
    ModernContainerFieldWire result;
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, exact, result, nullptr) ==
          UASSET_OK);
    CHECK(exact_bytes(result, expected) && result.type.size() == 3U);
    for (std::size_t i = 0U; i < result.type.size(); ++i) {
        CHECK(result.type[i].name.index == types[i].index && result.type[i].name.number == 0);
        CHECK(result.type[i].inner_count == (i < 2U ? 1 : 0));
    }
    const std::uint8_t* bytes = result.data.get();
    const ModernContainerTypeNode* type_nodes = result.type.data();
    uasset_error error{};
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {3U, 4U, 55U}, result,
                                         &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {3U, 3U, 56U}, result,
                                         nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {2U, 4U, 56U}, result,
                                         nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {3U, 4U, 35U}, result,
                                         nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(prepare_modern_container_field(*package, schema, std::span(types).first(2U), nodes, exact,
                                         result, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    nodes[0].child_count = 0U;
    std::array<uasset_name_ref, 3U> wrong_types = types;
    wrong_types[2] = wrong; // Mismatched leaf still refuses when no leaf data is present.
    CHECK(prepare_modern_container_field(*package, schema, wrong_types, std::span(nodes).first(1U),
                                         exact, result, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    wrong_types = types;
    wrong_types[2].number = 1;
    CHECK(prepare_modern_container_field(*package, schema, wrong_types, std::span(nodes).first(1U),
                                         exact, result, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    wrong_types[2] = {-1, 0};
    CHECK(prepare_modern_container_field(*package, schema, wrong_types, std::span(nodes).first(1U),
                                         exact, result, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    package->package.summary.versions.ue5 = 1011;
    CHECK(prepare_modern_container_field(*package, schema, types, std::span(nodes).first(1U), exact,
                                         result, nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    package.reset();
    text.reset();
    CHECK(result.data.get() == bytes && result.type.data() == type_nodes &&
          exact_bytes(result, expected));
    return true;
}

bool named_leaf(void) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::array<uasset_name_ref, 2U> types{};
    uasset_name_ref existing{};
    CHECK(add_name(*package, "ArrayProperty", types[0]));
    CHECK(add_name(*package, "NameProperty", types[1]));
    CHECK(add_name(*package, "ExistingValue", existing) && existing.index == 3);
    const std::array<uasset_container_write_schema_step, 2U> schema{
        {{UASSET_FIXED_CONTAINER_ARRAY, 0U}, {UASSET_FIXED_CONTAINER_NAME, 0U}}};
    std::array nodes{node(UASSET_FIXED_CONTAINER_ARRAY, 1U), node(UASSET_FIXED_CONTAINER_NAME)};
    nodes.back().value.name = {existing.index, -2};
    const std::array<std::uint8_t, 12U> bytes{1, 0, 0, 0, 3, 0, 0, 0, 0xFE, 0xFF, 0xFF, 0xFF};
    ModernContainerFieldWire result;
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {2U, 2U, 36U}, result,
                                         nullptr) == UASSET_OK);
    CHECK(exact_bytes(result, bytes));
    nodes.back().value.name.index++;
    CHECK(prepare_modern_container_field(*package, schema, types, nodes, {2U, 2U, 36U}, result,
                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(exact_bytes(result, bytes));
    return true;
}

bool public_big_endian_struct_wire() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    package->package.byte_swapped = true;
    std::array<uasset_name_ref, 2U> type_names{};
    uasset_name_ref field_name{};
    CHECK(add_name(*package, "ArrayProperty", type_names[0]) && type_names[0].index == 1);
    CHECK(add_name(*package, "BoolProperty", type_names[1]) && type_names[1].index == 2);
    CHECK(add_name(*package, "Flags", field_name) && field_name.index == 3);
    const std::array<uasset_container_write_schema_step, 2U> schema{
        {{UASSET_FIXED_CONTAINER_ARRAY, 0U}, {UASSET_FIXED_CONTAINER_BOOL, 0U}}};
    std::array nodes{node(UASSET_FIXED_CONTAINER_ARRAY, 2U), node(UASSET_FIXED_CONTAINER_BOOL),
                     node(UASSET_FIXED_CONTAINER_BOOL)};
    nodes[1].value.boolean = 1U;
    const uasset_tagged_struct_container typed{schema.data(), type_names.data(), schema.size(),
                                           nodes.data(), nodes.size()};
    uasset_tagged_struct_field field{};
    field.name = field_name;
    field.type_name = type_names[0];
    field.kind = UASSET_TAGGED_STRUCT_FIELD_CONTAINER;
    field.value.container = &typed;
    const std::array<std::uint8_t, 51U> golden{
        0, 0, 0, 3, 0, 0, 0, 0,             // Property name.
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, // Array FName and its one child.
        0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, // Bool FName, zero child types.
        0, 0, 0, 6, 0,                      // Size counts only the payload; no inline Bool flag.
        0, 0, 0, 2, 1, 0,                   // Two consecutive direct Bool bytes.
        0, 0, 0, 0, 0, 0, 0, 0              // Exactly one None terminator.
    };
    std::uint8_t* raw = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_encode_tagged_struct_value(package.get(), {0, 0}, &field, 1U, &raw, &size,
                                                nullptr) == UASSET_OK);
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> data(raw, uasset_buffer_release);
    CHECK(data != nullptr && size == golden.size() &&
          std::ranges::equal(std::span(data.get(), size), golden));
    return true;
}

} // namespace

int main() {
    return unicode_child(false) && unicode_child(true) && named_leaf() &&
                   public_big_endian_struct_wire()
               ? 0
               : 1;
}
