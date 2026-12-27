// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/compact_string.h>
#include <libuasset/advanced/property/values.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t kNoneIndex = 0U;
constexpr std::uint32_t kCoreIndex = 1U;
constexpr std::uint32_t kPackageIndex = 2U;
constexpr std::uint32_t kClassIndex = 3U;
constexpr std::uint32_t kObjectIndex = 4U;
constexpr std::uint32_t kAssetIndex = 5U;

const uasset_custom_version_key kFortniteKey = {0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
const uasset_custom_version_key kEditorKey = {0xe4b068edU, 0xf49442e9U, 0xa231da0bU, 0x2e46bb41U};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word) {
    for (std::uint32_t index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(word >> (8U * index)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t word) {
    for (std::uint32_t index = 0; index < 8U; ++index) {
        out.push_back(static_cast<std::uint8_t>(word >> (8U * index)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

void put_double(std::vector<std::uint8_t>& out, double value) {
    std::uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u64(out, bits);
}

void put_float(std::vector<std::uint8_t>& out, float value) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_word(out, bits);
}

void put_compact(std::vector<std::uint8_t>& out, const char* bytes, std::size_t length) {
    put_word(out, static_cast<std::uint32_t>(length));
    for (std::size_t index = 0; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(bytes[index]));
    }
}

void put_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::strlen(text);
    if (length == 0U) {
        put_word(out, 0U);
        return;
    }
    put_word(out, static_cast<std::uint32_t>(length + 1U));
    for (std::size_t index = 0; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

struct TypeNode {
    std::uint32_t name;
    std::uint32_t children;
};

void put_modern_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::vector<TypeNode> nodes,
                    const std::vector<std::uint8_t>& value, std::uint8_t flags = 0U) {
    put_name(out, name);
    for (const TypeNode& node : nodes) {
        put_name(out, node.name);
        put_word(out, node.children);
    }
    put_word(out, static_cast<std::uint32_t>(value.size()));
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                    std::uint32_t size, std::uint32_t extra_kind, std::uint32_t extra_name) {
    put_name(out, name);
    put_name(out, type);
    put_word(out, size);
    put_word(out, 0U);
    if (extra_kind == 1U) {
        put_name(out, extra_name);
    } else if (extra_kind == 2U) {
        put_name(out, extra_name);
        put_word(out, 0x11223344U);
        put_word(out, 0x55667788U);
        put_word(out, 0x99AABBCCU);
        put_word(out, 0xDDEEFF00U);
    }
    out.push_back(0U);
    out.push_back(0U);
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(const std::vector<std::uint8_t>& stream,
                     const std::vector<std::string>& name_pool) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    const char* const fixed[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object",
                                 "Asset"};
    std::uint32_t index = 0U;
    for (const char* name : fixed) {
        if (uasset_package_add_name(fixture.owner.get(), name, &index, nullptr) != UASSET_OK) {
            return fixture;
        }
    }
    for (const std::string& name : name_pool) {
        if (uasset_package_add_name(fixture.owner.get(), name.c_str(), &index, nullptr) !=
            UASSET_OK) {
            return fixture;
        }
    }
    if (uasset_package_declare_custom_version(fixture.owner.get(), kFortniteKey, 273, nullptr) !=
            UASSET_OK ||
        uasset_package_declare_custom_version(fixture.owner.get(), kEditorKey, 64, nullptr) !=
            UASSET_OK) {
        return fixture;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(kCoreIndex);
    import.class_name.index = static_cast<std::int32_t>(kPackageIndex);
    import.object_name.index = static_cast<std::int32_t>(kCoreIndex);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = static_cast<std::int32_t>(kClassIndex);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(kObjectIndex);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    std::vector<std::uint8_t> payload = stream;
    const std::size_t stream_length = payload.size();
    payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(kAssetIndex);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, payload.data(), payload.size(),
                                  &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

bool node_info(const uasset_property_value* value, std::uint32_t index,
               uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_property_value_get_node(value, index, &out, nullptr) == UASSET_OK;
}

bool text_equals(uasset_string& text, const char* expected) {
    const bool equal = text.data != nullptr && text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

std::uint32_t child_ordinal(const uasset_property_value* value,
                            const uasset_value_node_info& parent, std::uint32_t ordinal) {
    std::uint32_t child = parent.first_child;
    while (ordinal != 0U && child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info;
        if (!node_info(value, child, info)) {
            return UASSET_VALUE_NO_INDEX;
        }
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

std::uint32_t named_child(const uasset_property_value* value, const uasset_value_node_info& parent,
                          const char* name) {
    std::uint32_t child = parent.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info;
        if (!node_info(value, child, info)) {
            return UASSET_VALUE_NO_INDEX;
        }
        uasset_string text{};
        if (uasset_property_value_get_property_name(value, child, &text, nullptr) == UASSET_OK &&
            text.data != nullptr && std::strcmp(text.data, name) == 0) {
            uasset_string_release(&text);
            return child;
        }
        uasset_string_release(&text);
        child = info.next_sibling;
    }
    return UASSET_VALUE_NO_INDEX;
}

// Names: 0 None, 1 Core, 2 Package, 3 Class, 4 Object, 5 Asset.
enum NameIndex : std::uint32_t {
    N_STRUCT = 6,
    N_VECTOR,
    N_VECTOR3F,
    N_BOX,
    N_DOUBLE,
    N_FLOAT,
    N_BYTE,
    N_UFLOAT,
    N_UBYTE,
    N_INT,
    N_FIELDPATH,
    N_BOOL,
    N_DELEGATE,
    N_MULTICAST,
    N_TEXT,
    N_STR,
    N_OPTIONAL,
    N_MYSTERY,
    N_MYSTRUCT,
    N_MYGAME,
    N_NAMEVALUE,
    N_FIELD,
    N_VAL,
    N_V0,
    N_V1,
    N_V2,
    N_V3,
    N_V4,
    N_V5,
    N_V6,
    N_V7,
    N_V8,
    N_V9,
    N_V10,
    N_V11,
    N_V12,
    N_V13,
    N_MAP,
    N_UTF8TYPE,
    N_ANSITYPE,
    N_NONE
};

const std::vector<std::string> GNamePool = {"StructProperty",
                                            "Vector",
                                            "Vector3f",
                                            "Box",
                                            "DoubleProperty",
                                            "FloatProperty",
                                            "ByteProperty",
                                            "UInt32Property",
                                            "UInt8Property",
                                            "IntProperty",
                                            "FieldPathProperty",
                                            "BoolProperty",
                                            "DelegateProperty",
                                            "MulticastInlineDelegateProperty",
                                            "TextProperty",
                                            "StrProperty",
                                            "OptionalProperty",
                                            "MysteryProperty",
                                            "MyStruct",
                                            "MyGame",
                                            "NameValue",
                                            "Field",
                                            "Val",
                                            "V0",
                                            "V1",
                                            "V2",
                                            "V3",
                                            "V4",
                                            "V5",
                                            "V6",
                                            "V7",
                                            "V8",
                                            "V9",
                                            "V10",
                                            "V11",
                                            "V12",
                                            "V13",
                                            "MapProperty",
                                            "Utf8StrProperty",
                                            "AnsiStrProperty"};

bool test_tv08_tv11_struct_vectors() {
    std::vector<std::uint8_t> nested;
    put_modern_tag(nested, N_FIELD, {{N_INT, 0U}}, {0x05, 0x00, 0x00, 0x00});
    put_name(nested, kNoneIndex);
    CHECK(nested.size() == 37U);

    std::vector<std::uint8_t> stream;
    put_modern_tag(stream, N_VAL, {{N_STRUCT, 1U}, {N_MYSTRUCT, 1U}, {N_MYGAME, 0U}}, nested);
    std::vector<std::uint8_t> vector_bytes;
    put_double(vector_bytes, 1.0);
    put_double(vector_bytes, 2.0);
    put_double(vector_bytes, 3.0);
    put_modern_tag(stream, N_V0, {{N_STRUCT, 1U}, {N_VECTOR, 1U}, {kCoreIndex, 0U}}, vector_bytes,
                   0x08U);
    std::vector<std::uint8_t> vector3f_bytes;
    put_float(vector3f_bytes, 1.0F);
    put_float(vector3f_bytes, 2.0F);
    put_float(vector3f_bytes, 3.0F);
    put_modern_tag(stream, N_V1, {{N_STRUCT, 1U}, {N_VECTOR3F, 1U}, {kCoreIndex, 0U}},
                   vector3f_bytes, 0x08U);
    std::vector<std::uint8_t> box_bytes(24U, 0U);
    box_bytes.insert(box_bytes.end(), vector_bytes.begin(), vector_bytes.end());
    box_bytes.push_back(1U);
    put_modern_tag(stream, N_V2, {{N_STRUCT, 1U}, {N_BOX, 1U}, {kCoreIndex, 0U}}, box_bytes, 0x08U);
    put_name(stream, kNoneIndex);

    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 1U && root.value_size == 37U);
        uasset_value_node_info field;
        CHECK(node_info(value, child_ordinal(value, root, 0U), field));
        CHECK(field.kind == UASSET_VALUE_INT32 && field.numeric.value.i32 == 5);
        uasset_string name{};
        CHECK(uasset_property_value_get_property_name(value, child_ordinal(value, root, 0U), &name,
                                                      nullptr) == UASSET_OK &&
              text_equals(name, "Field"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == 24U);
        uasset_value_node_info component;
        CHECK(node_info(value, child_ordinal(value, root, 0U), component));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 1.0);
        CHECK(node_info(value, child_ordinal(value, root, 1U), component));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 2.0);
        CHECK(node_info(value, child_ordinal(value, root, 2U), component));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 3.0);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 2U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == 12U);
        uasset_value_node_info component;
        CHECK(node_info(value, child_ordinal(value, root, 0U), component));
        CHECK(component.kind == UASSET_VALUE_FLOAT && component.numeric.value.f32 == 1.0F);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 3U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == 49U);
        uasset_value_node_info min_vector;
        CHECK(node_info(value, child_ordinal(value, root, 0U), min_vector));
        CHECK(min_vector.kind == UASSET_VALUE_STRUCT && min_vector.child_count == 3U);
        uasset_value_node_info max_vector;
        CHECK(node_info(value, child_ordinal(value, root, 1U), max_vector));
        CHECK(max_vector.kind == UASSET_VALUE_STRUCT && max_vector.child_count == 3U);
        uasset_value_node_info component;
        CHECK(node_info(value, child_ordinal(value, max_vector, 2U), component));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 3.0);
        uasset_value_node_info is_valid;
        CHECK(node_info(value, child_ordinal(value, root, 2U), is_valid));
        CHECK(is_valid.kind == UASSET_VALUE_UINT8 && is_valid.byte_value == 1U);
        uasset_property_value_release(value);
    }
    return true;
}

bool test_tv12_text_delegate_fieldpath_vectors() {
    std::vector<std::uint8_t> stream;
    std::vector<std::uint8_t> field_path_empty = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    put_modern_tag(stream, N_V3, {{N_FIELDPATH, 0U}}, field_path_empty);
    std::vector<std::uint8_t> field_path_one = {0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00,
                                                0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
    put_modern_tag(stream, N_V4, {{N_FIELDPATH, 0U}}, field_path_one);
    std::vector<std::uint8_t> delegate_unbound = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    put_modern_tag(stream, N_V5, {{N_DELEGATE, 0U}}, delegate_unbound);
    std::vector<std::uint8_t> multicast_empty = {0x00, 0x00, 0x00, 0x00};
    put_modern_tag(stream, N_V6, {{N_MULTICAST, 0U}}, multicast_empty);
    std::vector<std::uint8_t> text_bytes;
    put_word(text_bytes, 0U);
    text_bytes.push_back(0U);
    put_fstring(text_bytes, "");
    put_fstring(text_bytes, "");
    put_fstring(text_bytes, "Hi");
    put_fstring(text_bytes, "");
    CHECK(text_bytes.size() == 24U);
    put_modern_tag(stream, N_V7, {{N_TEXT, 0U}}, text_bytes);
    put_name(stream, kNoneIndex);

    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_FIELD_PATH && root.child_count == 0U &&
              (root.flags & UASSET_VALUE_FLAG_OWNER_SERIALIZED) != 0U &&
              root.has_package_index == 1U && root.package_index == 0);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_FIELD_PATH && root.child_count == 1U &&
              root.package_index == 1 && root.has_package_index == 1U);
        uasset_value_node_info segment;
        CHECK(node_info(value, child_ordinal(value, root, 0U), segment));
        CHECK(segment.kind == UASSET_VALUE_NAME && segment.role == UASSET_VALUE_ROLE_PATH_SEGMENT);
        uasset_string text{};
        CHECK(uasset_property_value_get_name_text(value, child_ordinal(value, root, 0U), &text,
                                                  nullptr) == UASSET_OK &&
              text_equals(text, "Object"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 2U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_DELEGATE && root.package_index == 0 &&
              root.value_size == 12U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 3U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_MULTICAST_INLINE_DELEGATE && root.element_count == 0U &&
              root.child_count == 0U && root.value_size == 4U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 4U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_TEXT && root.text_history == 0 && root.child_count == 4U);
        const std::uint32_t source = named_child(value, root, "SourceString");
        CHECK(source != UASSET_VALUE_NO_INDEX);
        uasset_string text{};
        CHECK(uasset_property_value_get_string(value, source, &text, nullptr) == UASSET_OK &&
              text_equals(text, "Hi"));
        uasset_property_value_release(value);
    }
    return true;
}

