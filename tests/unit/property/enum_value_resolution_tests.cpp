// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_ASSET = 5,
    N_BYTE = 6,
    N_ENUM = 7,
    N_ARRAY = 8,
    N_INT = 9,
    N_STATE = 10,
    N_FLAGS = 11,
    N_RUNNING = 12,
    N_UNKNOWN = 13,
    N_A = 14,
    N_B = 15,
    N_AB = 16,
    N_PROP = 17,
    N_MYGAME = 18,
    N_OTHERGAME = 19,
    N_HIGH = 20,
    N_UINT64 = 21,
    N_COUNT = 22
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "Asset",
                                     "ByteProperty",
                                     "EnumProperty",
                                     "ArrayProperty",
                                     "IntProperty",
                                     "EState",
                                     "EFlags",
                                     "Running",
                                     "Unknown",
                                     "A",
                                     "B",
                                     "A|B",
                                     "Value",
                                     "MyGame",
                                     "OtherGame",
                                     "High",
                                     "UInt64Property"};

const uasset_enum_member GStateMembers[] = {{"Running", 5}, {"Max", 9}};
const uasset_enum_member GFlagMembers[] = {{"A", 1}, {"B", 2}, {"C", 4}};
const uasset_enum_member GDuplicateMembers[] = {{"A", 1}, {"A", 2}};
const uasset_enum_member GMyGameMembers[] = {{"Running", 5}};
const uasset_enum_member GOtherGameMembers[] = {{"Running", 7}};
const uasset_enum_member GNegativeMembers[] = {{"Running", -3}};
const uasset_enum_member GTooLargeMembers[] = {{"Running", 300}};
const uasset_enum_member GHighFitMembers[] = {
    {"High", static_cast<std::int64_t>(0x4000000000000000ULL)}};
const uasset_enum_member GHighBitMembers[] = {{"High", std::numeric_limits<std::int64_t>::min()}};
constexpr std::int64_t GHighFitValue = 0x4000000000000000LL;

struct ResolverContext {
    const uasset_enum_schema* state = nullptr;
    const uasset_enum_schema* flags = nullptr;
    const uasset_enum_schema* duplicate = nullptr;
    const uasset_enum_schema* mygame_state = nullptr;
    const uasset_enum_schema* othergame_state = nullptr;
    bool return_null = false;
    uasset_status failure_status = UASSET_OK;
    unsigned calls = 0U;
};

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
        const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_u32(out, index, swapped);
    put_u32(out, 0U, swapped);
}

struct TypeNode {
    std::uint32_t name = N_NONE;
    std::vector<TypeNode> children;
};

TypeNode leaf(std::uint32_t name) {
    TypeNode node;
    node.name = name;
    return node;
}

TypeNode with_children(std::uint32_t name, const std::vector<TypeNode>& children) {
    TypeNode node;
    node.name = name;
    node.children = children;
    return node;
}

TypeNode enum_type(std::uint32_t enum_name) {
    return with_children(N_ENUM, {leaf(enum_name), leaf(N_BYTE)});
}

TypeNode byte_enum_type(std::uint32_t enum_name) {
    return with_children(N_BYTE, {leaf(enum_name)});
}

TypeNode enum_type_qualified(std::uint32_t outer) {
    return with_children(N_ENUM, {with_children(N_STATE, {leaf(outer)}), leaf(N_BYTE)});
}

TypeNode byte_enum_type_qualified(std::uint32_t outer) {
    return with_children(N_BYTE, {with_children(N_STATE, {leaf(outer)})});
}

void put_type_node(std::vector<std::uint8_t>& out, const TypeNode& node, bool swapped) {
    put_name(out, node.name, swapped);
    put_u32(out, static_cast<std::uint32_t>(node.children.size()), swapped);
    for (const TypeNode& child : node.children) {
        put_type_node(out, child, swapped);
    }
}

