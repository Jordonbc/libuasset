// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};

enum TestName : uint32_t {
    N_NONE = 0,
    N_INT_PROPERTY,
    N_BOOL_PROPERTY,
    N_ARRAY_PROPERTY,
    N_ENUM_PROPERTY,
    N_FIELDPATH_PROPERTY,
    N_VERSE_CLASS_PROPERTY,
    N_FIELD_A,
    N_FIELD_B,
    N_KEY_ONE,
    N_REP_NOTIFY,
    N_FIELD_CLASS,
    N_INNER_FIELD,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {
    "None",
    "IntProperty",
    "BoolProperty",
    "ArrayProperty",
    "EnumProperty",
    "FieldPathProperty",
    "VerseClassProperty",
    "FieldA",
    "FieldB",
    "KeyOne",
    "RepNotify",
    "FieldClass",
    "InnerField",
};

/** Independent wire builder mirroring the schema-list format. */
struct Wire {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }
    void u16(std::uint16_t value) {
        put(value, 2U);
    }
    void u32(std::uint32_t value) {
        put(value, 4U);
    }
    void u64(std::uint64_t value) {
        put(value, 8U);
    }
    void put(std::uint64_t value, std::size_t width) {
        for (std::size_t index = 0U; index < width; ++index) {
            const std::size_t shift = swapped ? (width - 1U - index) * 8U : index * 8U;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }
    void name(std::uint32_t index, std::int32_t number = 0) {
        u32(index);
        u32(static_cast<std::uint32_t>(number));
    }
    void fstring(const char* text) {
        const std::size_t length = std::strlen(text);
        u32(static_cast<std::uint32_t>(length + 1U));
        for (std::size_t index = 0U; index <= length; ++index) {
            u8(static_cast<std::uint8_t>(text[index]));
        }
    }
    void ffield(std::uint32_t name_index, std::uint32_t flags, std::uint32_t metadata_present) {
        name(name_index);
        u32(flags);
        u32(metadata_present);
    }
    void fproperty(std::int32_t array_dim, std::int32_t element_size, std::uint64_t flags,
                   std::uint16_t rep_index, std::uint32_t notify, std::uint8_t condition) {
        u32(static_cast<std::uint32_t>(array_dim));
        u32(static_cast<std::uint32_t>(element_size));
        u64(flags);
        u16(rep_index);
        name(notify);
        u8(condition);
    }
};

PackageOwner make_package(bool swapped, std::int32_t core_version = -1) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    for (uint32_t index = 1U; index < N_NAME_COUNT; ++index) {
        uint32_t out_index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &out_index, nullptr) ==
                  UASSET_OK &&
              out_index == index);
    }
    for (uint32_t index = 0U; index < 2U; ++index) {
        uasset_import_info import{};
        import.class_package.index = N_FIELD_A;
        import.class_name.index = N_FIELD_A;
        import.object_name.index = N_FIELD_A;
        import.outer_index = 0;
        uint32_t out_index = 0U;
        CHECK(uasset_package_add_import(package.get(), &import, &out_index, nullptr) == UASSET_OK);
    }
    if (core_version >= 0 && uasset_package_declare_custom_version(
                                 package.get(), GCoreKey, core_version, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info info{};
    info.class_index = -1;
    info.object_name.index = N_FIELD_A;
    info.first_export_dependency = -1;
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &info, nullptr, 0U, &export_index, nullptr) ==
          UASSET_OK);
    package->package.byte_swapped = swapped;
    return package;
}

