// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/values.h>

#include "support/schema/external_schema_fixture.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned Failures = 0;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GFortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};

enum NameIndex : uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_FUNC,
    N_SUFFIX,
    N_DELEGATE_TYPE,
    N_DELEGATE_VAL,
    N_RUNNING,
    N_INT_FIELD,
    N_STR_FIELD,
    N_BOOL_FIELD,
    N_NAME_FIELD,
    N_ENUM_FIELD,
    N_STRUCT_FIELD,
    N_ARRAY_FIELD,
    N_OBJ_FIELD,
    N_INT_TYPE,
    N_STR_TYPE,
    N_BOOL_TYPE,
    N_NAME_TYPE,
    N_ENUM_TYPE,
    N_STRUCT_TYPE,
    N_ARRAY_TYPE,
    N_OBJ_TYPE,
    N_ESTATE,
    N_VECTOR,
    N_BAD_TYPE,
    N_GAME_STRUCT,
    N_OBJ_EXT
};

const char* const GNames[] = {
    "None",
    "/Script/CoreUObject",
    "Package",
    "Class",
    "Object",
    "Holder",
    "Func",
    "Func[bHasPayload]",
    "DelegateProperty",
    "DelegateVal",
    "Running",
    "IntField",
    "StrField",
    "BoolField",
    "NameField",
    "EnumField",
    "StructField",
    "ArrayField",
    "ObjField",
    "IntProperty",
    "StrProperty",
    "BoolProperty",
    "NameProperty",
    "EnumProperty",
    "StructProperty",
    "ArrayProperty",
    "ObjectProperty",
    "EState",
    "Vector",
    "BogusProperty",
    "/Script/Game.MyStruct",
    "/Script/Engine.Actor",
};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3 - i : i) * 8)));
}
void u64(std::vector<uint8_t>& out, uint64_t value, bool swapped) {
    for (size_t i = 0; i < 8; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 7 - i : i) * 8)));
}
void append_name(std::vector<uint8_t>& out, uint32_t index, uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}
void append_fstring(std::vector<uint8_t>& out, const std::string& text, bool swapped) {
    word(out, static_cast<uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}
void append_double(std::vector<uint8_t>& out, double value, bool swapped) {
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    u64(out, bits, swapped);
}

Owner make_package(bool swapped, int32_t fortnite = 263, bool with_exports = true) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    p->package.summary.custom_versions.set(GFortnite, fortnite);
    uint32_t index = 0U;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    if (with_exports) {
        const uint8_t holder_payload[] = {0x11};
        uasset_export_info e{};
        e.class_index = -2;
        e.object_name.index = N_HOLDER;
        e.first_export_dependency = -1;
        CHECK(uasset_package_add_export(p.get(), &e, holder_payload, sizeof(holder_payload), &index,
                                        nullptr) == UASSET_OK);
    }
    return p;
}

struct DescNode {
    uint32_t field = N_NONE;
    uint32_t type = N_NONE;
    uint32_t extended = N_NONE;
    std::vector<DescNode> inner;
};

void append_descriptor(std::vector<uint8_t>& out, const DescNode& node, bool swapped) {
    append_name(out, node.field, 0U, swapped);
    append_name(out, node.type, 0U, swapped);
    append_name(out, node.extended, 0U, swapped);
    word(out, static_cast<uint32_t>(node.inner.size()), swapped);
    for (const DescNode& inner : node.inner)
        append_descriptor(out, inner, swapped);
}

struct PayloadFixture {
    std::vector<DescNode> descriptors;
    std::vector<std::vector<uint8_t>> values;
    std::vector<uint8_t> wire;
};

DescNode leaf(uint32_t field, uint32_t type, uint32_t extended = N_NONE) {
    return DescNode{field, type, extended, {}};
}