bool test_override_map_record() {
    std::vector<std::uint8_t> value;
    put_word(value, 0xFFFFFFFFU); // Replaced -1
    put_word(value, 1U);          // Removed count 1
    put_word(value, 5U);          // removed key 5
    put_word(value, 0U);          // Modified count 0
    put_word(value, 0U);          // Shadowed count 0 (UE5 1018 >= 1017)
    put_word(value, 1U);          // Added count 1
    put_word(value, 6U);          // added key 6
    put_word(value, 7U);          // added value 7
    std::vector<std::uint8_t> stream;
    put_name(stream, N_V13);
    put_name(stream, N_MAP);
    put_word(stream, 2U);
    put_name(stream, N_INT);
    put_word(stream, 0U);
    put_name(stream, N_INT);
    put_word(stream, 0U);
    put_word(stream, static_cast<std::uint32_t>(value.size()));
    stream.push_back(0x04U); // HasPropertyExtensions
    stream.push_back(0x02U); // OverridableInformation
    stream.push_back(0x00U); // OverriddenPropertyOperation
    put_word(stream, 1U);    // ExperimentalOverridableLogic true
    stream.insert(stream.end(), value.begin(), value.end());
    put_name(stream, kNoneIndex);

    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    uasset_property_value* decoded = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                               nullptr) == UASSET_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(decoded, 0U, root));
        CHECK(root.kind == UASSET_VALUE_MAP &&
              (root.flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U && root.child_count == 4U);
        uasset_value_node_info removed;
        CHECK(node_info(decoded, child_ordinal(decoded, root, 0U), removed));
        CHECK(removed.kind == UASSET_VALUE_ARRAY &&
              removed.role == UASSET_VALUE_ROLE_OVERRIDE_REMOVED && removed.element_count == 1U);
        uasset_value_node_info key;
        CHECK(node_info(decoded, child_ordinal(decoded, removed, 0U), key));
        CHECK(key.kind == UASSET_VALUE_INT32 && key.role == UASSET_VALUE_ROLE_ELEMENT &&
              key.numeric.value.i32 == 5);
        uasset_value_node_info modified;
        CHECK(node_info(decoded, child_ordinal(decoded, root, 1U), modified));
        CHECK(modified.kind == UASSET_VALUE_MAP &&
              modified.role == UASSET_VALUE_ROLE_OVERRIDE_MODIFIED && modified.element_count == 0U);
        uasset_value_node_info shadowed;
        CHECK(node_info(decoded, child_ordinal(decoded, root, 2U), shadowed));
        CHECK(shadowed.kind == UASSET_VALUE_MAP &&
              shadowed.role == UASSET_VALUE_ROLE_OVERRIDE_SHADOWED);
        uasset_value_node_info added;
        CHECK(node_info(decoded, child_ordinal(decoded, root, 3U), added));
        CHECK(added.kind == UASSET_VALUE_MAP && added.role == UASSET_VALUE_ROLE_OVERRIDE_ADDED &&
              added.element_count == 1U);
        uasset_value_node_info pair;
        CHECK(node_info(decoded, child_ordinal(decoded, added, 0U), pair));
        CHECK(pair.kind == UASSET_VALUE_MAP_PAIR && pair.role == UASSET_VALUE_ROLE_MAP_ENTRY);
        uasset_value_node_info added_key;
        CHECK(node_info(decoded, child_ordinal(decoded, pair, 0U), added_key));
        CHECK(added_key.kind == UASSET_VALUE_INT32 && added_key.numeric.value.i32 == 6);
        uasset_value_node_info added_value;
        CHECK(node_info(decoded, child_ordinal(decoded, pair, 1U), added_value));
        CHECK(added_value.kind == UASSET_VALUE_INT32 && added_value.numeric.value.i32 == 7);
        uasset_property_value_release(decoded);
    }
    return true;
}

