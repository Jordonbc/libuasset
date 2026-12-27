// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "property/modern_container_field_wire.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::encode_public_fstring_wire;
using libuasset::container_detail::ContainerValueKind;
using libuasset::container_detail::ModernContainerChildBudget;
using libuasset::container_detail::ModernContainerFieldWire;
using libuasset::container_detail::ModernContainerTypeNode;
using libuasset::container_detail::prepare_modern_container_field;
using libuasset::container_detail::UnaryContainerSchemaStep;
using libuasset::container_detail::UnaryContainerValueNode;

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

bool add_name(uasset_package& package, const char* text, NameRef& ref) {
    uasset_name_ref translated{};
    if (!add_name(package, text, translated))
        return false;
    ref = {translated.index, translated.number};
    return true;
}

UnaryContainerValueNode node(ContainerValueKind kind, std::uint32_t children = 0U) {
    UnaryContainerValueNode result{};
    result.kind = kind;
    result.child_count = children;
    return result;
}

uasset_container_write_node public_node(std::uint32_t kind, std::uint32_t children = 0U) {
    uasset_container_write_node result{};
    result.kind = kind;
    result.child_count = children;
    return result;
}

bool exact_bytes(const ModernContainerFieldWire& wire, std::span<const std::uint8_t> expected) {
    return wire.value().size() == expected.size() && std::ranges::equal(wire.value(), expected);
}

Status prepare_into(const Package& package, std::span<const UnaryContainerSchemaStep> schema,
                    std::span<const NameRef> type_names,
                    std::span<const UnaryContainerValueNode> nodes,
                    ModernContainerChildBudget remaining, ModernContainerFieldWire& out) {
    ValueResult<ModernContainerFieldWire> prepared =
        prepare_modern_container_field(package, schema, type_names, nodes, remaining);
    if (!prepared)
        return std::unexpected(prepared.error());
    out = std::move(*prepared);
    return {};
}

