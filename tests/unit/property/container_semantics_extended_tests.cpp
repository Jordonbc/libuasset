#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* text, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, text);
        ++GFailures;
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped = false) {
    for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
        const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void fname(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped = false) {
    word(out, index, swapped);
    word(out, 0U, swapped);
}

struct Result {
    uasset_status status = UASSET_ERROR_INTERNAL;
    std::vector<std::uint8_t> bytes;
};

Result encode(const uasset_package* package, const uasset_typed_container_schema_step* schema,
              std::size_t schema_count, const uasset_typed_container_node* nodes,
              std::size_t node_count, std::uint8_t swapped) {
    Result result;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    result.status = uasset_encode_typed_container_value(package, schema, schema_count, nodes,
                                                    node_count, swapped, &data, &size, &error);
    if (result.status == UASSET_OK && data != nullptr) {
        result.bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

Result transform(const uasset_package* package, const uasset_typed_container_schema_step* schema,
                 std::size_t schema_count, const std::vector<std::uint8_t>& original,
                 std::uint32_t operation, std::uint32_t target, std::uint32_t position,
                 std::uint32_t flags, const uasset_typed_container_node* nodes, std::size_t node_count,
                 std::uint8_t swapped = 0U) {
    Result result;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    result.status = uasset_transform_typed_container_value(
        package, schema, schema_count, original.data(), original.size(), swapped, operation, target,
        position, flags, nodes, node_count, &data, &size, &error);
    if (result.status == UASSET_OK && data != nullptr) {
        result.bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

uasset_typed_container_node int_node(std::int32_t value) {
    uasset_typed_container_node node{};
    node.kind = UASSET_TYPED_CONTAINER_NUMERIC;
    node.value.numeric.kind = UASSET_NUMERIC_INT32;
    node.value.numeric.value.i32 = value;
    return node;
}

uasset_typed_container_node struct_node(const std::uint8_t* data, std::size_t size,
                                    const void* context = nullptr) {
    uasset_typed_container_node node{};
    node.kind = UASSET_TYPED_CONTAINER_STRUCT;
    node.value.structure.data = data;
    node.value.structure.size = size;
    node.value.structure.context = context;
    return node;
}

void test_legacy_optional() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package.get(), "Property", &index, nullptr) == UASSET_OK && index == 1U);
    CHECK(uasset_package_add_name(package.get(), "IntProperty", &index, nullptr) == UASSET_OK &&
          index == 2U);
    package->package.summary.versions.ue5 = 1011;
    package->package.summary.versions.ue4 = 522;

    uasset_typed_container_legacy_tag tag{};
    tag.property_name = {1U, 0};
    tag.type_name = {2U, 0};
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_OPTIONAL, 0U, UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG,
         "OptionalProperty", nullptr, &tag},
        {UASSET_TYPED_CONTAINER_NUMERIC, UASSET_NUMERIC_INT32, 0U, "IntProperty", nullptr, nullptr}};
    uasset_typed_container_node nodes[2]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_OPTIONAL;
    nodes[0].child_count = 1U;
    nodes[1] = int_node(42);

    std::vector<std::uint8_t> expected;
    word(expected, 1U);
    fname(expected, 1U);
    fname(expected, 2U);
    word(expected, 4U);
    word(expected, 0U);
    expected.push_back(0U); /* property GUID present byte */
    expected.push_back(0U); /* extension mask */
    word(expected, 42U);
    CHECK(expected.size() == 34U);
    Result encoded = encode(package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(encoded.status == UASSET_OK && encoded.bytes == expected);

    Result cleared = transform(package.get(), schema, 2U, expected,
                               UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET, 0U, 0U, 0U, nullptr, 0U);
    const std::vector<std::uint8_t> unset = {0U, 0U, 0U, 0U};
    CHECK(cleared.status == UASSET_OK && cleared.bytes == unset);

    nodes[1] = int_node(7);
    Result reset = transform(package.get(), schema, 2U, expected,
                             UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET, 0U, 0U, 0U, &nodes[1], 1U);
    std::vector<std::uint8_t> replaced = expected;
    replaced[30] = 7U;
    CHECK(reset.status == UASSET_OK && reset.bytes == replaced);

    /* Big-endian legacy option: package byte order must match the output order. */
    package->package.byte_swapped = true;
    nodes[1] = int_node(42);
    std::vector<std::uint8_t> big;
    word(big, 1U, true);
    fname(big, 1U, true);
    fname(big, 2U, true);
    word(big, 4U, true);
    word(big, 0U, true);
    big.push_back(0U);
    big.push_back(0U);
    word(big, 42U, true);
    Result encoded_big = encode(package.get(), schema, 2U, nodes, 2U, 1U);
    CHECK(encoded_big.status == UASSET_OK && encoded_big.bytes == big);
    Result cleared_big =
        transform(package.get(), schema, 2U, big, UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET, 0U, 0U,
                  0U, nullptr, 0U, 1U);
    const std::vector<std::uint8_t> unset_big = {0U, 0U, 0U, 0U};
    CHECK(cleared_big.status == UASSET_OK && cleared_big.bytes == unset_big);
}

int GDecodeCalls = 0;
int GEncodeCalls = 0;
const std::uint8_t GEncodedStruct[] = {0x5AU, 0xA5U};

uasset_status hook_decode(void*, const uasset_package*, std::uint8_t, const void*, const std::uint8_t* data,
                      std::size_t size, std::size_t* out_consumed, uasset_error*) {
    ++GDecodeCalls;
    if (size < 3U || data == nullptr)
        return UASSET_ERROR_MALFORMED_PROPERTY;
    *out_consumed = 3U;
    return UASSET_OK;
}

uasset_status hook_encode(void*, const uasset_package*, std::uint8_t, const void*, const void*,
                      const std::uint8_t** out_data, std::size_t* out_size, uasset_error*) {
    ++GEncodeCalls;
    *out_data = GEncodedStruct;
    *out_size = sizeof GEncodedStruct;
    return UASSET_OK;
}

void test_legacy_array_of_structs() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package.get(), "Property", &index, nullptr) == UASSET_OK && index == 1U);
    CHECK(uasset_package_add_name(package.get(), "StructProperty", &index, nullptr) == UASSET_OK &&
          index == 2U);
    CHECK(uasset_package_add_name(package.get(), "MyStruct", &index, nullptr) == UASSET_OK && index == 3U);
    package->package.summary.versions.ue5 = 1011;
    package->package.summary.versions.ue4 = 522;

    const uasset_typed_container_struct_codec codec{nullptr, nullptr, hook_decode, hook_encode};
    uasset_typed_container_legacy_tag tag{};
    tag.property_name = {1U, 0};
    tag.type_name = {2U, 0};
    tag.struct_name = {3U, 0};
    tag.has_struct_guid = 1U;
    tag.struct_guid_words[0] = 1U;
    tag.struct_guid_words[1] = 2U;
    tag.struct_guid_words[2] = 3U;
    tag.struct_guid_words[3] = 4U;
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_ARRAY, 0U, UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG, "ArrayProperty",
         nullptr, &tag},
        {UASSET_TYPED_CONTAINER_STRUCT, 0U, 0U, "StructProperty", &codec, nullptr}};
    const std::uint8_t first[] = {0xAAU, 0xBBU, 0xCCU};
    const std::uint8_t second[] = {0x11U, 0x22U, 0x33U};
    uasset_typed_container_node nodes[3]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_ARRAY;
    nodes[0].child_count = 2U;
    nodes[1] = struct_node(first, sizeof first);
    nodes[2] = struct_node(second, sizeof second);

    std::vector<std::uint8_t> expected;
    word(expected, 2U);
    fname(expected, 1U);
    fname(expected, 2U);
    word(expected, 6U);
    word(expected, 0U);
    fname(expected, 3U);
    for (std::uint32_t word_index = 1U; word_index <= 4U; ++word_index)
        word(expected, word_index);
    expected.push_back(0U);
    expected.push_back(0U);
    expected.insert(expected.end(), first, first + sizeof first);
    expected.insert(expected.end(), second, second + sizeof second);
    CHECK(expected.size() == 60U);
    Result encoded = encode(package.get(), schema, 2U, nodes, 3U, 0U);
    CHECK(encoded.status == UASSET_OK && encoded.bytes == expected);

    /* Insert between elements; unchanged elements keep exact bytes and tag size updates. */
    const std::uint8_t inserted[] = {0x77U, 0x88U, 0x99U};
    uasset_typed_container_node insert = struct_node(inserted, sizeof inserted);
    Result grown = transform(package.get(), schema, 2U, expected, UASSET_TYPED_CONTAINER_EDIT_INSERT,
                             0U, 1U, 0U, &insert, 1U);
    std::vector<std::uint8_t> expected_grown;
    word(expected_grown, 3U);
    fname(expected_grown, 1U);
    fname(expected_grown, 2U);
    word(expected_grown, 9U);
    word(expected_grown, 0U);
    fname(expected_grown, 3U);
    for (std::uint32_t word_index = 1U; word_index <= 4U; ++word_index)
        word(expected_grown, word_index);
    expected_grown.push_back(0U);
    expected_grown.push_back(0U);
    expected_grown.insert(expected_grown.end(), first, first + sizeof first);
    expected_grown.insert(expected_grown.end(), inserted, inserted + sizeof inserted);
    expected_grown.insert(expected_grown.end(), second, second + sizeof second);
    CHECK(grown.status == UASSET_OK && grown.bytes == expected_grown && GDecodeCalls == 2);

    /* Encoding uses the struct hook when a node omits explicit bytes. */
    uasset_typed_container_node hook_node[2]{};
    hook_node[0].kind = UASSET_TYPED_CONTAINER_ARRAY;
    hook_node[0].child_count = 1U;
    hook_node[1] = struct_node(nullptr, 0U, reinterpret_cast<const void*>(1));
    std::vector<std::uint8_t> hook_expected;
    word(hook_expected, 1U);
    fname(hook_expected, 1U);
    fname(hook_expected, 2U);
    word(hook_expected, 2U);
    word(hook_expected, 0U);
    fname(hook_expected, 3U);
    for (std::uint32_t word_index = 1U; word_index <= 4U; ++word_index)
        word(hook_expected, word_index);
    hook_expected.push_back(0U);
    hook_expected.push_back(0U);
    hook_expected.insert(hook_expected.end(), GEncodedStruct,
                         GEncodedStruct + sizeof GEncodedStruct);
    Result hook_result = encode(package.get(), schema, 2U, hook_node, 2U, 0U);
    CHECK(hook_result.status == UASSET_OK && hook_result.bytes == hook_expected);
    CHECK(GEncodeCalls == 1);
}

