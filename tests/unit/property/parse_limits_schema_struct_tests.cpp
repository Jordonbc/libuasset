// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/schema/class_schema.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_match.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using world_asset_fixture::make_class_package;
using world_asset_fixture::put32;
using world_asset_fixture::put_name;

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kUe5Version = 1018U;
constexpr std::uint32_t kClassDefaultObjectFlag = 0x10U;
constexpr std::uint32_t kBinaryOrNativeFlag = 0x08U;
constexpr std::uint32_t kSentinelIndex = 0x1234U;
constexpr std::uint32_t kScalarValueA = 11U;
constexpr std::uint32_t kScalarValueB = 22U;
constexpr std::uint32_t kImmutableTagField = 5U;
constexpr std::uint32_t kImmutableTagType = 6U;
constexpr std::uint32_t kImmutableValueBytes = 8U;
constexpr std::size_t kClassPayloadBytes = 8U;
constexpr std::size_t kSchemaProperties = 0U;
constexpr std::uint32_t kSchemaWireBytes = 4U;
constexpr std::size_t kNoneNameBytes = 8U;
constexpr std::uint32_t kMapEntryCount = 2U;

void test_class_schema_limits() {
    std::vector<std::uint8_t> payload;
    put32(payload, kScalarValueA);
    put32(payload, kScalarValueB);
    CHECK(payload.size() == kClassPayloadBytes);
    world_asset_fixture::PackageOwner package =
        make_class_package("/Script/MyGame", "MyClass", payload, 0);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    libuasset::ExportEntry& entry = package->package.exports.entries()[0];
    entry.object_flags = kClassDefaultObjectFlag;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = 0;

    uasset_class_schema_registry* registry = uasset_class_schema_registry_create(nullptr);
    CHECK(registry != nullptr);
    if (registry == nullptr) {
        return;
    }
    const uasset_class_layout_field fields[2] = {{"A", UASSET_CLASS_FIELD_UINT32, 1U, nullptr},
                                                 {"B", UASSET_CLASS_FIELD_UINT32, 1U, nullptr}};
    CHECK(uasset_class_schema_registry_register_layout(registry, "two-fields", fields, 2U,
                                                       nullptr) == UASSET_OK);
    uasset_class_layout_registration registration{};
    registration.struct_size = sizeof(registration);
    registration.class_path = "/Script/MyGame.MyClass";
    registration.layout_name = "two-fields";
    CHECK(uasset_class_schema_registry_register_class(registry, &registration, nullptr) ==
          UASSET_OK);

    package->package.limits.max_value_nodes = 1U;
    uasset_class_object_decode* decoded = reinterpret_cast<uasset_class_object_decode*>(0x1);
    const uasset_class_object_decode* sentinel = decoded;
    uasset_error error{};
    CHECK(uasset_package_decode_class_layout(package.get(), registry, 0U, &decoded, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(decoded == sentinel);
    CHECK(std::strcmp(error.section, "class-schema") == 0);

    package->package.limits.max_value_nodes = 2U;
    CHECK(uasset_package_decode_class_layout(package.get(), registry, 0U, &decoded, &error) ==
          UASSET_OK);
    CHECK(decoded != nullptr && decoded != sentinel);
    if (decoded != nullptr && decoded != sentinel) {
        uasset_class_object_decode_info info{};
        CHECK(uasset_class_object_decode_get_info(decoded, &info, nullptr) == UASSET_OK);
        CHECK(info.field_count == 2U);
    }
    if (decoded != nullptr && decoded != sentinel) {
        uasset_class_object_decode_release(decoded);
    }
    uasset_class_schema_registry_release(registry);
}

void test_tagged_struct_writer_limits() {
    world_asset_fixture::PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    CHECK(owner != nullptr);
    if (owner == nullptr) {
        return;
    }
    const char* const names[4] = {"None", "A", "B", "IntProperty"};
    std::uint32_t name_index = 0U;
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        CHECK(uasset_package_add_name(owner.get(), names[index], &name_index, nullptr) ==
                  UASSET_OK &&
              name_index == index);
    }
    owner->package.summary.versions.ue5 = kUe5Version;
    uasset_tagged_struct_field fields[2]{};
    fields[0].name = {1, 0};
    fields[0].type_name = {3, 0};
    fields[0].kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
    fields[0].value.numeric.kind = UASSET_NUMERIC_INT32;
    fields[0].value.numeric.value.i32 = static_cast<std::int32_t>(kScalarValueA);
    fields[1].name = {2, 0};
    fields[1].type_name = {3, 0};
    fields[1].kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
    fields[1].value.numeric.kind = UASSET_NUMERIC_INT32;
    fields[1].value.numeric.value.i32 = static_cast<std::int32_t>(kScalarValueB);

    owner->package.limits.max_value_nodes = 1U;
    std::uint8_t* data = reinterpret_cast<std::uint8_t*>(static_cast<std::uintptr_t>(0x1));
    std::size_t size = kSentinelIndex;
    std::uint8_t* const data_sentinel = data;
    const std::size_t size_sentinel = size;
    CHECK(uasset_package_encode_tagged_struct_value(owner.get(), {0, 0}, fields, 2U, &data, &size,
                                                    nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == data_sentinel && size == size_sentinel);

    owner->package.limits.max_value_nodes = 2U;
    CHECK(uasset_package_encode_tagged_struct_value(owner.get(), {0, 0}, fields, 2U, &data, &size,
                                                    nullptr) == UASSET_OK);
    CHECK(data != nullptr && size > 0U);
    if (data != nullptr) {
        uasset_buffer_release(data);
    }
}

void test_immutable_struct_limits() {
    std::vector<std::uint8_t> tags;
    put_name(tags, kImmutableTagField);
    put_name(tags, kImmutableTagType);
    put32(tags, 1U);
    put_name(tags, kImmutableTagType + 1U);
    put32(tags, 0U);
    put32(tags, kImmutableValueBytes);
    tags.push_back(kBinaryOrNativeFlag);
    put32(tags, kScalarValueA);
    put32(tags, kScalarValueB);
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        world_asset_fixture::build_payload(tags, {}, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/Engine", "Asset", payload, static_cast<std::int64_t>(script_end),
        {"Field", "StructProperty", "MyStruct", "IntProperty"});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;

    const uasset_value_type_desc int_type{
        sizeof(uasset_value_type_desc), "IntProperty", 0U, nullptr, 0U, {0U, 0U, 0U}};
    const uasset_struct_field_desc fields[2] = {
        {sizeof(uasset_struct_field_desc), 1U, "A", &int_type, nullptr, 0U, 0U},
        {sizeof(uasset_struct_field_desc), 1U, "B", &int_type, nullptr, 0U, 0U}};
    const uasset_tagged_stream_range range{0U, static_cast<std::uint64_t>(script_end), 0U, 1U};

    package->package.limits.max_type_tree_nodes = 1U;
    uasset_property_value* value = reinterpret_cast<uasset_property_value*>(0x1);
    uasset_property_value* const sentinel = value;
    uasset_error error{};
    CHECK(uasset_package_decode_immutable_struct_value(package.get(), &range, 0U, fields, 2U,
                                                       &value,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(value == sentinel);
    CHECK(std::strcmp(error.section, "struct-decode") == 0);

    package->package.limits.max_type_tree_nodes = 2U;
    CHECK(uasset_package_decode_immutable_struct_value(package.get(), &range, 0U, fields, 2U,
                                                       &value, &error) == UASSET_OK);
    CHECK(value != nullptr && value != sentinel);
    if (value != nullptr && value != sentinel) {
        uasset_property_value_release(value);
    }
}

void test_schema_match_struct_map_limits() {
    std::vector<std::uint8_t> stream;
    put_name(stream, 0, 0);
    CHECK(stream.size() == kNoneNameBytes);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/MyGame", "Asset", stream, static_cast<std::int64_t>(stream.size()));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    std::vector<std::uint8_t> schema_wire;
    put32(schema_wire, kSchemaProperties);
    CHECK(schema_wire.size() == kSchemaWireBytes);
    uasset_schema_list* schema = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(package.get(), schema_wire.data(), schema_wire.size(),
                                            1U, &schema, &consumed, &error) == UASSET_OK);
    CHECK(schema != nullptr);
    if (schema == nullptr) {
        return;
    }
    const uasset_tagged_stream_range range{0U, static_cast<std::uint64_t>(stream.size()), 0U, 0U};
    uasset_schema_match_report* report = reinterpret_cast<uasset_schema_match_report*>(0x1);
    uasset_schema_match_report* const sentinel = report;
    CHECK(uasset_package_match_schema_properties(package.get(), schema, &range, &report, &error) ==
          UASSET_OK);
    CHECK(report != nullptr && report != sentinel);
    if (report != nullptr && report != sentinel) {
        CHECK(uasset_schema_match_report_tag_count(report) == 0U);
        uasset_schema_match_report_release(report);
    }

    package->package.limits.max_section_entries = 1U;
    report = sentinel;
    const uasset_schema_match_struct_map_entry entries[kMapEntryCount] = {};
    CHECK(uasset_package_match_schema_properties_with_struct_map(
              package.get(), schema, &range, entries, kMapEntryCount, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel);
    CHECK(std::strcmp(error.section, "schema-match") == 0);
    uasset_schema_list_release(schema);
}

} // namespace

int main() {
    test_class_schema_limits();
    test_tagged_struct_writer_limits();
    test_immutable_struct_limits();
    test_schema_match_struct_map_limits();
    return GFailures ? 1 : 0;
}