bool unicode_child(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    // Test-only byte-order choice; production follows the actual package.
    package->package.byte_swapped = swapped;
    std::array<NameRef, 3U> types{};
    CHECK(add_name(*package, "ArrayProperty", types[0]));
    CHECK(add_name(*package, "OptionalProperty", types[1]));
    CHECK(add_name(*package, "StrProperty", types[2]));
    NameRef wrong{};
    CHECK(add_name(*package, "BoolProperty", wrong));

    const std::array<UnaryContainerSchemaStep, 3U> schema{
        {{ContainerValueKind::array, libuasset::NumericKind::none},
         {ContainerValueKind::optional, libuasset::NumericKind::none},
         {ContainerValueKind::fstring, libuasset::NumericKind::none}}};
    const std::array<std::uint16_t, 1U> unicode{0x03A9U};
    const uasset_fstring_view input{UASSET_FSTRING_UTF16, unicode.size(), nullptr, unicode.data()};
    uasset_fstring_value* raw = nullptr;
    CHECK(uasset_fstring_create(&input, &raw, nullptr) == UASSET_OK);
    StringOwner text(raw, uasset_fstring_release);
    std::array nodes{node(ContainerValueKind::array, 2U), node(ContainerValueKind::optional),
                     node(ContainerValueKind::optional, 1U), node(ContainerValueKind::fstring)};
    const ValueResult<std::vector<std::uint8_t>> encoded_text =
        encode_public_fstring_wire(*text, swapped);
    CHECK(encoded_text.has_value());
    if (!encoded_text)
        return false;
    nodes.back().fstring = *encoded_text;

    const std::array<std::uint8_t, 20U> little{2, 0, 0,    0,    0,    0,    0,    0,    1, 0,
                                               0, 0, 0xFE, 0xFF, 0xFF, 0xFF, 0xA9, 0x03, 0, 0};
    const std::array<std::uint8_t, 20U> big{0, 0, 0,    2,    0,    0,    0,    0,    0, 0,
                                            0, 1, 0xFF, 0xFF, 0xFF, 0xFE, 0x03, 0xA9, 0, 0};
    const std::array<std::uint8_t, 20U>& expected = swapped ? big : little;
    // Three modern FName/arity records (36 bytes) plus a 20-byte payload.
    const ModernContainerChildBudget exact{3U, 4U, 56U};
    ModernContainerFieldWire result;
    CHECK(prepare_into(package->package, schema, types, nodes, exact, result).has_value());
    CHECK(exact_bytes(result, expected) && result.type.size() == 3U);
    for (std::size_t i = 0U; i < result.type.size(); ++i) {
        CHECK(result.type[i].name.index == types[i].index && result.type[i].name.number == 0);
        CHECK(result.type[i].inner_count == (i < 2U ? 1 : 0));
    }
    const std::uint8_t* bytes = result.data.data();
    const ModernContainerTypeNode* type_nodes = result.type.data();
    const Status dwindle =
        prepare_into(package->package, schema, types, nodes, {3U, 4U, 55U}, result);
    CHECK(!dwindle && dwindle.error().category == ErrorCategory::unsupported_operation);
    CHECK(dwindle.error().section == "container-struct-field");
    CHECK(!prepare_into(package->package, schema, types, nodes, {3U, 3U, 56U}, result));
    CHECK(!prepare_into(package->package, schema, types, nodes, {2U, 4U, 56U}, result));
    CHECK(!prepare_into(package->package, schema, types, nodes, {3U, 4U, 35U}, result));
    const Status mismatch =
        prepare_into(package->package, schema, std::span(types).first(2U), nodes, exact, result);
    CHECK(!mismatch && mismatch.error().category == ErrorCategory::invalid_argument);
    nodes[0].child_count = 0U;
    std::array<NameRef, 3U> wrong_types = types;
    wrong_types[2] = wrong; // Mismatched leaf still refuses when no leaf data is present.
    const Status wrong_type = prepare_into(package->package, schema, wrong_types,
                                           std::span(nodes).first(1U), exact, result);
    CHECK(!wrong_type && wrong_type.error().category == ErrorCategory::invalid_argument);
    wrong_types = types;
    wrong_types[2].number = 1;
    CHECK(!prepare_into(package->package, schema, wrong_types, std::span(nodes).first(1U), exact,
                        result));
    wrong_types[2] = {-1, 0};
    CHECK(!prepare_into(package->package, schema, wrong_types, std::span(nodes).first(1U), exact,
                        result));

    package->package.summary.versions.ue5 = 1011;
    const Status gate =
        prepare_into(package->package, schema, types, std::span(nodes).first(1U), exact, result);
    CHECK(!gate && gate.error().category == ErrorCategory::unsupported_version);
    package.reset();
    text.reset();
    CHECK(result.data.data() == bytes && result.type.data() == type_nodes &&
          exact_bytes(result, expected));
    return true;
}

bool named_leaf(void) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::array<NameRef, 2U> types{};
    NameRef existing{};
    CHECK(add_name(*package, "ArrayProperty", types[0]));
    CHECK(add_name(*package, "NameProperty", types[1]));
    CHECK(add_name(*package, "ExistingValue", existing) && existing.index == 3);
    const std::array<UnaryContainerSchemaStep, 2U> schema{
        {{ContainerValueKind::array, libuasset::NumericKind::none},
         {ContainerValueKind::name, libuasset::NumericKind::none}}};
    std::array nodes{node(ContainerValueKind::array, 1U), node(ContainerValueKind::name)};
    nodes.back().name = {existing.index, -2};
    const std::array<std::uint8_t, 12U> bytes{1, 0, 0, 0, 3, 0, 0, 0, 0xFE, 0xFF, 0xFF, 0xFF};
    ModernContainerFieldWire result;
    CHECK(prepare_into(package->package, schema, types, nodes, {2U, 2U, 36U}, result).has_value());
    CHECK(exact_bytes(result, bytes));
    nodes.back().name.index++;
    const Status invalid =
        prepare_into(package->package, schema, types, nodes, {2U, 2U, 36U}, result);
    CHECK(!invalid && invalid.error().category == ErrorCategory::invalid_argument);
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
    std::array nodes{public_node(UASSET_FIXED_CONTAINER_ARRAY, 2U),
                     public_node(UASSET_FIXED_CONTAINER_BOOL),
                     public_node(UASSET_FIXED_CONTAINER_BOOL)};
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
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> data(
        raw, uasset_buffer_release);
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
