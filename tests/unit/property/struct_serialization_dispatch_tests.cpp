// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/struct_serialization.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_INT_PROPERTY,
    N_VECTOR,
    N_TRANSFORM,
    N_MY_STRUCT,
    N_GAME_SCRIPT,
    N_GUID_NAME,
    N_PROP0,
    N_PROP1,
    N_PROP2,
    N_PROP3,
    N_PROP4,
    N_PROP5,
    N_PROP6,
    N_PROP7,
    N_PROP8,
    N_PROP9,
    N_PROP10,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",           "/Script/CoreUObject",
                                          "Package",        "Class",
                                          "Object",         "Asset",
                                          "StructProperty", "IntProperty",
                                          "Vector",         "Transform",
                                          "MyStruct",       "/Script/Game",
                                          "GuidName",       "Prop0",
                                          "Prop1",          "Prop2",
                                          "Prop3",          "Prop4",
                                          "Prop5",          "Prop6",
                                          "Prop7",          "Prop8",
                                          "Prop9",          "Prop10"};

constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GLegacyUe5 = 1011U;
constexpr std::uint32_t GCurrentUe4 = 522U;
constexpr std::uint32_t GPreNativeUe4 = libuasset::ue4_version::kNativeImmutableStructs - 1U;
constexpr std::uint32_t GNativeUe4 = libuasset::ue4_version::kNativeImmutableStructs;
constexpr std::uint32_t GWordBytes = 4U;
constexpr std::uint32_t GGuidWordCount = 4U;
constexpr std::uint8_t GNativeFlag = 0x08U;
constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::uint8_t GUnknownFlag = 0x40U;
constexpr std::size_t GVectorNativeBytes = 24U;
constexpr std::size_t GNestedBytes = 8U;
constexpr std::size_t GSmallValueBytes = 4U;
constexpr std::uint32_t GInvalidModeSentinel = 999U;
constexpr std::uint32_t GInvalidSizeSentinel = 777U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < GWordBytes; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_guid_zero(std::vector<std::uint8_t>& out, bool swapped) {
    for (std::uint32_t index = 0U; index < GGuidWordCount; ++index) {
        put_word(out, 0U, swapped);
    }
}