PayloadFixture make_payload(bool swapped) {
    PayloadFixture fixture;
    fixture.descriptors = {
        leaf(N_INT_FIELD, N_INT_TYPE),
        leaf(N_STR_FIELD, N_STR_TYPE),
        leaf(N_BOOL_FIELD, N_BOOL_TYPE),
        leaf(N_NAME_FIELD, N_NAME_TYPE),
        leaf(N_ENUM_FIELD, N_ENUM_TYPE, N_ESTATE),
        leaf(N_STRUCT_FIELD, N_STRUCT_TYPE, N_VECTOR),
        DescNode{N_ARRAY_FIELD, N_ARRAY_TYPE, N_NONE, {leaf(N_NONE, N_INT_TYPE)}},
        leaf(N_OBJ_FIELD, N_OBJ_TYPE, N_OBJ_EXT),
    };
    std::vector<uint8_t> int_wire;
    word(int_wire, 42U, swapped);
    std::vector<uint8_t> str_wire;
    append_fstring(str_wire, "Hi", swapped);
    std::vector<uint8_t> bool_wire{1U};
    std::vector<uint8_t> name_wire;
    append_name(name_wire, N_RUNNING, 0U, swapped);
    std::vector<uint8_t> enum_wire;
    append_name(enum_wire, N_RUNNING, 0U, swapped);
    std::vector<uint8_t> struct_wire;
    append_double(struct_wire, 1.0, swapped);
    append_double(struct_wire, 2.0, swapped);
    append_double(struct_wire, 3.0, swapped);
    std::vector<uint8_t> array_wire;
    word(array_wire, 2U, swapped);
    word(array_wire, 7U, swapped);
    word(array_wire, 8U, swapped);
    std::vector<uint8_t> obj_wire;
    word(obj_wire, 0U, swapped);
    fixture.values = {int_wire,  str_wire,    bool_wire,  name_wire,
                      enum_wire, struct_wire, array_wire, obj_wire};
    word(fixture.wire, static_cast<uint32_t>(fixture.descriptors.size()), swapped);
    for (const DescNode& descriptor : fixture.descriptors)
        append_descriptor(fixture.wire, descriptor, swapped);
    for (const std::vector<uint8_t>& value : fixture.values)
        fixture.wire.insert(fixture.wire.end(), value.begin(), value.end());
    return fixture;
}