std::vector<std::uint8_t> encode_ok(const uasset_package* package, const uasset_schema_list* list) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    CHECK(uasset_package_encode_schema_list(package, list, 1U, &data, &size, &error) == UASSET_OK);
    std::vector<std::uint8_t> result;
    if (data != nullptr) {
        result.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

void round_trip(const uasset_package* package, const Wire& wire) {
    uasset_schema_list* list = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(package, wire.bytes.data(), wire.bytes.size(), 1U,
                                            &list, &consumed, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(list != nullptr && consumed == wire.bytes.size());
    if (list == nullptr) {
        return;
    }
    CHECK(encode_ok(package, list) == wire.bytes);
    uasset_schema_list_release(list);
}

void exact_bytes_and_tail(bool swapped) {
    PackageOwner package = make_package(swapped);
    Wire wire;
    wire.swapped = swapped;
    wire.u32(5U);
    // IntProperty with one metadata pair.
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_FIELD_A, 0x01020304U, 1U);
    wire.u32(1U);
    wire.name(N_KEY_ONE);
    wire.fstring("first");
    wire.fproperty(2, 4, 0x1122334455667788ULL, 0x1234U, N_REP_NOTIFY, 9U);
    // BoolProperty with its six-byte layout block.
    wire.name(N_BOOL_PROPERTY);
    wire.ffield(N_FIELD_B, 0U, 0U);
    wire.fproperty(1, 1, 0U, 0U, N_NONE, 0U);
    wire.u8(1U);
    wire.u8(2U);
    wire.u8(3U);
    wire.u8(4U);
    wire.u8(1U);
    wire.u8(1U);
    // FieldPathProperty trailing PropertyClass FName.
    wire.name(N_FIELDPATH_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.name(N_FIELD_CLASS);
    // VerseClassProperty class refs and boolean flags.
    wire.name(N_VERSE_CLASS_PROPERTY);
    wire.ffield(N_FIELD_B, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.u32(1U);
    wire.u32(static_cast<std::uint32_t>(-2));
    wire.u32(1U);
    wire.u32(0U);
    // ArrayProperty with nested EnumProperty carrying an underlying field.
    wire.name(N_ARRAY_PROPERTY);
    wire.ffield(N_FIELD_B, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.name(N_ENUM_PROPERTY);
    wire.ffield(N_INNER_FIELD, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    wire.u32(0U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    round_trip(package.get(), wire);

    // Trailing bytes remain unconsumed and are not echoed by encode.
    Wire trailing = wire;
    trailing.u8(0xAAU);
    uasset_schema_list* list = nullptr;
    std::size_t consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package.get(), trailing.bytes.data(),
                                            trailing.bytes.size(), 1U, &list, &consumed,
                                            nullptr) == UASSET_OK);
    CHECK(list != nullptr && consumed == wire.bytes.size());
    if (list != nullptr) {
        CHECK(encode_ok(package.get(), list) == wire.bytes);
        uasset_schema_list_release(list);
    }
}

void expect_decode_error(const uasset_package* package, const std::vector<std::uint8_t>& bytes,
                         const char* section, const char* message_part, std::uint64_t offset) {
    uasset_schema_list* list = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(package, bytes.data(), bytes.size(), 1U, &list,
                                            &consumed, &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(list == nullptr);
    CHECK(std::strcmp(error.section, section) == 0);
    CHECK(std::strstr(error.message, message_part) != nullptr);
    CHECK(error.has_offset != 0U && error.offset == offset);
}

void error_mapping_and_limits() {
    PackageOwner package = make_package(false);

    // Truncated nested field type FName after a valid top-level field prefix.
    Wire truncated_type;
    truncated_type.u32(1U);
    truncated_type.name(N_ARRAY_PROPERTY);
    truncated_type.ffield(N_FIELD_A, 0U, 0U);
    truncated_type.fproperty(1, 0, 0U, 0U, N_NONE, 0U);
    truncated_type.u32(N_INT_PROPERTY);
    expect_decode_error(package.get(), truncated_type.bytes, "schema-list", "field type: ", 59U);

    // ArrayDim below its minimum reports the field offset after the FField prefix.
    Wire bad_array_dim;
    bad_array_dim.u32(1U);
    bad_array_dim.name(N_INT_PROPERTY);
    bad_array_dim.ffield(N_FIELD_A, 0U, 0U);
    bad_array_dim.u32(0U);
    for (std::uint32_t index = 0U; index < 23U; ++index) {
        bad_array_dim.u8(0U);
    }
    expect_decode_error(package.get(), bad_array_dim.bytes, "schema-list",
                        "ArrayDim must be at least 1", 28U);

    // Negative metadata pair count after a present metadata flag.
    Wire bad_metadata_count;
    bad_metadata_count.u32(1U);
    bad_metadata_count.name(N_INT_PROPERTY);
    bad_metadata_count.ffield(N_FIELD_A, 0U, 1U);
    bad_metadata_count.u32(static_cast<std::uint32_t>(-1));
    for (std::uint32_t index = 0U; index < 23U; ++index) {
        bad_metadata_count.u8(0U);
    }
    expect_decode_error(package.get(), bad_metadata_count.bytes, "schema-list",
                        "Metadata pair count is negative", 28U);

    // Truncated BoolProperty layout reports the first missing layout byte.
    Wire truncated_bool;
    truncated_bool.u32(1U);
    truncated_bool.name(N_BOOL_PROPERTY);
    truncated_bool.ffield(N_FIELD_A, 0U, 0U);
    truncated_bool.fproperty(1, 1, 0U, 0U, N_NONE, 0U);
    truncated_bool.u8(1U);
    truncated_bool.u8(2U);
    expect_decode_error(package.get(), truncated_bool.bytes, "schema-list",
                        "BoolProperty ByteMask: ", 57U);

    // Configured property count limit rejects before any field parse.
    Wire one_field;
    one_field.u32(1U);
    one_field.name(N_INT_PROPERTY);
    one_field.ffield(N_FIELD_A, 0U, 0U);
    one_field.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    const std::uint32_t old_entries = package->package.limits.max_section_entries;
    package->package.limits.max_section_entries = 0U;
    uasset_schema_list* list = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(package.get(), one_field.bytes.data(),
                                            one_field.bytes.size(), 1U, &list, &consumed,
                                            &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::strcmp(error.section, "schema-list") == 0);
    CHECK(std::strstr(error.message, "PropertyCount exceeds configured limit") != nullptr);
    CHECK(error.has_offset != 0U && error.offset == 4U);
    package->package.limits.max_section_entries = old_entries;

    // Nesting depth limit is enforced before reading the field type. Pad past
    // the minimum field-entry remaining-input check so the depth gate fires.
    Wire depth_wire;
    depth_wire.u32(1U);
    for (std::uint32_t index = 0U; index < 51U; ++index) {
        depth_wire.u8(0U);
    }
    const std::uint32_t old_depth = package->package.limits.max_nesting_depth;
    package->package.limits.max_nesting_depth = 0U;
    list = nullptr;
    consumed = 0U;
    error = {};
    CHECK(uasset_package_decode_schema_list(package.get(), depth_wire.bytes.data(),
                                            depth_wire.bytes.size(), 1U, &list, &consumed,
                                            &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::strcmp(error.section, "schema-list") == 0);
    CHECK(std::strstr(error.message, "Schema nesting depth exceeds configured limit") != nullptr);
    CHECK(error.has_offset != 0U && error.offset == 4U);
    package->package.limits.max_nesting_depth = old_depth;

    // Legacy pre-FProperties custom version is rejected before parsing.
    Wire empty;
    empty.u32(0U);
    PackageOwner legacy = make_package(false, 3);
    CHECK(legacy != nullptr);
    list = nullptr;
    consumed = 0U;
    error = {};
    CHECK(uasset_package_decode_schema_list(legacy.get(), empty.bytes.data(), empty.bytes.size(),
                                            1U, &list, &consumed,
                                            &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::strcmp(error.section, "schema-list") == 0);
    CHECK(std::strstr(error.message,
                      "Legacy pre-FProperties UStruct schema layout is unsupported") != nullptr);
}

} // namespace

int main() {
    exact_bytes_and_tail(false);
    exact_bytes_and_tail(true);
    error_mapping_and_limits();
    return GFailures != 0 ? 1 : 0;
}
