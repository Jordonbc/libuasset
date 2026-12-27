// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "%d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_ASSET = 5,
    N_STRUCT_TYPE = 6,
    N_INT_TYPE = 7,
    N_MYSTRUCT = 8,
    N_GAME = 9,
    N_CHILDSTRUCT = 10,
    N_A = 11,
    N_INNER = 12,
    N_TRANSFORM = 13
};

const char* const GNames[] = {"None",           "/Script/CoreUObject",
                              "Package",        "Class",
                              "Object",         "Asset",
                              "StructProperty", "IntProperty",
                              "MyStruct",       "MyGame",
                              "InnerStruct",    "A",
                              "Inner",          "Transform"};

struct TypeNode {
    std::uint32_t name;
    std::uint32_t children;
};

constexpr std::int32_t GModernUe5 = 1012;
constexpr std::int32_t GLegacyUe5 = 1011;
constexpr std::size_t GNameBytes = 8U;
constexpr std::size_t GWordBytes = 4U;
constexpr std::size_t GSizeBytes = 4U;
constexpr std::size_t GFlagsBytes = 1U;
constexpr std::size_t GTypeNodeBytes = GNameBytes + GWordBytes;
constexpr std::size_t GTerminatorBytes = GNameBytes;
constexpr std::size_t GGuidBytes = 16U;
constexpr std::int32_t GArrayIndexZero = 0;
constexpr std::uint8_t GNoExtensions = 0U;
constexpr std::uint8_t GNoPropertyGuid = 0U;
constexpr std::uint8_t GPayloadMarker = 0xE5U;
constexpr std::uint8_t GExtraTrailingByte = 0xAAU;
constexpr std::uint8_t GRootControlMask = 0x00U;
constexpr std::uint32_t GIntOne = 5U;
constexpr std::uint32_t GIntTwo = 7U;
constexpr std::size_t GModernNestedStreamBytes = 37U;
constexpr std::uint64_t GFieldNameLength = 1U;

/** Writes an unsigned 32-bit word in the selected byte order. */
void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t byte = 0U; byte < GWordBytes; ++byte) {
        const std::uint32_t shift =
            8U * (swapped ? static_cast<std::uint32_t>(GWordBytes) - 1U - byte : byte);
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void put_name(Bytes& out, std::uint32_t index, bool swapped, std::uint32_t number = 0U) {
    put_word(out, index, swapped);
    put_word(out, number, swapped);
}

void put_type_nodes(Bytes& out, const std::vector<TypeNode>& nodes, bool swapped) {
    for (const TypeNode& node : nodes) {
        put_name(out, node.name, swapped);
        put_word(out, node.children, swapped);
    }
}

void append_modern_tag(Bytes& out, std::uint32_t property_name, const std::vector<TypeNode>& nodes,
                       std::uint8_t flags, const Bytes& value, bool swapped) {
    put_name(out, property_name, swapped);
    put_type_nodes(out, nodes, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void append_legacy_leaf_tag(Bytes& out, std::uint32_t property_name, std::uint32_t type_name,
                            const Bytes& value, bool swapped) {
    put_name(out, property_name, swapped);
    put_name(out, type_name, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, static_cast<std::uint32_t>(GArrayIndexZero), swapped);
    out.push_back(GNoPropertyGuid);
    out.push_back(GNoExtensions);
    out.insert(out.end(), value.begin(), value.end());
}

void append_legacy_struct_tag(Bytes& out, std::uint32_t property_name, std::uint32_t struct_name,
                              const Bytes& value, bool swapped) {
    put_name(out, property_name, swapped);
    put_name(out, N_STRUCT_TYPE, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, static_cast<std::uint32_t>(GArrayIndexZero), swapped);
    put_name(out, struct_name, swapped);
    for (std::size_t index = 0U; index < GGuidBytes; ++index) {
        out.push_back(0U);
    }
    out.push_back(GNoPropertyGuid);
    out.push_back(GNoExtensions);
    out.insert(out.end(), value.begin(), value.end());
}

void append_terminator(Bytes& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

Bytes int_value(std::uint32_t value, bool swapped) {
    Bytes bytes;
    put_word(bytes, value, swapped);
    return bytes;
}

std::vector<TypeNode> int_type() {
    return {{N_INT_TYPE, 0U}};
}

std::vector<TypeNode> struct_type(std::uint32_t name) {
    return {{N_STRUCT_TYPE, 1U}, {name, 1U}, {N_GAME, 0U}};
}

std::vector<TypeNode> known_tagged_type() {
    return {{N_STRUCT_TYPE, 1U}, {N_TRANSFORM, 1U}, {N_CORE, 0U}};
}

std::size_t modern_tag_prefix_size(std::size_t type_node_count) {
    return GNameBytes + type_node_count * GTypeNodeBytes + GSizeBytes + GFlagsBytes;
}

std::size_t legacy_leaf_tag_prefix_size() {
    return GNameBytes + GNameBytes + GSizeBytes + GWordBytes + 1U + 1U;
}

std::size_t legacy_struct_tag_prefix_size() {
    return GNameBytes + GNameBytes + GSizeBytes + GWordBytes + GNameBytes + GGuidBytes + 1U + 1U;
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    Bytes payload;
    uasset_tagged_stream_range range{};
};

/** Creates a synthetic package wrapping one caller-verified property stream. */
Fixture make_fixture(const Bytes& stream, bool swapped, std::int32_t ue5_version) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::size_t i = 0U; i < sizeof(GNames) / sizeof(GNames[0]); ++i) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[i], &index, nullptr) != UASSET_OK ||
            index != static_cast<std::uint32_t>(i)) {
            return fixture;
        }
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.payload = stream;
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(GPayloadMarker);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &export_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.owner->package.byte_swapped = swapped;
    fixture.owner->package.summary.versions.ue5 = ue5_version;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = export_index;
    fixture.range.class_stream = 0U;
    return fixture;
}