void append_tag(std::vector<std::uint8_t>& payload, bool swapped, std::uint32_t name,
                const TypeNode& type, const std::vector<std::uint8_t>& value) {
    put_name(payload, name, swapped);
    put_type_node(payload, type, swapped);
    put_u32(payload, static_cast<std::uint32_t>(value.size()), swapped);
    payload.push_back(0U);
    payload.insert(payload.end(), value.begin(), value.end());
}

void append_terminator(std::vector<std::uint8_t>& payload, bool swapped) {
    put_name(payload, N_NONE, swapped);
}

void append_legacy_enum_tag(std::vector<std::uint8_t>& payload, bool swapped, std::uint32_t name,
                            std::uint32_t enum_name, const std::vector<std::uint8_t>& value) {
    put_name(payload, name, swapped);
    put_name(payload, N_ENUM, swapped);
    put_u32(payload, 8U, swapped);
    put_u32(payload, 0U, swapped);
    put_name(payload, enum_name, swapped);
    payload.push_back(0U);
    payload.push_back(0U);
    payload.insert(payload.end(), value.begin(), value.end());
}

std::vector<std::uint8_t> name_value(std::uint32_t index, bool swapped) {
    std::vector<std::uint8_t> value;
    put_name(value, index, swapped);
    return value;
}

std::vector<std::uint8_t> int_value(std::uint32_t value, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_u32(bytes, value, swapped);
    return bytes;
}

std::vector<std::uint8_t> array_enum_value(bool swapped) {
    std::vector<std::uint8_t> value;
    put_u32(value, 2U, swapped);
    std::vector<std::uint8_t> first = name_value(N_RUNNING, swapped);
    value.insert(value.end(), first.begin(), first.end());
    std::vector<std::uint8_t> second = name_value(N_UNKNOWN, swapped);
    value.insert(value.end(), second.begin(), second.end());
    return value;
}

Owner make_fixture(const std::vector<std::uint8_t>& payload, bool swapped,
                   uasset_tagged_stream_range& range, std::int32_t ue5 = 1018) {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue5 = ue5;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (std::uint32_t name_index = 0U; name_index < N_COUNT; ++name_index) {
        CHECK(uasset_package_add_name(package.get(), GNames[name_index], &index, nullptr) ==
              UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    range.offset = 1U;
    range.length = payload.size() - 2U;
    range.export_index = 0U;
    range.class_stream = 0U;
    return package;
}

uasset_enum_schema make_schema(const uasset_enum_member* members, std::uint32_t count,
                               std::uint8_t flags, std::uint8_t width, std::uint8_t is_unsigned) {
    uasset_enum_schema schema{};
    schema.struct_size = static_cast<std::uint32_t>(sizeof(schema));
    schema.members = members;
    schema.member_count = count;
    schema.is_flags = flags;
    schema.underlying_width = width;
    schema.underlying_unsigned = is_unsigned;
    return schema;
}

uasset_status resolve_callback(void* user_data, const char* enum_path,
                               const uasset_enum_schema** out_schema, uasset_error* error) {
    ResolverContext& context = *static_cast<ResolverContext*>(user_data);
    ++context.calls;
    if (context.failure_status != UASSET_OK) {
        uasset_error_clear(error);
        if (error != nullptr) {
            error->code = context.failure_status;
            error->severity = UASSET_SEVERITY_ERROR;
            std::snprintf(error->message, sizeof(error->message), "custom resolver failure");
            std::snprintf(error->section, sizeof(error->section), "custom");
        }
        return context.failure_status;
    }
    *out_schema = nullptr;
    if (context.return_null) {
        return UASSET_OK;
    }
    if (std::strcmp(enum_path, "EState") == 0) {
        *out_schema = context.state;
    } else if (std::strcmp(enum_path, "EFlags") == 0) {
        *out_schema = context.flags;
    } else if (std::strcmp(enum_path, "EDuplicate") == 0) {
        *out_schema = context.duplicate;
    } else if (std::strcmp(enum_path, "EState(MyGame)") == 0) {
        *out_schema = context.mygame_state;
    } else if (std::strcmp(enum_path, "EState(OtherGame)") == 0) {
        *out_schema = context.othergame_state;
    }
    return UASSET_OK;
}

uasset_value_decode_options make_options(ResolverContext& context) {
    uasset_value_decode_options options{};
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));
    options.user_data = &context;
    options.enum_resolver = resolve_callback;
    return options;
}