std::vector<uint8_t> delegate_record(uint32_t object, uint32_t function,
                                     const std::vector<uint8_t>& tail, bool swapped) {
    std::vector<uint8_t> out;
    word(out, object, swapped);
    append_name(out, function, 0U, swapped);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

std::string node_property_name(const uasset_property_value* value, uint32_t index) {
    uasset_string name{};
    if (uasset_property_value_get_property_name(value, index, &name, nullptr) != UASSET_OK)
        return {};
    std::string result(name.data, name.length);
    uasset_string_release(&name);
    return result;
}

std::string node_type_name(const uasset_property_value* value, uint32_t index) {
    uasset_string name{};
    if (uasset_property_value_get_type_name(value, index, &name, nullptr) != UASSET_OK)
        return {};
    std::string result(name.data, name.length);
    uasset_string_release(&name);
    return result;
}

std::string node_name_text(const uasset_property_value* value, uint32_t index) {
    uasset_string name{};
    if (uasset_property_value_get_name_text(value, index, &name, nullptr) != UASSET_OK)
        return {};
    std::string result(name.data, name.length);
    uasset_string_release(&name);
    return result;
}

std::string node_string(const uasset_property_value* value, uint32_t index) {
    uasset_string text{};
    if (uasset_property_value_get_string(value, index, &text, nullptr) != UASSET_OK)
        return {};
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

uint32_t find_field(const uasset_property_value* value, const std::string& field_name,
                    uasset_value_node_info* info = nullptr) {
    for (uint32_t i = 0; i < uasset_property_value_node_count(value); ++i) {
        if (node_property_name(value, i) != field_name)
            continue;
        if (info != nullptr)
            (void)uasset_property_value_get_node(value, i, info, nullptr);
        return i;
    }
    return UASSET_VALUE_NO_INDEX;
}

void check_payload_snapshot(const uasset_property_value* decoded) {
    CHECK(decoded != nullptr);
    if (decoded == nullptr)
        return;
    CHECK(node_type_name(decoded, 0U) == "DynamicDelegatePayload");
    uasset_value_node_info info{};
    uint32_t node = find_field(decoded, "IntField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_INT32 &&
          info.numeric.value.i32 == 42);

    node = find_field(decoded, "StrField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_FSTRING &&
          node_string(decoded, node) == "Hi");

    node = find_field(decoded, "BoolField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_BOOL && info.boolean == 1U);

    node = find_field(decoded, "NameField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_NAME &&
          node_name_text(decoded, node) == "Running");

    node = find_field(decoded, "EnumField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_ENUM &&
          node_name_text(decoded, node) == "Running");

    node = find_field(decoded, "StructField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_STRUCT &&
          info.child_count == 3U);
    if (node != UASSET_VALUE_NO_INDEX && info.child_count == 3U) {
        uint32_t child = info.first_child;
        const double expected[] = {1.0, 2.0, 3.0};
        for (uint32_t index = 0U; index < 3U; ++index) {
            uasset_value_node_info child_info{};
            CHECK(uasset_property_value_get_node(decoded, child, &child_info, nullptr) ==
                  UASSET_OK);
            CHECK(child_info.kind == UASSET_VALUE_DOUBLE &&
                  child_info.numeric.value.f64 == expected[index]);
            child = child_info.next_sibling;
        }
    }

    node = find_field(decoded, "ArrayField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_ARRAY &&
          info.element_count == 2U && info.child_count == 2U);
    if (node != UASSET_VALUE_NO_INDEX && info.child_count == 2U) {
        uint32_t child = info.first_child;
        const int32_t expected[] = {7, 8};
        for (uint32_t index = 0U; index < 2U; ++index) {
            uasset_value_node_info child_info{};
            CHECK(uasset_property_value_get_node(decoded, child, &child_info, nullptr) ==
                  UASSET_OK);
            CHECK(child_info.kind == UASSET_VALUE_INT32 &&
                  child_info.numeric.value.i32 == expected[index]);
            child = child_info.next_sibling;
        }
    }

    node = find_field(decoded, "ObjField", &info);
    CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_OBJECT_REF &&
          info.has_package_index == 1U && info.package_index == 0);
}

void test_payload_roundtrip_and_presence_forms() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        const PayloadFixture fixture = make_payload(swapped);

        uasset_property_value* decoded = nullptr;
        size_t consumed = 0U;
        CHECK(uasset_package_decode_delegate_payload(p.get(), fixture.wire.data(),
                                                     fixture.wire.size(), &decoded, &consumed,
                                                     nullptr) == UASSET_OK &&
              consumed == fixture.wire.size());
        check_payload_snapshot(decoded);
        uasset_property_value_release(decoded);
        decoded = nullptr;

        /* Built-in encode reproduces the same descriptor array and field data. */
        std::array<uasset_delegate_payload_field_desc, 8> desc{};
        uasset_delegate_payload_field_desc array_inner{};
        array_inner.struct_size = sizeof(array_inner);
        array_inner.field_name = {N_NONE, 0U};
        array_inner.property_type_name = {N_INT_TYPE, 0U};
        array_inner.extended_type_name = {N_NONE, 0U};
        for (size_t i = 0; i < fixture.descriptors.size(); ++i) {
            desc[i].struct_size = sizeof(desc[i]);
            desc[i].field_name = {static_cast<int32_t>(fixture.descriptors[i].field), 0U};
            desc[i].property_type_name = {static_cast<int32_t>(fixture.descriptors[i].type), 0U};
            desc[i].extended_type_name = {static_cast<int32_t>(fixture.descriptors[i].extended),
                                          0U};
            if (fixture.descriptors[i].type == N_ARRAY_TYPE) {
                desc[i].inner_count = 1U;
                desc[i].inner_fields = &array_inner;
            }
        }
        std::array<const uint8_t*, 8> value_ptrs{};
        std::array<size_t, 8> value_sizes{};
        for (size_t i = 0; i < fixture.values.size(); ++i) {
            value_ptrs[i] = fixture.values[i].data();
            value_sizes[i] = fixture.values[i].size();
        }
        uasset_delegate_payload_encode_desc spec{};
        spec.struct_size = sizeof(spec);
        spec.fields = desc.data();
        spec.field_count = 8U;
        spec.value_wires = value_ptrs.data();
        spec.value_sizes = value_sizes.data();
        uint8_t* encoded_bytes = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_package_encode_delegate_payload(p.get(), &spec, &encoded_bytes, &encoded_size,
                                                     nullptr) == UASSET_OK);
        if (encoded_bytes != nullptr) {
            CHECK(encoded_size == fixture.wire.size() &&
                  std::memcmp(encoded_bytes, fixture.wire.data(), encoded_size) == 0);
            uasset_buffer_release(encoded_bytes);
        }

        /* v263 compact suffix form with built-in payload decode, no hook. */
        std::vector<uint8_t> record = delegate_record(1U, N_SUFFIX, fixture.wire, swapped);
        uasset_script_delegate_value value{};
        size_t record_size = 0U;
        CHECK(uasset_package_decode_script_delegate(p.get(), record.data(), record.size(), nullptr,
                                                    &value, &record_size, nullptr) == UASSET_OK &&
              record_size == record.size());
        CHECK(value.has_payload == 1U && value.compact_payload_suffix == 1U &&
              value.payload_size == fixture.wire.size() && value.payload_schema_kind == 8U);
        uasset_script_delegate_value_release(&value);

        /* Encoding a matching v263 delegate record succeeds and round trips. */
        uasset_script_delegate_spec delegate_spec{};
        delegate_spec.struct_size = sizeof(delegate_spec);
        delegate_spec.package_index = 1;
        delegate_spec.function_name = {N_SUFFIX, 0U};
        delegate_spec.has_function_name = 1U;
        delegate_spec.payload_present = 1U;
        delegate_spec.payload = fixture.wire.data();
        delegate_spec.payload_size = fixture.wire.size();
        uint8_t* delegate_bytes = nullptr;
        size_t delegate_size = 0U;
        CHECK(uasset_package_encode_script_delegate(p.get(), &delegate_spec, &delegate_bytes,
                                                    &delegate_size, nullptr) == UASSET_OK);
        if (delegate_bytes != nullptr) {
            CHECK(delegate_size == record.size() &&
                  std::memcmp(delegate_bytes, record.data(), delegate_size) == 0);
            uasset_buffer_release(delegate_bytes);
        }
    }
}