uasset_status decode_property(const Fixture& fixture, uasset_property_value** out) {
    *out = nullptr;
    return uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, out,
                                                nullptr);
}

bool get_node(const uasset_property_value* value, std::uint32_t index,
              uasset_value_node_info& info) {
    std::memset(&info, 0, sizeof(info));
    return uasset_property_value_get_node(value, index, &info, nullptr) == UASSET_OK;
}

bool wire_equals(const uasset_property_value* value, std::uint32_t index, const Bytes& expected) {
    uasset_value_wire_view wire{};
    if (uasset_property_value_get_wire(value, index, &wire, nullptr) != UASSET_OK ||
        wire.size != expected.size()) {
        return false;
    }
    return expected.empty() ||
           (wire.data != nullptr && std::memcmp(wire.data, expected.data(), expected.size()) == 0);
}

/** Verifies a nested stream ends with the exact eight-byte None FName. */
bool ends_with_none(const Bytes& bytes, bool swapped) {
    Bytes none;
    append_terminator(none, swapped);
    return bytes.size() >= none.size() &&
           std::memcmp(bytes.data() + bytes.size() - none.size(), none.data(), none.size()) == 0;
}

/** Checks the TV-08 one-field modern nested stream and exact size accounting. */
void test_modern_nested_struct_stream(bool swapped) {
    Bytes nested_stream;
    const Bytes field_value = int_value(GIntOne, swapped);
    append_modern_tag(nested_stream, N_A, int_type(), 0U, field_value, swapped);
    append_terminator(nested_stream, swapped);
    CHECK(nested_stream.size() == GModernNestedStreamBytes);

    Bytes stream;
    append_modern_tag(stream, N_INNER, struct_type(N_MYSTRUCT), 0U, nested_stream, swapped);
    append_terminator(stream, swapped);

    Fixture fixture = make_fixture(stream, swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(decode_property(fixture, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        CHECK(uasset_property_value_node_count(value) == 2U);
        uasset_value_node_info root{};
        CHECK(get_node(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 1U &&
              root.value_size == GModernNestedStreamBytes && root.value_offset == 0U);
        CHECK(wire_equals(value, 0U, nested_stream));
        CHECK(ends_with_none(nested_stream, swapped));
        uasset_value_node_info field{};
        CHECK(get_node(value, root.first_child, field));
        CHECK(field.kind == UASSET_VALUE_INT32 && field.numeric.value.i32 == GIntOne &&
              field.role == UASSET_VALUE_ROLE_FIELD && field.modern_tag == 1U &&
              field.value_offset == modern_tag_prefix_size(1U) && field.value_size == GWordBytes);
        uasset_string name{};
        CHECK(uasset_property_value_get_property_name(value, root.first_child, &name, nullptr) ==
                  UASSET_OK &&
              name.data != nullptr && name.length == GFieldNameLength && name.data[0] == 'A');
        uasset_string_release(&name);
        uasset_property_value_release(value);
    }
}

/** Checks two-level recursive nested tagged structs and their field offsets. */
void test_recursive_modern_struct_stream(bool swapped) {
    Bytes inner_stream;
    const Bytes inner_value = int_value(GIntTwo, swapped);
    append_modern_tag(inner_stream, N_A, int_type(), 0U, inner_value, swapped);
    append_terminator(inner_stream, swapped);

    Bytes outer_stream;
    const Bytes outer_int = int_value(GIntOne, swapped);
    append_modern_tag(outer_stream, N_A, int_type(), 0U, outer_int, swapped);
    append_modern_tag(outer_stream, N_INNER, struct_type(N_CHILDSTRUCT), 0U, inner_stream, swapped);
    append_terminator(outer_stream, swapped);

    Bytes stream;
    append_modern_tag(stream, N_INNER, struct_type(N_MYSTRUCT), 0U, outer_stream, swapped);
    append_terminator(stream, swapped);
    Fixture fixture = make_fixture(stream, swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(decode_property(fixture, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        return;
    }
    CHECK(uasset_property_value_node_count(value) == 4U);
    uasset_value_node_info root{};
    CHECK(get_node(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U &&
          root.value_size == outer_stream.size());
    CHECK(wire_equals(value, 0U, outer_stream));

    uasset_value_node_info first{};
    CHECK(get_node(value, root.first_child, first));
    const std::size_t first_field_size = modern_tag_prefix_size(1U) + outer_int.size();
    CHECK(first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == GIntOne &&
          first.value_offset == modern_tag_prefix_size(1U) && first.value_size == GWordBytes);

    uasset_value_node_info nested{};
    CHECK(get_node(value, first.next_sibling, nested));
    const std::size_t nested_field_size = modern_tag_prefix_size(3U) + inner_stream.size();
    const std::size_t nested_value_offset = first_field_size + modern_tag_prefix_size(3U);
    CHECK(nested.kind == UASSET_VALUE_STRUCT && nested.role == UASSET_VALUE_ROLE_FIELD &&
          nested.child_count == 1U);
    CHECK(nested.value_offset == nested_value_offset);
    CHECK(nested.value_size == inner_stream.size());
    CHECK(root.value_size == first_field_size + nested_field_size + GTerminatorBytes);
    CHECK(nested.property_name.index == static_cast<std::int32_t>(N_INNER));
    CHECK(wire_equals(value, first.next_sibling, inner_stream));

    uasset_value_node_info deepest{};
    CHECK(get_node(value, nested.first_child, deepest));
    CHECK(deepest.kind == UASSET_VALUE_INT32 && deepest.numeric.value.i32 == GIntTwo &&
          deepest.role == UASSET_VALUE_ROLE_FIELD &&
          deepest.property_name.index == static_cast<std::int32_t>(N_A) &&
          deepest.value_size == GWordBytes);
    uasset_property_value_release(value);
}

/** Checks an empty nested tagged struct represented only by its None terminator. */
void test_empty_modern_struct_stream(bool swapped) {
    Bytes nested_stream;
    append_terminator(nested_stream, swapped);
    CHECK(nested_stream.size() == GTerminatorBytes);

    Bytes stream;
    append_modern_tag(stream, N_INNER, struct_type(N_MYSTRUCT), 0U, nested_stream, swapped);
    append_terminator(stream, swapped);
    Fixture fixture = make_fixture(stream, swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(decode_property(fixture, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(get_node(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 0U &&
              root.value_size == GTerminatorBytes);
        CHECK(wire_equals(value, 0U, nested_stream));
        uasset_property_value_release(value);
    }
}

/** Checks legacy nested tag fields below the UE5 1012 format boundary. */
void test_legacy_nested_struct_stream(bool swapped) {
    Bytes nested_stream;
    const Bytes field_value = int_value(GIntTwo, swapped);
    append_legacy_leaf_tag(nested_stream, N_A, N_INT_TYPE, field_value, swapped);
    append_terminator(nested_stream, swapped);
    CHECK(nested_stream.size() ==
          legacy_leaf_tag_prefix_size() + field_value.size() + GTerminatorBytes);

    Bytes stream;
    append_legacy_struct_tag(stream, N_INNER, N_MYSTRUCT, nested_stream, swapped);
    append_terminator(stream, swapped);

    Fixture fixture = make_fixture(stream, swapped, GLegacyUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(decode_property(fixture, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        return;
    }
    CHECK(uasset_property_value_node_count(value) == 2U);
    uasset_value_node_info root{};
    CHECK(get_node(value, 0U, root));
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 1U &&
          root.value_size == nested_stream.size() &&
          (root.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U && root.modern_tag == 0U);
    CHECK(wire_equals(value, 0U, nested_stream));
    CHECK(legacy_struct_tag_prefix_size() + nested_stream.size() + GTerminatorBytes ==
          stream.size());

    uasset_value_node_info field{};
    CHECK(get_node(value, root.first_child, field));
    CHECK(field.kind == UASSET_VALUE_INT32 && field.numeric.value.i32 == GIntTwo &&
          field.role == UASSET_VALUE_ROLE_FIELD && field.modern_tag == 0U &&
          (field.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U && field.has_array_index == 1U &&
          field.array_index == GArrayIndexZero &&
          field.value_offset == legacy_leaf_tag_prefix_size() && field.value_size == GWordBytes);
    uasset_property_value_release(value);
}

/** Rejects missing terminators, trailing bytes and a prepended class-control byte. */
void test_rejected_nested_stream_framing(bool swapped) {
    Bytes valid_nested;
    const Bytes field_value = int_value(GIntOne, swapped);
    append_modern_tag(valid_nested, N_A, int_type(), 0U, field_value, swapped);
    append_terminator(valid_nested, swapped);

    Bytes minimal_without_terminator;
    append_modern_tag(minimal_without_terminator, N_A, int_type(), 0U, field_value, swapped);

    Bytes with_trailing = valid_nested;
    with_trailing.push_back(GExtraTrailingByte);

    Bytes with_root_control;
    with_root_control.push_back(GRootControlMask);
    with_root_control.insert(with_root_control.end(), valid_nested.begin(), valid_nested.end());

    const Bytes malformed_values[] = {minimal_without_terminator, with_trailing, with_root_control};
    for (const Bytes& malformed_value : malformed_values) {
        Bytes stream;
        append_modern_tag(stream, N_INNER, known_tagged_type(), 0U, malformed_value, swapped);
        append_terminator(stream, swapped);
        Fixture fixture = make_fixture(stream, swapped, GModernUe5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner == nullptr) {
            return;
        }
        uasset_property_value* value = nullptr;
        const uasset_status status = decode_property(fixture, &value);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && value == nullptr);
    }
}

} // namespace

int main() {
    test_modern_nested_struct_stream(false);
    test_modern_nested_struct_stream(true);
    test_recursive_modern_struct_stream(false);
    test_recursive_modern_struct_stream(true);
    test_empty_modern_struct_stream(false);
    test_empty_modern_struct_stream(true);
    test_legacy_nested_struct_stream(false);
    test_legacy_nested_struct_stream(true);
    test_rejected_nested_stream_framing(false);
    test_rejected_nested_stream_framing(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.tagged_struct_stream\n");
        return 0;
    }
    std::fprintf(stderr, "%d tagged struct stream check(s) failed\n", GFailures);
    return 1;
}