bool test_legacy_compact_strings() {
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_VAL, N_UTF8TYPE, 6U, 0U, 0U);
    put_compact(stream, "Hi", 2U);
    put_legacy_tag(stream, N_V0, N_ANSITYPE, 6U, 0U, 0U);
    const char raw[2] = {'O', static_cast<char>(0xFF)};
    put_compact(stream, raw, 2U);
    put_name(stream, kNoneIndex);
    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    fixture.owner->package.summary.versions.ue4 = 522;
    fixture.owner->package.summary.versions.ue5 = 1011;
    {
        uint32_t encoding = 0U;
        std::uint8_t* bytes = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_get_compact_string_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &encoding, &bytes, &size,
                                                         nullptr) == UASSET_OK &&
              encoding == UASSET_COMPACT_STRING_UTF8 && size == 2U && bytes != nullptr &&
              bytes[0] == 'H' && bytes[1] == 'i');
        uasset_buffer_release(bytes);
        const std::uint8_t replacement[2] = {'H', 'o'};
        CHECK(uasset_package_set_compact_string_property(fixture.owner.get(), &fixture.range, 0U,
                                                         UASSET_COMPACT_STRING_UTF8, replacement,
                                                         2U, nullptr) == UASSET_OK);
        CHECK(uasset_package_get_compact_string_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &encoding, &bytes, &size,
                                                         nullptr) == UASSET_OK &&
              size == 2U && bytes != nullptr && bytes[1] == 'o');
        uasset_buffer_release(bytes);
    }
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_info(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_UTF8_STRING && info.value_size == 6U &&
              info.string_units == 2U && (info.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U);
        uasset_string text{};
        CHECK(uasset_property_value_get_string(value, 0U, &text, nullptr) == UASSET_OK &&
              text_equals(text, "Ho"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_info(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ANSI_STRING && info.value_size == 6U &&
              info.string_units == 2U);
        uasset_string text{};
        CHECK(uasset_property_value_get_string(value, 0U, &text, nullptr) == UASSET_OK &&
              text.length == 2U && text.data[0] == 'O' &&
              static_cast<unsigned char>(text.data[1]) == 0xFFU);
        uasset_string_release(&text);
        uasset_property_value_release(value);
    }
    return true;
}

bool test_invalid_container_values() {
    std::vector<std::uint8_t> stream;
    put_modern_tag(stream, N_V0, {{N_OPTIONAL, 1U}, {N_INT, 0U}},
                   {0x02, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00});
    put_modern_tag(stream, N_V1, {{N_MAP, 2U}, {N_INT, 0U}, {N_INT, 0U}},
                   {0xFE, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00});
    put_modern_tag(stream, N_V2, {{N_FLOAT, 0U}}, {0x00, 0x00, 0x00, 0x40}, 0x10U);
    put_name(stream, kNoneIndex);
    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 1U, &value,
                                               nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 2U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_info(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_FLOAT && info.numeric.value.f32 == 2.0F &&
              info.value_size == 4U && info.raw_tag_flags == 0x10U);
        uasset_property_value_release(value);
    }
    return true;
}