uasset_value_type_desc leaf_desc(const char* name) {
    uasset_value_type_desc desc{};
    desc.struct_size = static_cast<std::uint32_t>(sizeof(desc));
    desc.type_name = name;
    return desc;
}

uasset_value_type_desc with_desc(const char* name, const uasset_value_type_desc* children,
                                 std::uint32_t count) {
    uasset_value_type_desc desc{};
    desc.struct_size = static_cast<std::uint32_t>(sizeof(desc));
    desc.type_name = name;
    desc.children = children;
    desc.child_count = count;
    return desc;
}

bool node_at(const uasset_property_value* value, std::uint32_t index,
             uasset_value_node_info& info) {
    std::memset(&info, 0, sizeof(info));
    return uasset_property_value_get_node(value, index, &info, nullptr) == UASSET_OK;
}

void check_resolved_enum(const Owner& package, const uasset_tagged_stream_range& range,
                         std::uint32_t ordinal, const uasset_value_decode_options* options,
                         std::int64_t expected) {
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, ordinal, options,
                                                            &value, nullptr) == UASSET_OK);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info info;
    CHECK(node_at(value, 0U, info));
    CHECK(info.kind == UASSET_VALUE_ENUM && (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U &&
          info.numeric.kind == UASSET_NUMERIC_INT64 && info.numeric.value.i64 == expected);
    uasset_property_value_release(value);
}

bool diagnostic_contains(const uasset_property_value* value, const char* fragment) {
    const std::uint32_t count = uasset_property_value_diagnostic_count(value);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message{};
        if (uasset_property_value_get_diagnostic(value, index, &severity, &message, nullptr) !=
            UASSET_OK) {
            continue;
        }
        const bool match =
            message.data != nullptr && std::strstr(message.data, fragment) != nullptr;
        uasset_string_release(&message);
        if (match) {
            return true;
        }
    }
    return false;
}