void put_modern_struct_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t struct_name, bool core_owner,
                           bool custom_owner, bool has_guid, std::uint32_t guid_name,
                           std::uint8_t flags, std::uint32_t declared_size,
                           const std::vector<std::uint8_t>& value) {
    put_name(out, property_name, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, has_guid ? 2U : 1U, swapped);
    put_name(out, struct_name, swapped);
    put_word(out, (core_owner || custom_owner) ? 1U : 0U, swapped);
    if (core_owner) {
        put_name(out, N_CORE, swapped);
        put_word(out, 0U, swapped);
    } else if (custom_owner) {
        put_name(out, N_GAME_SCRIPT, swapped);
        put_word(out, 0U, swapped);
    }
    if (has_guid) {
        put_name(out, guid_name, swapped);
        put_word(out, 0U, swapped);
    }
    put_word(out, declared_size, swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_modern_scalar_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name) {
    put_name(out, property_name, swapped);
    put_name(out, N_INT_PROPERTY, swapped);
    put_word(out, 0U, swapped);
    put_word(out, GSmallValueBytes, swapped);
    out.push_back(0U);
    for (std::size_t index = 0U; index < GSmallValueBytes; ++index) {
        out.push_back(0U);
    }
}

void put_legacy_struct_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t struct_name,
                           std::uint32_t declared_size, const std::vector<std::uint8_t>& value,
                           std::uint32_t ue4_version = GCurrentUe4) {
    put_name(out, property_name, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, declared_size, swapped);
    put_word(out, 0U, swapped); /* ArrayIndex */
    put_name(out, struct_name, swapped);
    if (ue4_version >=
        static_cast<std::uint32_t>(libuasset::ue4_version::kStructGuidInPropertyTag)) {
        put_guid_zero(out, swapped);
    }
    if (ue4_version >= static_cast<std::uint32_t>(libuasset::ue4_version::kPropertyGuidInTag)) {
        out.push_back(0U); /* HasPropertyGuid */
    }
    out.push_back(0U); /* extension mask */
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped, std::uint32_t ue5_version,
                     std::uint32_t ue4_version = GCurrentUe4) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) !=
            UASSET_OK) {
            return Fixture{};
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(ue4_version);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

uasset_status classify(const Fixture& fixture, std::uint32_t ordinal, std::uint8_t caller_immutable,
                       uasset_struct_serialization_info& out, uasset_error& error) {
    std::memset(&error, 0, sizeof(error));
    return uasset_package_classify_struct_property(fixture.owner.get(), &fixture.range, ordinal,
                                                   caller_immutable, &out, &error);
}

std::vector<std::uint8_t> value_bytes(std::size_t count, std::uint8_t seed) {
    return std::vector<std::uint8_t>(count, seed);
}

void test_modern_classification(bool swapped) {
    std::vector<std::uint8_t> stream;
    const std::vector<std::uint8_t> native_value = value_bytes(GVectorNativeBytes, 0x11U);
    const std::vector<std::uint8_t> nested_value = value_bytes(GNestedBytes, 0x00U);
    const std::vector<std::uint8_t> small_value = value_bytes(GSmallValueBytes, 0x22U);

    put_modern_struct_tag(stream, swapped, N_PROP0, N_VECTOR, true, false, false, N_NONE,
                          GNativeFlag, static_cast<std::uint32_t>(native_value.size()),
                          native_value);
    put_modern_struct_tag(stream, swapped, N_PROP1, N_VECTOR, true, false, false, N_NONE, 0U,
                          static_cast<std::uint32_t>(nested_value.size()), nested_value);
    put_modern_struct_tag(stream, swapped, N_PROP2, N_MY_STRUCT, false, true, false, N_NONE,
                          GNativeFlag, static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP3, N_MY_STRUCT, false, true, false, N_NONE, 0U,
                          static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP4, N_TRANSFORM, true, false, false, N_NONE, 0U,
                          static_cast<std::uint32_t>(nested_value.size()), nested_value);
    put_modern_struct_tag(stream, swapped, N_PROP5, N_TRANSFORM, true, false, false, N_NONE,
                          GNativeFlag, static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP6, N_VECTOR, true, false, false, N_NONE,
                          GNativeFlag, static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP7, N_MY_STRUCT, false, true, true, N_GUID_NAME,
                          GNativeFlag, static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP8, N_MY_STRUCT, false, true, false, N_NONE,
                          static_cast<std::uint8_t>(GNativeFlag | GUnknownFlag),
                          static_cast<std::uint32_t>(small_value.size()), small_value);
    put_modern_struct_tag(stream, swapped, N_PROP9, N_VECTOR, true, false, false, N_NONE,
                          static_cast<std::uint8_t>(GNativeFlag | GSkippedFlag), 0U, {});
    put_modern_scalar_tag(stream, swapped, N_PROP10);
    put_terminator(stream, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);

    uasset_struct_serialization_info info;
    uasset_error error;
    std::memset(&info, 0, sizeof(info));

    CHECK(classify(fixture, 0U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.has_struct_name == 1U && info.struct_name.index == static_cast<int32_t>(N_VECTOR));
    CHECK(info.has_modern_guid == 0U);
    CHECK(info.has_legacy_struct_guid == 0U);
    CHECK(info.has_value_bytes == 1U && info.value_size == GVectorNativeBytes);
    CHECK(info.value_offset == info.tag_offset + info.tag_size);
    CHECK(info.declared_size == static_cast<int32_t>(GVectorNativeBytes));
    CHECK(info.modern == 1U);
    CHECK(info.tag_flags == GNativeFlag);
    CHECK(info.has_binary_or_native_serialize == 1U);
    CHECK(info.has_unknown_flags == 0U && info.skipped_serialize == 0U);
    CHECK(info.core_stock_identity == 1U);
    CHECK(info.known_native_serializer == 1U && info.known_tagged_only == 0U);
    CHECK(info.immutable_schema_gate_open == 1U);
    CHECK(info.schema_required == 0U && info.selected_from_caller_schema == 0U);

    CHECK(classify(fixture, 1U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_TAGGED);
    CHECK(info.known_native_serializer == 1U);
    CHECK(info.has_binary_or_native_serialize == 0U);
    CHECK(info.immutable_schema_gate_open == 0U);
    CHECK(info.schema_required == 0U && info.selected_from_caller_schema == 0U);

    CHECK(classify(fixture, 2U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY);
    CHECK(info.core_stock_identity == 0U);
    CHECK(info.known_native_serializer == 0U && info.known_tagged_only == 0U);
    CHECK(info.has_binary_or_native_serialize == 1U);
    CHECK(info.immutable_schema_gate_open == 1U);
    CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 0U);

    CHECK(classify(fixture, 2U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_BINARY);
    CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 1U);

    CHECK(classify(fixture, 3U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_TAGGED);
    CHECK(info.immutable_schema_gate_open == 0U);
    CHECK(info.schema_required == 0U && info.selected_from_caller_schema == 0U);

    CHECK(classify(fixture, 4U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_TAGGED);
    CHECK(info.core_stock_identity == 1U && info.known_tagged_only == 1U);
    CHECK(info.known_native_serializer == 0U);

    CHECK(classify(fixture, 5U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY);
    CHECK(info.known_tagged_only == 1U);
    CHECK(classify(fixture, 5U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_BINARY);

    CHECK(classify(fixture, 6U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.core_stock_identity == 1U && info.known_native_serializer == 1U);

    CHECK(classify(fixture, 7U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY);
    CHECK(info.has_modern_guid == 1U);
    CHECK(info.modern_guid_name.index == static_cast<int32_t>(N_GUID_NAME));
    CHECK(info.struct_name.index == static_cast<int32_t>(N_MY_STRUCT));

    CHECK(classify(fixture, 8U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_UNKNOWN);
    CHECK(info.has_unknown_flags == 1U);
    CHECK(info.has_binary_or_native_serialize == 1U);
    CHECK(info.schema_required == 1U);

    CHECK(classify(fixture, 9U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.skipped_serialize == 1U && info.has_value_bytes == 0U);
    CHECK(info.value_offset == 0U && info.value_size == 0U);
    CHECK(info.declared_size == 0);

    std::memset(&info, 0, sizeof(info));
    info.mode = GInvalidModeSentinel;
    info.struct_size = GInvalidSizeSentinel;
    CHECK(uasset_package_classify_struct_property(fixture.owner.get(), &fixture.range, 10U, 0U,
                                                  &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(info.mode == GInvalidModeSentinel && info.struct_size == GInvalidSizeSentinel);
    CHECK(classify(fixture, 11U, 0U, info, error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(classify(fixture, 12U, 0U, info, error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(classify(fixture, 0U, 0U, info, error) == UASSET_OK);

    uasset_struct_serialization_info unchanged;
    std::memset(&unchanged, 0, sizeof(unchanged));
    unchanged.mode = GInvalidModeSentinel;
    unchanged.struct_size = GInvalidSizeSentinel;
    CHECK(uasset_package_classify_struct_property(nullptr, &fixture.range, 0U, 0U, &unchanged,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged.mode == GInvalidModeSentinel && unchanged.struct_size == GInvalidSizeSentinel);
    CHECK(uasset_package_classify_struct_property(fixture.owner.get(), nullptr, 0U, 0U, &unchanged,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_struct_property(fixture.owner.get(), &fixture.range, 0U, 0U,
                                                  nullptr,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_stream_range invalid_range = fixture.range;
    invalid_range.export_index = 99U;
    CHECK(uasset_package_classify_struct_property(fixture.owner.get(), &invalid_range, 0U, 0U,
                                                  &unchanged,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged.mode == GInvalidModeSentinel);
}

void test_legacy_classification(bool swapped) {
    std::vector<std::uint8_t> stream;
    const std::vector<std::uint8_t> native_value = value_bytes(GVectorNativeBytes, 0x31U);
    const std::vector<std::uint8_t> nested_value = value_bytes(GNestedBytes, 0x00U);
    const std::vector<std::uint8_t> small_value = value_bytes(GSmallValueBytes, 0x42U);

    put_legacy_struct_tag(stream, swapped, N_PROP0, N_VECTOR,
                          static_cast<std::uint32_t>(native_value.size()), native_value);
    put_legacy_struct_tag(stream, swapped, N_PROP1, N_TRANSFORM,
                          static_cast<std::uint32_t>(nested_value.size()), nested_value);
    put_legacy_struct_tag(stream, swapped, N_PROP2, N_MY_STRUCT,
                          static_cast<std::uint32_t>(small_value.size()), small_value);
    put_legacy_struct_tag(stream, swapped, N_PROP3, N_VECTOR,
                          static_cast<std::uint32_t>(native_value.size()), native_value);
    put_terminator(stream, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GLegacyUe5);
    CHECK(fixture.owner != nullptr);

    uasset_struct_serialization_info info;
    uasset_error error;
    std::memset(&info, 0, sizeof(info));

    CHECK(classify(fixture, 0U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.modern == 0U && info.tag_flags == 0U);
    CHECK(info.has_legacy_struct_guid == 1U);
    CHECK(info.has_modern_guid == 0U);
    CHECK(info.core_stock_identity == 1U && info.known_native_serializer == 1U);
    CHECK(info.immutable_schema_gate_open == 1U);
    CHECK(info.schema_required == 0U && info.selected_from_caller_schema == 0U);
    CHECK(info.struct_name.index == static_cast<int32_t>(N_VECTOR));

    CHECK(classify(fixture, 1U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_TAGGED);
    CHECK(info.known_tagged_only == 1U && info.known_native_serializer == 0U);

    CHECK(classify(fixture, 2U, 0U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_UNKNOWN);
    CHECK(info.core_stock_identity == 1U);
    CHECK(info.known_native_serializer == 0U && info.known_tagged_only == 0U);
    CHECK(info.immutable_schema_gate_open == 1U);
    CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 0U);

    CHECK(classify(fixture, 2U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_BINARY);
    CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 1U);

    CHECK(classify(fixture, 3U, 1U, info, error) == UASSET_OK);
    CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
    CHECK(info.selected_from_caller_schema == 0U);
}

void test_missing_modern_struct_child() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_name(stream, N_PROP0, swapped);
    put_name(stream, N_STRUCT_PROPERTY, swapped);
    put_word(stream, 0U, swapped); /* Root type has no struct path child. */
    put_word(stream, 0U, swapped); /* Size. */
    stream.push_back(0U);          /* Flags. */
    put_terminator(stream, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
    if (fixture.owner == nullptr) {
        CHECK(fixture.owner != nullptr);
        return;
    }
    uasset_struct_serialization_info info;
    uasset_error error;
    CHECK(classify(fixture, 0U, 0U, info, error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
}

void test_native_serializer_version_gate(bool swapped) {
    const std::vector<std::uint8_t> native_value = value_bytes(GVectorNativeBytes, 0x51U);
    uasset_struct_serialization_info info;
    uasset_error error;

    std::vector<std::uint8_t> legacy_stream;
    put_legacy_struct_tag(legacy_stream, swapped, N_PROP0, N_VECTOR,
                          static_cast<std::uint32_t>(native_value.size()), native_value,
                          GPreNativeUe4);
    put_terminator(legacy_stream, swapped);
    Fixture legacy_pre = make_fixture(std::move(legacy_stream), swapped, GLegacyUe5, GPreNativeUe4);
    CHECK(legacy_pre.owner != nullptr);
    if (legacy_pre.owner != nullptr) {
        std::memset(&info, 0, sizeof(info));
        CHECK(classify(legacy_pre, 0U, 0U, info, error) == UASSET_OK);
        CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_UNKNOWN);
        CHECK(info.core_stock_identity == 1U);
        CHECK(info.known_native_serializer == 0U && info.known_tagged_only == 0U);
        CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 0U);
        CHECK(info.immutable_schema_gate_open == 1U);
        CHECK(classify(legacy_pre, 0U, 1U, info, error) == UASSET_OK);
        CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_BINARY);
        CHECK(info.schema_required == 1U && info.selected_from_caller_schema == 1U);
    }

    std::vector<std::uint8_t> legacy_native_stream;
    put_legacy_struct_tag(legacy_native_stream, swapped, N_PROP0, N_VECTOR,
                          static_cast<std::uint32_t>(native_value.size()), native_value,
                          GNativeUe4);
    put_terminator(legacy_native_stream, swapped);
    Fixture legacy_native =
        make_fixture(std::move(legacy_native_stream), swapped, GLegacyUe5, GNativeUe4);
    CHECK(legacy_native.owner != nullptr);
    if (legacy_native.owner != nullptr) {
        std::memset(&info, 0, sizeof(info));
        CHECK(classify(legacy_native, 0U, 0U, info, error) == UASSET_OK);
        CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
        CHECK(info.core_stock_identity == 1U && info.known_native_serializer == 1U);
        CHECK(info.schema_required == 0U && info.selected_from_caller_schema == 0U);
    }

    std::vector<std::uint8_t> modern_stream;
    put_modern_struct_tag(modern_stream, swapped, N_PROP0, N_VECTOR, true, false, false, N_NONE,
                          GNativeFlag, static_cast<std::uint32_t>(native_value.size()),
                          native_value);
    put_terminator(modern_stream, swapped);
    Fixture modern_pre = make_fixture(modern_stream, swapped, GModernUe5, GPreNativeUe4);
    CHECK(modern_pre.owner != nullptr);
    if (modern_pre.owner != nullptr) {
        std::memset(&info, 0, sizeof(info));
        CHECK(classify(modern_pre, 0U, 0U, info, error) == UASSET_OK);
        CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY);
        CHECK(info.known_native_serializer == 0U && info.schema_required == 1U);
        CHECK(info.has_binary_or_native_serialize == 1U);
    }
    Fixture modern_native = make_fixture(modern_stream, swapped, GModernUe5, GNativeUe4);
    CHECK(modern_native.owner != nullptr);
    if (modern_native.owner != nullptr) {
        std::memset(&info, 0, sizeof(info));
        CHECK(classify(modern_native, 0U, 0U, info, error) == UASSET_OK);
        CHECK(info.mode == UASSET_STRUCT_SERIALIZATION_NATIVE);
        CHECK(info.core_stock_identity == 1U && info.known_native_serializer == 1U);
        CHECK(info.schema_required == 0U);
    }
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_modern_classification(false);
    test_modern_classification(true);
    test_legacy_classification(false);
    test_legacy_classification(true);
    test_missing_modern_struct_child();
    test_native_serializer_version_gate(false);
    test_native_serializer_version_gate(true);
    return GFailures == 0 ? 0 : 1;
}