bool test_legacy_struct_guid_and_optional_skip() {
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_VAL, N_STRUCT, 24U, 2U, N_VECTOR);
    put_double(stream, 1.0);
    put_double(stream, 2.0);
    put_double(stream, 3.0);
    put_name(stream, kNoneIndex);
    Fixture fixture = make_fixture(stream, GNamePool);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return false;
    }
    fixture.owner->package.summary.versions.ue4 = 522;
    fixture.owner->package.summary.versions.ue5 = 1011;
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_STRUCT &&
              (root.flags & UASSET_VALUE_FLAG_LEGACY_TAG) != 0U);
        uasset_value_struct_identity identity;
        std::memset(&identity, 0, sizeof(identity));
        CHECK(uasset_property_value_get_struct_identity(value, 0U, &identity, nullptr) ==
              UASSET_OK);
        CHECK(identity.has_legacy_struct_guid == 1U && identity.has_type_tree_guid == 0U);
        CHECK(identity.legacy_struct_guid[0] == 0x44U && identity.legacy_struct_guid[3] == 0x11U &&
              identity.legacy_struct_guid[4] == 0x88U && identity.legacy_struct_guid[12] == 0x00U &&
              identity.legacy_struct_guid[13] == 0xFFU);
        uasset_property_value_release(value);
        value = nullptr;
    }

    std::vector<std::uint8_t> optional_stream;
    std::vector<std::uint8_t> inner_tag;
    put_legacy_tag(inner_tag, N_V0, N_MYSTERY, 3U, 0U, 0U);
    const std::size_t outer_size = 4U + inner_tag.size() + 3U;
    put_legacy_tag(optional_stream, N_VAL, N_OPTIONAL, static_cast<std::uint32_t>(outer_size), 1U,
                   N_INT);
    put_word(optional_stream, 1U);
    optional_stream.insert(optional_stream.end(), inner_tag.begin(), inner_tag.end());
    optional_stream.push_back(0xAAU);
    optional_stream.push_back(0xBBU);
    optional_stream.push_back(0xCCU);
    put_name(optional_stream, kNoneIndex);
    Fixture optional_fixture = make_fixture(optional_stream, GNamePool);
    CHECK(optional_fixture.owner != nullptr);
    if (optional_fixture.owner != nullptr) {
        optional_fixture.owner->package.summary.versions.ue4 = 522;
        optional_fixture.owner->package.summary.versions.ue5 = 1011;
        value = nullptr;
        CHECK(uasset_package_decode_property_value(optional_fixture.owner.get(),
                                                   &optional_fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root;
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_OPTIONAL && root.child_count == 1U &&
                  (root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U);
            uasset_value_node_info child;
            CHECK(node_info(value, child_ordinal(value, root, 0U), child));
            CHECK(child.kind == UASSET_VALUE_UNKNOWN && child.value_size == 3U);
            CHECK(uasset_property_value_diagnostic_count(value) >= 1U);
            uasset_severity severity = UASSET_SEVERITY_INFO;
            uasset_string message{};
            CHECK(uasset_property_value_get_diagnostic(value, 0U, &severity, &message, nullptr) ==
                      UASSET_OK &&
                  severity == UASSET_SEVERITY_WARNING && message.length > 0U);
            uasset_string_release(&message);
            uasset_property_value_release(value);
        }
    }
    return true;
}

} // namespace

int main() {
    test_tv08_tv11_struct_vectors();
    test_tv12_text_delegate_fieldpath_vectors();
    test_override_map_record();
    test_legacy_compact_strings();
    test_invalid_container_values();
    test_legacy_struct_guid_and_optional_skip();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_values_vectors\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", GFailures);
    return 1;
}