std::vector<std::uint8_t> build_map_export(std::size_t& script_end) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U); /* root control byte */
    fname(payload, 6U);    /* Data */
    fname(payload, 7U);    /* MapProperty */
    word(payload, 2U);     /* two type children */
    fname(payload, 8U);    /* IntProperty */
    word(payload, 0U);
    fname(payload, 9U); /* BoolProperty */
    word(payload, 0U);
    word(payload, 8U); /* empty map value size */
    payload.push_back(0U);
    payload.insert(payload.end(), 8U, 0U);
    fname(payload, 0U); /* None */
    script_end = payload.size();
    word(payload, 1U); /* lazy GUID marker */
    for (std::uint32_t index = 1U; index <= 4U; ++index)
        word(payload, index);
    return payload;
}

void test_package_edit_map_refusal() {
    constexpr std::uint32_t kAssetNameIndex = 5U;
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_map_export(script_end);
    PackageOwner source(uasset_package_create(nullptr), uasset_package_release);
    CHECK(source != nullptr);
    static const char* const names[] = {
        "None", "/Script/CoreUObject", "Package",     "Class",       "Object", "Asset",
        "Data", "MapProperty",         "IntProperty", "BoolProperty"};
    for (std::uint32_t index = 0U; index < 10U; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(source.get(), names[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package = {1U, 0};
    import.class_name = {2U, 0};
    import.object_name = {1U, 0};
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(source.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name = {3U, 0};
    import.outer_index = -1;
    import.object_name = {4U, 0};
    CHECK(uasset_package_add_import(source.get(), &import, &import_index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name = {kAssetNameIndex, 0};
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(source.get(), &entry, payload.data(), payload.size(), &export_index,
                                nullptr) == UASSET_OK);
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(uasset_package_write_memory(source.get(), nullptr, &written, &written_size, nullptr) ==
          UASSET_OK);
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_package* package = uasset_package_open_memory(written, written_size, &options, nullptr);
    source.reset();
    uasset_buffer_release(written);
    CHECK(package != nullptr);
    if (package == nullptr)
        return;
    PackageOwner owner(package, uasset_package_release);
    const uasset_tagged_stream_range range{
        .offset = 0U, .length = script_end, .export_index = 0U, .class_stream = 1U};
    uasset_typed_container_node insert[3]{};
    insert[0].kind = UASSET_TYPED_CONTAINER_MAP_PAIR;
    insert[0].child_count = 2U;
    insert[1] = int_node(1);
    insert[2].kind = UASSET_TYPED_CONTAINER_BOOL;
    insert[2].value.boolean = 1U;
    uasset_error error{};
    const uasset_status status = uasset_package_edit_container_value(owner.get(), &range, 0U, nullptr,
                                                             UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U,
                                                             0U, insert, 3U, &error);
    CHECK(status == UASSET_OK);
    std::vector<std::uint8_t> expected(payload.begin(), payload.begin() + 45);
    word(expected, 13U);
    expected.push_back(payload[49]);
    const std::uint8_t map_value[] = {0U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 1U};
    expected.insert(expected.end(), map_value, map_value + sizeof map_value);
    expected.insert(expected.end(), payload.begin() + 58, payload.end());
    const std::uint8_t* actual = nullptr;
    std::size_t actual_size = 0U;
    CHECK(uasset_package_get_export_payload(owner.get(), 0U, &actual, &actual_size, nullptr) == UASSET_OK);
    CHECK(actual_size == expected.size() && actual != nullptr &&
          std::memcmp(actual, expected.data(), expected.size()) == 0);
}

void test_soft_paths() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    libuasset::SoftObjectPath path;
    package->package.soft_object_paths.entries.push_back(path);
    package->package.summary.soft_object_paths_count = 1;
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_ARRAY, 0U, 0U, "ArrayProperty", nullptr, nullptr},
        {UASSET_TYPED_CONTAINER_SOFT_PATH, 0U, 0U, "SoftObjectProperty", nullptr, nullptr}};
    uasset_typed_container_node nodes[2]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_ARRAY;
    nodes[0].child_count = 1U;
    nodes[1].kind = UASSET_TYPED_CONTAINER_SOFT_PATH;
    nodes[1].value.soft_path.table_index = 0;
    const std::vector<std::uint8_t> expected = {1, 0, 0, 0, 0, 0, 0, 0};
    Result encoded = encode(package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(encoded.status == UASSET_OK && encoded.bytes == expected);

    uasset_typed_container_node insert{};
    insert.kind = UASSET_TYPED_CONTAINER_SOFT_PATH;
    insert.value.soft_path.table_index = 0;
    Result grown = transform(package.get(), schema, 2U, expected, UASSET_TYPED_CONTAINER_EDIT_INSERT,
                             0U, 1U, 0U, &insert, 1U);
    const std::vector<std::uint8_t> expected_grown = {2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(grown.status == UASSET_OK && grown.bytes == expected_grown);

    nodes[1].value.soft_path.table_index = 1;
    Result bad = encode(package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(bad.status == UASSET_ERROR_INVALID_ARGUMENT);

    /* A nonempty table requires a table index even for the inline sentinel value. */
    insert.value.soft_path.table_index = -1;
    nodes[1] = insert;
    Result missing_index = encode(package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(missing_index.status == UASSET_ERROR_INVALID_ARGUMENT);

    /* Inline paths without the required custom version are refused when no table exists. */
    PackageOwner inline_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(inline_package != nullptr);
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(inline_package.get(), "Pkg", &name_index, nullptr) == UASSET_OK &&
          name_index == 1U);
    CHECK(uasset_package_add_name(inline_package.get(), "Asset", &name_index, nullptr) == UASSET_OK &&
          name_index == 2U);
    nodes[0].kind = UASSET_TYPED_CONTAINER_ARRAY;
    nodes[0].child_count = 1U;
    insert.value.soft_path.table_index = -1;
    insert.value.soft_path.package_name = {1U, 0};
    insert.value.soft_path.asset_name = {2U, 0};
    insert.value.soft_path.sub_path = nullptr;
    insert.value.soft_path.sub_path_length = 0U;
    nodes[1] = insert;
    Result inline_result = encode(inline_package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(inline_result.status == UASSET_ERROR_UNSUPPORTED_VERSION);

    /* With the required modern/custom versions inline paths use two FNames and UTF-8. */
    inline_package->package.summary.custom_versions.set(
        libuasset::kFortniteMainBranchObjectVersionKey,
        libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    const std::uint8_t sub_path[] = {0x41U, 0x42U};
    insert.value.soft_path.sub_path = sub_path;
    insert.value.soft_path.sub_path_length = sizeof sub_path;
    nodes[1] = insert;
    std::vector<std::uint8_t> inline_expected;
    word(inline_expected, 1U);
    fname(inline_expected, 1U);
    fname(inline_expected, 2U);
    word(inline_expected, 2U);
    inline_expected.insert(inline_expected.end(), sub_path, sub_path + sizeof sub_path);
    Result inline_ok = encode(inline_package.get(), schema, 2U, nodes, 2U, 0U);
    CHECK(inline_ok.status == UASSET_OK && inline_ok.bytes == inline_expected);
    Result inline_cleared = transform(inline_package.get(), schema, 2U, inline_expected,
                                      UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U, nullptr, 0U);
    const std::vector<std::uint8_t> empty_array = {0U, 0U, 0U, 0U};
    CHECK(inline_cleared.status == UASSET_OK && inline_cleared.bytes == empty_array);
}

void test_legacy_bool_inner_tag_malformed_value() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package.get(), "Property", &index, nullptr) == UASSET_OK && index == 1U);
    CHECK(uasset_package_add_name(package.get(), "BoolProperty", &index, nullptr) == UASSET_OK &&
          index == 2U);
    package->package.summary.versions.ue5 = 1011;
    package->package.summary.versions.ue4 = 522;

    uasset_typed_container_legacy_tag tag{};
    tag.property_name = {1U, 0};
    tag.type_name = {2U, 0};
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_OPTIONAL, 0U, UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG,
         "OptionalProperty", nullptr, &tag},
        {UASSET_TYPED_CONTAINER_BOOL, 0U, 0U, "BoolProperty", nullptr, nullptr}};
    uasset_typed_container_node nodes[2]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_OPTIONAL;
    nodes[0].child_count = 1U;
    nodes[1].kind = UASSET_TYPED_CONTAINER_BOOL;
    nodes[1].value.boolean = 2U;

    std::uint8_t sentinel = 0x6BU;
    std::uint8_t* out = &sentinel;
    std::size_t size = 17U;
    uasset_error error{};
    const uasset_status status = uasset_encode_typed_container_value(package.get(), schema, 2U, nodes, 2U,
                                                             0U, &out, &size, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT &&
          std::strstr(error.message, "zero or one") != nullptr && out == &sentinel && size == 17U &&
          sentinel == 0x6BU);

    nodes[1].value.boolean = 1U;
    const Result valid = encode(package.get(), schema, 2U, nodes, 2U, 0U);
    std::vector<std::uint8_t> expected;
    word(expected, 1U);  /* Optional present bool32 */
    fname(expected, 1U); /* Property */
    fname(expected, 2U); /* BoolProperty */
    word(expected, 0U);  /* inner tag Size: bool value is in BoolVal, no value bytes */
    word(expected, 0U);  /* inner tag ArrayIndex */
    expected.push_back(1U);
    expected.push_back(0U);
    expected.push_back(0U);
    CHECK(valid.status == UASSET_OK && valid.bytes == expected);
}

} // namespace

int main() {
    test_legacy_optional();
    test_legacy_bool_inner_tag_malformed_value();
    test_legacy_array_of_structs();
    test_soft_paths();
    test_package_edit_map_refusal();
    return GFailures == 0 ? 0 : 1;
}