void test_payload_v262_and_tagged_property() {
    Owner p = make_package(false, 262);
    CHECK(p != nullptr);
    if (!p)
        return;
    const PayloadFixture fixture = make_payload(false);
    std::vector<uint8_t> record = delegate_record(1U, N_FUNC, {}, false);
    std::vector<uint8_t> marker;
    word(marker, 1U, false);
    record.insert(record.end(), marker.begin(), marker.end());
    record.insert(record.end(), fixture.wire.begin(), fixture.wire.end());

    uasset_script_delegate_value value{};
    size_t consumed = 0U;
    CHECK(uasset_package_decode_script_delegate(p.get(), record.data(), record.size(), nullptr,
                                                &value, &consumed, nullptr) == UASSET_OK &&
          consumed == record.size() && value.has_payload_marker == 1U &&
          value.payload_marker == 1U && value.has_payload == 1U &&
          value.payload_size == fixture.wire.size());
    uasset_script_delegate_value_release(&value);

    /* Encode and decode v262 marker form through the public API. */
    uasset_script_delegate_spec spec{};
    spec.struct_size = sizeof(spec);
    spec.package_index = 1;
    spec.function_name = {N_FUNC, 0U};
    spec.has_function_name = 1U;
    spec.payload_present = 1U;
    spec.payload = fixture.wire.data();
    spec.payload_size = fixture.wire.size();
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_package_encode_script_delegate(p.get(), &spec, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    if (encoded != nullptr) {
        CHECK(encoded_size == record.size() &&
              std::memcmp(encoded, record.data(), encoded_size) == 0);
        uasset_buffer_release(encoded);
    }

    /* Pre-v262 rejects payload encoding and decoding forms. */
    Owner old = make_package(false, 261);
    if (old != nullptr) {
        CHECK(uasset_package_encode_script_delegate(old.get(), &spec, &encoded, &encoded_size,
                                                    nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
        std::vector<uint8_t> plain = delegate_record(1U, N_FUNC, {}, false);
        CHECK(uasset_package_decode_script_delegate(old.get(), plain.data(), plain.size(), nullptr,
                                                    &value, &consumed, nullptr) == UASSET_OK);
        uasset_script_delegate_value_release(&value);
    }

    /* Tagged delegate property payload API. */
    Owner tagged = make_package(false, 263);
    if (tagged != nullptr) {
        std::vector<uint8_t> record263 = delegate_record(1U, N_SUFFIX, fixture.wire, false);
        std::vector<uint8_t> stream;
        append_name(stream, N_DELEGATE_VAL, 0U, false);
        append_name(stream, N_DELEGATE_TYPE, 0U, false);
        word(stream, 0U, false);
        word(stream, static_cast<uint32_t>(record263.size()), false);
        stream.push_back(0U);
        stream.insert(stream.end(), record263.begin(), record263.end());
        append_name(stream, N_NONE, 0U, false);
        std::vector<uint8_t> payload{0x77};
        const size_t begin = payload.size();
        payload.push_back(0U);
        payload.insert(payload.end(), stream.begin(), stream.end());
        const size_t end = payload.size();
        word(payload, 0U, false);
        payload.push_back(0x88);
        uasset_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = N_HOLDER;
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = static_cast<int64_t>(begin);
        entry.script_serialization_end_offset = static_cast<int64_t>(end);
        uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(tagged.get(), &entry, payload.data(), payload.size(),
                                        &export_index, nullptr) == UASSET_OK);
        const uasset_tagged_stream_range range{begin, end - begin, export_index, 1U};
        uasset_property_value* tree = nullptr;
        uasset_error error{};
        const uasset_status tree_status =
            uasset_package_get_delegate_property_payload(tagged.get(), &range, 0U, &tree, &error);
        if (tree_status != UASSET_OK)
            std::fprintf(stderr, "tagged payload: %s (%s)\n", error.message, error.section);
        CHECK(tree_status == UASSET_OK);
        check_payload_snapshot(tree);
        if (tree != nullptr)
            uasset_property_value_release(tree);
    }
}

uasset_status pass_through_hook(void*, const uint8_t*, size_t available,
                                uasset_delegate_payload_value* out_value, size_t* consumed,
                                uasset_error*) {
    out_value->schema_kind = 11U;
    out_value->scalar = 0x99U;
    *consumed = available;
    return UASSET_OK;
}

void test_payload_malformed_and_hook() {
    Owner p = make_package(false);
    CHECK(p != nullptr);
    if (!p)
        return;
    auto decode_payload_status = [&](const std::vector<uint8_t>& bytes) {
        uasset_property_value* tree = reinterpret_cast<uasset_property_value*>(0x1);
        size_t consumed = 0U;
        const uasset_status status = uasset_package_decode_delegate_payload(
            p.get(), bytes.data(), bytes.size(), &tree, &consumed, nullptr);
        if (status != UASSET_OK)
            CHECK(tree == reinterpret_cast<uasset_property_value*>(0x1));
        else
            uasset_property_value_release(tree);
        return status;
    };

    std::vector<uint8_t> negative;
    word(negative, static_cast<uint32_t>(-1), false);
    CHECK(decode_payload_status(negative) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<uint8_t> huge;
    word(huge, 1000U, false);
    CHECK(decode_payload_status(huge) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<uint8_t> truncated;
    word(truncated, 1U, false);
    append_name(truncated, N_INT_FIELD, 0U, false);
    append_name(truncated, N_INT_TYPE, 0U, false);
    CHECK(decode_payload_status(truncated) == UASSET_ERROR_MALFORMED_PROPERTY);

    DescNode bad_type = leaf(N_INT_FIELD, N_BAD_TYPE);
    std::vector<uint8_t> unknown;
    word(unknown, 1U, false);
    append_descriptor(unknown, bad_type, false);
    word(unknown, 7U, false);
    CHECK(decode_payload_status(unknown) == UASSET_ERROR_SCHEMA_UNRESOLVED);

    DescNode game_struct = leaf(N_STRUCT_FIELD, N_STRUCT_TYPE, N_GAME_STRUCT);
    std::vector<uint8_t> struct_unsupported;
    word(struct_unsupported, 1U, false);
    append_descriptor(struct_unsupported, game_struct, false);
    append_double(struct_unsupported, 1.0, false);
    CHECK(decode_payload_status(struct_unsupported) == UASSET_ERROR_SCHEMA_UNRESOLVED);

    DescNode bad_array = DescNode{N_ARRAY_FIELD, N_ARRAY_TYPE, N_NONE, {}};
    std::vector<uint8_t> inner_missing;
    word(inner_missing, 1U, false);
    append_descriptor(inner_missing, bad_array, false);
    CHECK(decode_payload_status(inner_missing) == UASSET_ERROR_MALFORMED_PROPERTY);

    DescNode wrong_inner = leaf(N_NONE, N_INT_TYPE);
    wrong_inner.field = N_INT_FIELD; /* inner descriptor field name must be None */
    DescNode array_with_named_inner = DescNode{N_ARRAY_FIELD, N_ARRAY_TYPE, N_NONE, {wrong_inner}};
    std::vector<uint8_t> bad_inner;
    word(bad_inner, 1U, false);
    append_descriptor(bad_inner, array_with_named_inner, false);
    word(bad_inner, 0U, false);
    CHECK(decode_payload_status(bad_inner) == UASSET_ERROR_MALFORMED_PROPERTY);

    const PayloadFixture fixture = make_payload(false);
    std::vector<uint8_t> truncated_data(fixture.wire.begin(), fixture.wire.end() - 1);
    CHECK(decode_payload_status(truncated_data) == UASSET_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> trailing = fixture.wire;
    trailing.push_back(0xAA);
    CHECK(decode_payload_status(trailing) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<uint8_t> bad_name;
    word(bad_name, 1U, false);
    append_name(bad_name, 999U, 0U, false);
    append_name(bad_name, N_INT_TYPE, 0U, false);
    append_name(bad_name, N_NONE, 0U, false);
    word(bad_name, 0U, false);
    CHECK(decode_payload_status(bad_name) == UASSET_ERROR_MALFORMED_PROPERTY);

    /* Unknown payload schema in a delegate record fails without skipping bytes. */
    std::vector<uint8_t> unknown_record = delegate_record(1U, N_SUFFIX, unknown, false);
    uasset_script_delegate_value sentinel{};
    sentinel.struct_size = 123U;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_script_delegate(
              p.get(), unknown_record.data(), unknown_record.size(), nullptr, &sentinel, &consumed,
              nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          sentinel.struct_size == 123U);

    /* Supplied hook still overrides the built-in payload decoder. */
    uasset_delegate_payload_hook hook{};
    hook.struct_size = sizeof(hook);
    hook.decode = pass_through_hook;
    std::vector<uint8_t> valid_record = delegate_record(1U, N_SUFFIX, fixture.wire, false);
    uasset_script_delegate_value overridden{};
    uasset_error hook_error{};
    const uasset_status hook_status =
        uasset_package_decode_script_delegate(p.get(), valid_record.data(), valid_record.size(),
                                              &hook, &overridden, &consumed, &hook_error);
    if (hook_status != UASSET_OK)
        std::fprintf(stderr, "hook override: %s\n", hook_error.message);
    CHECK(hook_status == UASSET_OK && overridden.has_payload == 1U &&
          overridden.payload_schema_kind == 11U && overridden.payload_scalar == 0x99U);
    uasset_script_delegate_value_release(&overridden);
}

void test_payload_resolved_non_core_struct() {
    for (const bool swapped : {false, true}) {
        external_schema_fixture::NameMap names;
        Owner p = external_schema_fixture::create_package({"None"}, swapped, names);
        CHECK(p != nullptr);
        if (!p)
            continue;
        p->package.summary.package_name = libuasset::FString::from_ascii("/Script/Game");
        CHECK(external_schema_fixture::add_core_imports(p.get(), names));
        std::uint32_t struct_export = 0U;
        const std::vector<external_schema_fixture::FieldSpec> struct_fields = {
            external_schema_fixture::FieldSpec{"Score", "IntProperty", 0, false}};
        CHECK(external_schema_fixture::add_struct_export(p.get(), names, swapped, "MyStruct", 0,
                                                         struct_fields, &struct_export));
        const std::uint32_t n_field =
            external_schema_fixture::ensure_name(p.get(), names, "StructField");
        const std::uint32_t n_struct_type =
            external_schema_fixture::ensure_name(p.get(), names, "StructProperty");
        const std::uint32_t n_struct_path =
            external_schema_fixture::ensure_name(p.get(), names, "/Script/Game.MyStruct");
        CHECK(n_field != UINT32_MAX && n_struct_type != UINT32_MAX && n_struct_path != UINT32_MAX);
        if (n_field == UINT32_MAX || n_struct_type == UINT32_MAX || n_struct_path == UINT32_MAX)
            continue;

        std::vector<uint8_t> value_wire;
        external_schema_fixture::put_u32(value_wire, 123U, swapped);
        std::vector<uint8_t> wire;
        external_schema_fixture::put_u32(wire, 1U, swapped);
        external_schema_fixture::put_name(wire, n_field, swapped);
        external_schema_fixture::put_name(wire, n_struct_type, swapped);
        external_schema_fixture::put_name(wire, n_struct_path, swapped);
        external_schema_fixture::put_u32(wire, 0U, swapped);
        wire.insert(wire.end(), value_wire.begin(), value_wire.end());

        uasset_property_value* decoded = nullptr;
        size_t consumed = 0U;
        CHECK(uasset_package_decode_delegate_payload(p.get(), wire.data(), wire.size(), &decoded,
                                                     &consumed, nullptr) == UASSET_OK &&
              consumed == wire.size());
        if (decoded != nullptr) {
            uasset_value_node_info info{};
            const uint32_t node = find_field(decoded, "StructField", &info);
            CHECK(node != UASSET_VALUE_NO_INDEX && info.kind == UASSET_VALUE_STRUCT &&
                  info.child_count == 1U);
            if (node != UASSET_VALUE_NO_INDEX && info.child_count == 1U) {
                uasset_value_node_info child{};
                CHECK(uasset_property_value_get_node(decoded, info.first_child, &child, nullptr) ==
                      UASSET_OK);
                CHECK(child.kind == UASSET_VALUE_INT32 && child.numeric.value.i32 == 123);
                CHECK(node_property_name(decoded, info.first_child) == "Score");
            }
            uasset_property_value_release(decoded);
        }

        uasset_delegate_payload_field_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.field_name = {static_cast<int32_t>(n_field), 0U};
        desc.property_type_name = {static_cast<int32_t>(n_struct_type), 0U};
        desc.extended_type_name = {static_cast<int32_t>(n_struct_path), 0U};
        const uint8_t* value_ptrs[] = {value_wire.data()};
        const size_t value_sizes[] = {value_wire.size()};
        uasset_delegate_payload_encode_desc spec{};
        spec.struct_size = sizeof(spec);
        spec.fields = &desc;
        spec.field_count = 1U;
        spec.value_wires = value_ptrs;
        spec.value_sizes = value_sizes;
        uint8_t* encoded = nullptr;
        size_t encoded_size = 0U;
        CHECK(uasset_package_encode_delegate_payload(p.get(), &spec, &encoded, &encoded_size,
                                                     nullptr) == UASSET_OK);
        if (encoded != nullptr) {
            CHECK(encoded_size == wire.size() &&
                  std::memcmp(encoded, wire.data(), encoded_size) == 0);
            uasset_buffer_release(encoded);
        }
    }
}

} // namespace

int main() {
    test_payload_roundtrip_and_presence_forms();
    test_payload_v262_and_tagged_property();
    test_payload_malformed_and_hook();
    test_payload_resolved_non_core_struct();
    return Failures == 0 ? 0 : 1;
}