void test_decode_resolution(bool swapped) {
    const uasset_enum_schema state = make_schema(GStateMembers, 2U, 0U, 1U, 1U);
    const uasset_enum_schema state_int = make_schema(GStateMembers, 2U, 0U, 4U, 0U);
    const uasset_enum_schema flags = make_schema(GFlagMembers, 3U, 1U, 1U, 1U);
    const uasset_enum_schema duplicate = make_schema(GDuplicateMembers, 2U, 0U, 1U, 1U);
    const uasset_enum_schema mygame = make_schema(GMyGameMembers, 1U, 0U, 1U, 1U);
    const uasset_enum_schema othergame = make_schema(GOtherGameMembers, 1U, 0U, 1U, 1U);
    const uasset_enum_schema high_fit = make_schema(GHighFitMembers, 1U, 1U, 8U, 1U);
    const uasset_enum_schema high_bit = make_schema(GHighBitMembers, 1U, 1U, 8U, 1U);
    std::vector<std::uint8_t> payload{0xbb};
    append_tag(payload, swapped, N_PROP, byte_enum_type(N_STATE), name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, enum_type(N_STATE), name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, enum_type(N_STATE), name_value(N_UNKNOWN, swapped));
    append_tag(payload, swapped, N_PROP, enum_type(N_STATE), name_value(N_NONE, swapped));
    append_tag(payload, swapped, N_PROP, enum_type(N_FLAGS), name_value(N_AB, swapped));
    append_tag(payload, swapped, N_PROP, enum_type(N_FLAGS), name_value(N_NONE, swapped));
    std::vector<std::uint8_t> malformed_name;
    put_name(malformed_name, 999U, swapped);
    append_tag(payload, swapped, N_PROP, enum_type(N_STATE), malformed_name);
    append_tag(payload, swapped, N_PROP, enum_type(N_FLAGS), name_value(N_UNKNOWN, swapped));
    append_tag(payload, swapped, N_PROP, with_children(N_ARRAY, {enum_type(N_STATE)}),
               array_enum_value(swapped));
    append_tag(payload, swapped, N_PROP, leaf(N_INT), int_value(5U, swapped));
    append_tag(payload, swapped, N_PROP, leaf(N_INT), int_value(20U, swapped));
    append_tag(payload, swapped, N_PROP, byte_enum_type_qualified(N_MYGAME),
               name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, enum_type_qualified(N_OTHERGAME),
               name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, with_children(N_ENUM, {leaf(N_STATE), leaf(N_INT)}),
               name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, with_children(N_ENUM, {leaf(N_FLAGS), leaf(N_UINT64)}),
               name_value(N_HIGH, swapped));
    append_terminator(payload, swapped);
    uasset_tagged_stream_range range{};
    payload.push_back(0xcc);
    Owner package = make_fixture(payload, swapped, range);
    if (package == nullptr) {
        return;
    }

    ResolverContext context;
    context.state = &state;
    context.flags = &flags;
    context.duplicate = &duplicate;
    context.mygame_state = &mygame;
    context.othergame_state = &othergame;
    uasset_value_decode_options options = make_options(context);

    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 0U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && info.has_name_ref == 1U &&
              info.name_ref.index == static_cast<std::int32_t>(N_RUNNING));
        CHECK((info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U);
        CHECK(info.numeric.kind == UASSET_NUMERIC_INT64 && info.numeric.value.i64 == 5);
        uasset_string text{};
        CHECK(uasset_property_value_get_name_text(value, 0U, &text, nullptr) == UASSET_OK &&
              text.data != nullptr && std::strcmp(text.data, "Running") == 0);
        uasset_string_release(&text);
        uasset_value_wire_view wire{};
        CHECK(uasset_property_value_get_wire(value, 0U, &wire, nullptr) == UASSET_OK &&
              wire.size == 8U);
        CHECK(uasset_property_value_diagnostic_count(value) == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 1U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 5);
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 2U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 9);
        CHECK(diagnostic_contains(value, "fallback"));
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 3U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && info.name_ref.index == 0 &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 9 &&
              diagnostic_contains(value, "fallback"));
        uasset_property_value_release(value);
        value = nullptr;
    }

    check_resolved_enum(package, range, 4U, &options, 3);
    check_resolved_enum(package, range, 5U, &options, 0);

    value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 6U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 7U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 0 &&
              diagnostic_contains(value, "fallback"));
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 8U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info root;
        CHECK(node_at(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.child_count == 2U);
        uasset_value_node_info first;
        CHECK(node_at(value, root.first_child, first));
        CHECK(first.kind == UASSET_VALUE_ENUM &&
              (first.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U &&
              first.numeric.value.i64 == 5);
        uasset_value_node_info second;
        CHECK(node_at(value, first.next_sibling, second));
        CHECK(second.kind == UASSET_VALUE_ENUM &&
              (second.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U &&
              second.numeric.value.i64 == 9);
        uasset_property_value_release(value);
        value = nullptr;
    }

    check_resolved_enum(package, range, 11U, &options, 5);
    check_resolved_enum(package, range, 12U, &options, 7);

    value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 13U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.state = &state_int;
    check_resolved_enum(package, range, 13U, &options, 5);
    context.state = &state;

    context.flags = &high_fit;
    check_resolved_enum(package, range, 14U, &options, GHighFitValue);
    value = nullptr;
    context.flags = &high_bit;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 14U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          value == nullptr);
    context.flags = &flags;

    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 1U, nullptr,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) == 0U && info.numeric.kind == 0U &&
              diagnostic_contains(value, "not numerically resolved"));
        uasset_property_value_release(value);
        value = nullptr;
    }

    context.return_null = true;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 1U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) == 0U &&
              diagnostic_contains(value, "no schema matched"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    context.return_null = false;

    const uasset_enum_schema wide = make_schema(GStateMembers, 2U, 0U, 4U, 0U);
    context.state = &wide;
    value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 1U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.state = &state;

    context.failure_status = UASSET_ERROR_SCHEMA_UNRESOLVED;
    value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 1U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.failure_status = UASSET_OK;

    std::vector<std::uint8_t> duplicate_payload{0xbb};
    TypeNode duplicate_type = enum_type(N_STATE);
    duplicate_type.children[0].name = N_STATE;
    append_tag(duplicate_payload, swapped, N_PROP, duplicate_type, name_value(N_RUNNING, swapped));
    append_terminator(duplicate_payload, swapped);
    uasset_tagged_stream_range duplicate_range{};
    duplicate_payload.push_back(0xcc);
    Owner duplicate_package = make_fixture(duplicate_payload, swapped, duplicate_range);
    if (duplicate_package != nullptr) {
        context.state = &state;
        context.duplicate = &duplicate;
        const uasset_enum_schema bad = make_schema(GDuplicateMembers, 2U, 0U, 1U, 1U);
        context.state = &bad;
        ResolverContext bad_context;
        bad_context.state = &bad;
        uasset_value_decode_options bad_options = make_options(bad_context);
        value = nullptr;
        CHECK(uasset_package_decode_property_value_with_options(
                  duplicate_package.get(), &duplicate_range, 0U, &bad_options, &value, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              value == nullptr);
    }
}

void test_conversion(bool swapped) {
    const uasset_enum_schema state = make_schema(GStateMembers, 2U, 0U, 1U, 1U);
    const uasset_enum_schema wide = make_schema(GStateMembers, 2U, 0U, 4U, 0U);
    const uasset_enum_schema mygame = make_schema(GMyGameMembers, 1U, 0U, 1U, 1U);
    std::vector<std::uint8_t> payload{0xbb};
    append_tag(payload, swapped, N_PROP, enum_type(N_STATE), name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, byte_enum_type(N_STATE), name_value(N_RUNNING, swapped));
    append_tag(payload, swapped, N_PROP, leaf(N_INT), int_value(5U, swapped));
    append_tag(payload, swapped, N_PROP, leaf(N_INT), int_value(20U, swapped));
    append_tag(payload, swapped, N_PROP, byte_enum_type_qualified(N_MYGAME),
               name_value(N_RUNNING, swapped));
    append_terminator(payload, swapped);
    uasset_tagged_stream_range range{};
    payload.push_back(0xcc);
    Owner package = make_fixture(payload, swapped, range);
    if (package == nullptr) {
        return;
    }

    ResolverContext context;
    context.state = &state;
    context.mygame_state = &mygame;
    uasset_value_decode_options options = make_options(context);
    const uasset_value_type_desc int_destination = leaf_desc("IntProperty");
    const uasset_value_type_desc enum_children[2] = {leaf_desc("EState"),
                                                     leaf_desc("ByteProperty")};
    const uasset_value_type_desc enum_destination = with_desc("EnumProperty", enum_children, 2U);

    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 0U, &int_destination, &options, &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.kind == UASSET_NUMERIC_INT32 &&
              info.numeric.value.i32 == 5 && (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 1U, &int_destination, &options, &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 5);
        uasset_property_value_release(value);
        value = nullptr;
    }

    value = nullptr;
    CHECK(uasset_package_decode_property_value_as(package.get(), &range, 0U, &int_destination,
                                                  &value,
                                                  nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);

    CHECK(uasset_package_decode_property_value_as_with_options(package.get(), &range, 2U,
                                                               &enum_destination, &options, &value,
                                                               nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U &&
              info.numeric.kind == UASSET_NUMERIC_INT64 && info.numeric.value.i64 == 5 &&
              info.has_name_ref == 0U && uasset_property_value_diagnostic_count(value) == 0U);
        uasset_string name_text{};
        CHECK(uasset_property_value_get_name_text(value, 0U, &name_text, nullptr) == UASSET_OK &&
              name_text.length == 0U);
        uasset_string_release(&name_text);
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_as_with_options(package.get(), &range, 3U,
                                                               &enum_destination, &options, &value,
                                                               nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 9 &&
              diagnostic_contains(value, "fallback"));
        uasset_property_value_release(value);
        value = nullptr;
    }

    value = nullptr;
    CHECK(uasset_package_decode_property_value_as(package.get(), &range, 2U, &enum_destination,
                                                  &value,
                                                  nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);

    context.state = &wide;
    value = nullptr;
    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 2U, &enum_destination, &options, &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.state = &state;

    context.failure_status = UASSET_ERROR_SCHEMA_UNRESOLVED;
    value = nullptr;
    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 0U, &int_destination, &options, &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.failure_status = UASSET_OK;

    const uasset_value_type_desc flags_children[2] = {leaf_desc("EFlags"),
                                                      leaf_desc("ByteProperty")};
    const uasset_value_type_desc flags_destination = with_desc("EnumProperty", flags_children, 2U);
    value = nullptr;
    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 0U, &flags_destination, &options, &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    const uasset_value_type_desc int_children[2] = {leaf_desc("EState"), leaf_desc("IntProperty")};
    const uasset_value_type_desc int_enum_destination = with_desc("EnumProperty", int_children, 2U);
    value = nullptr;
    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 0U, &int_enum_destination, &options, &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);

    CHECK(uasset_package_decode_property_value_as_with_options(package.get(), &range, 0U,
                                                               &enum_destination, &options, &value,
                                                               nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && (info.flags & UASSET_VALUE_FLAG_CONVERTED) == 0U &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U && info.numeric.value.i64 == 5);
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(uasset_package_decode_property_value_as_with_options(
              package.get(), &range, 4U, &int_destination, &options, &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 5);
        uasset_property_value_release(value);
        value = nullptr;
    }
    const uasset_value_type_desc mygame_outer = leaf_desc("MyGame");
    const uasset_value_type_desc mygame_path = with_desc("EState", &mygame_outer, 1U);
    const uasset_value_type_desc mygame_children[2] = {mygame_path, leaf_desc("ByteProperty")};
    const uasset_value_type_desc mygame_destination =
        with_desc("EnumProperty", mygame_children, 2U);
    CHECK(uasset_package_decode_property_value_as_with_options(package.get(), &range, 2U,
                                                               &mygame_destination, &options,
                                                               &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM && info.numeric.value.i64 == 5);
        uasset_property_value_release(value);
        value = nullptr;
    }
}

void test_legacy_enum_resolution(bool swapped) {
    const uasset_enum_schema signed_wide = make_schema(GNegativeMembers, 1U, 0U, 4U, 0U);
    const uasset_enum_schema too_large = make_schema(GTooLargeMembers, 1U, 0U, 1U, 1U);
    std::vector<std::uint8_t> payload{0xbb};
    append_legacy_enum_tag(payload, swapped, N_PROP, N_STATE, name_value(N_RUNNING, swapped));
    append_terminator(payload, swapped);
    uasset_tagged_stream_range range{};
    payload.push_back(0xcc);
    Owner package = make_fixture(payload, swapped, range, 1011);
    if (package == nullptr) {
        return;
    }
    ResolverContext context;
    context.state = &signed_wide;
    uasset_value_decode_options options = make_options(context);
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 0U, nullptr,
                                                            &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.return_null = true;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 0U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    context.return_null = false;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 0U, &options,
                                                            &value, nullptr) == UASSET_OK);
    if (value != nullptr) {
        uasset_value_node_info info;
        CHECK(node_at(value, 0U, info));
        CHECK(info.kind == UASSET_VALUE_ENUM &&
              (info.flags & UASSET_VALUE_FLAG_ENUM_RESOLVED) != 0U &&
              info.name_ref.index == static_cast<std::int32_t>(N_RUNNING) &&
              info.numeric.kind == UASSET_NUMERIC_INT64 && info.numeric.value.i64 == -3);
        uasset_property_value_release(value);
        value = nullptr;
    }
    context.state = &too_large;
    CHECK(uasset_package_decode_property_value_with_options(package.get(), &range, 0U, &options,
                                                            &value, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          value == nullptr);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_decode_resolution(swapped);
        test_conversion(swapped);
        test_legacy_enum_resolution(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
