// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/tagged.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_TYPE,
    N_MYSTRUCT,
    N_ENUM_TYPE,
    N_ESTATE,
    N_ARRAY_TYPE,
    N_INT_TYPE,
    N_MAP_TYPE,
    N_NAME_TYPE,
    N_BOOL_TYPE,
    N_FIELD_A,
    N_FIELD_B,
    N_FIELD_C,
    N_FIELD_D,
    N_FIELD_E,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",           "/Script/CoreUObject",
                                          "Package",        "Class",
                                          "Object",         "Asset",
                                          "StructProperty", "MyStruct",
                                          "EnumProperty",   "EState",
                                          "ArrayProperty",  "IntProperty",
                                          "MapProperty",    "NameProperty",
                                          "BoolProperty",   "FieldA",
                                          "FieldB",         "FieldC",
                                          "FieldD",         "FieldE"};

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kLegacyExtUe5Version = 1011U;
constexpr std::uint32_t kLegacyNoExtUe5Version = 1010U;

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
              bool swapped) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

void put_guid(std::vector<std::uint8_t>& out, const std::uint32_t words[4], bool swapped) {
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        put_u32(out, words[word], swapped);
    }
}

void expected_guid_bytes(const std::uint32_t words[4], std::uint8_t out[16]) {
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

PackageOwner make_package(const std::vector<std::uint8_t>& payload, bool swapped,
                          std::uint32_t ue5_version) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    if (!owner) {
        return owner;
    }
    owner->package.summary.versions.ue4 = static_cast<std::int32_t>(kUe4Version);
    owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(owner.get(), GNames[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            owner.reset();
            return owner;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(owner.get(), &import, &index, nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(owner.get(), &entry, payload.data(), payload.size(), &index,
                                  nullptr) != UASSET_OK) {
        owner.reset();
        return owner;
    }
    owner->package.byte_swapped = swapped;
    return owner;
}

void append_legacy_header(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                          std::uint32_t type_name, std::uint32_t size, bool swapped) {
    put_name(out, property_name, 0U, swapped);
    put_name(out, type_name, 0U, swapped);
    put_u32(out, size, swapped);
    put_u32(out, 0U, swapped); // ArrayIndex
}

void finish_legacy_tag(std::vector<std::uint8_t>& out, bool has_guid, const std::uint32_t guid[4],
                       bool swapped, bool extension_gate) {
    out.push_back(has_guid ? 1U : 0U);
    if (has_guid) {
        put_guid(out, guid, swapped);
    }
    if (extension_gate) {
        out.push_back(0U); // zero extension mask
    }
}

std::vector<std::uint8_t> full_legacy_stream(bool swapped) {
    static const std::uint32_t GStructGuid[4] = {0x11111111U, 0x22222222U, 0x33333333U,
                                                 0x44444444U};
    static const std::uint32_t GPropertyGuid[4] = {0xAAAA0001U, 0xBBBB0002U, 0xCCCC0003U,
                                                   0xDDDD0004U};
    std::vector<std::uint8_t> out;

    // StructProperty: StructName + StructGuid, property GUID, extension block.
    append_legacy_header(out, N_FIELD_A, N_STRUCT_TYPE, 0U, swapped);
    put_name(out, N_MYSTRUCT, 0U, swapped);
    put_guid(out, GStructGuid, swapped);
    out.push_back(1U); // HasPropertyGuid
    put_guid(out, GPropertyGuid, swapped);
    out.push_back(0x06U); // OverridableInformation | HasExternalsObjects
    out.push_back(4U);    // Add
    put_u32(out, 1U, swapped);
    put_u32(out, 1U, swapped);

    // BoolProperty: BoolVal in tag extras.
    append_legacy_header(out, N_FIELD_B, N_BOOL_TYPE, 0U, swapped);
    out.push_back(1U); // BoolVal
    finish_legacy_tag(out, false, nullptr, swapped, true);

    // EnumProperty: EnumName extra and 8-byte value region.
    append_legacy_header(out, N_FIELD_C, N_ENUM_TYPE, 8U, swapped);
    put_name(out, N_ESTATE, 0U, swapped);
    finish_legacy_tag(out, false, nullptr, swapped, true);
    for (std::uint32_t byte = 0U; byte < 8U; ++byte) {
        out.push_back(0U);
    }

    // ArrayProperty: InnerType extra.
    append_legacy_header(out, N_FIELD_D, N_ARRAY_TYPE, 0U, swapped);
    put_name(out, N_INT_TYPE, 0U, swapped);
    finish_legacy_tag(out, false, nullptr, swapped, true);

    // MapProperty: InnerType and ValueType extras.
    append_legacy_header(out, N_FIELD_E, N_MAP_TYPE, 0U, swapped);
    put_name(out, N_NAME_TYPE, 0U, swapped);
    put_name(out, N_INT_TYPE, 0U, swapped);
    finish_legacy_tag(out, false, nullptr, swapped, true);

    put_name(out, N_NONE, 0U, swapped);
    return out;
}

bool test_full_legacy_metadata(bool swapped) {
    static const std::uint32_t GStructGuid[4] = {0x11111111U, 0x22222222U, 0x33333333U,
                                                 0x44444444U};
    static const std::uint32_t GPropertyGuid[4] = {0xAAAA0001U, 0xBBBB0002U, 0xCCCC0003U,
                                                   0xDDDD0004U};
    const std::vector<std::uint8_t> stream = full_legacy_stream(swapped);
    PackageOwner package = make_package(stream, swapped, kLegacyExtUe5Version);
    CHECK(package != nullptr);
    const uasset_tagged_stream_range range = {0U, stream.size(), 0U, 0U};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_tagged_properties(package.get(), &range, &list, nullptr) ==
          UASSET_OK);
    CHECK(list != nullptr && uasset_tagged_property_list_count(list) == 5U);
    if (list == nullptr) {
        return false;
    }

    std::uint8_t expected_struct_guid[16];
    std::uint8_t expected_property_guid[16];
    expected_guid_bytes(GStructGuid, expected_struct_guid);
    expected_guid_bytes(GPropertyGuid, expected_property_guid);

    uasset_tagged_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.modern == 0U && info.root_type.index == static_cast<std::int32_t>(N_STRUCT_TYPE));
    CHECK(info.has_legacy_struct_name &&
          info.legacy_struct_name.index == static_cast<std::int32_t>(N_MYSTRUCT));
    CHECK(info.has_legacy_struct_guid &&
          std::memcmp(info.legacy_struct_guid, expected_struct_guid, 16U) == 0);
    CHECK(info.has_property_guid &&
          std::memcmp(info.property_guid, expected_property_guid, 16U) == 0);
    CHECK(info.has_tag_extensions && info.extension_mask == 0x06U &&
          info.has_overridable_information && info.overridden_property_operation == 4U &&
          info.experimental_overridable_logic && info.has_external_objects &&
          info.experimental_external_objects);
    CHECK(info.extension_size == 10U && info.extension_payload_size == 9U);
    CHECK(info.extension_offset + info.extension_size == info.value_offset);
    CHECK(info.extension_payload_offset == info.extension_offset + 1U);
    const std::uint8_t* export_bytes = nullptr;
    size_t export_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &export_bytes, &export_size,
                                            nullptr) == UASSET_OK &&
          export_bytes != nullptr && export_size == stream.size() &&
          export_bytes[info.extension_offset] == 0x06U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.modern == 0U && info.root_type.index == static_cast<std::int32_t>(N_BOOL_TYPE));
    CHECK(info.has_legacy_bool_value && info.legacy_bool_value == 1U && !info.has_value_bytes &&
          info.value_size == 0U);
    CHECK(!info.has_legacy_inner_type && !info.has_legacy_value_type &&
          !info.has_legacy_struct_name && !info.has_legacy_enum_name && !info.has_property_guid);
    CHECK(info.has_tag_extensions && info.extension_mask == 0U && info.extension_size == 1U &&
          info.extension_payload_size == 0U && !info.has_overridable_information &&
          !info.has_external_objects);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 2U, &info, nullptr) == UASSET_OK);
    CHECK(info.root_type.index == static_cast<std::int32_t>(N_ENUM_TYPE) &&
          info.has_legacy_enum_name &&
          info.legacy_enum_name.index == static_cast<std::int32_t>(N_ESTATE) &&
          info.has_value_bytes && info.value_size == 8U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 3U, &info, nullptr) == UASSET_OK);
    CHECK(info.root_type.index == static_cast<std::int32_t>(N_ARRAY_TYPE) &&
          info.has_legacy_inner_type && !info.has_legacy_value_type &&
          info.legacy_inner_type.index == static_cast<std::int32_t>(N_INT_TYPE));

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 4U, &info, nullptr) == UASSET_OK);
    CHECK(info.root_type.index == static_cast<std::int32_t>(N_MAP_TYPE) &&
          info.has_legacy_inner_type && info.has_legacy_value_type &&
          info.legacy_inner_type.index == static_cast<std::int32_t>(N_NAME_TYPE) &&
          info.legacy_value_type.index == static_cast<std::int32_t>(N_INT_TYPE));

    uasset_tagged_property_list_release(list);
    return true;
}

bool test_legacy_extension_gate(bool swapped) {
    static const std::uint32_t GPropertyGuid[4] = {0x01020304U, 0x05060708U, 0x090A0B0CU,
                                                   0x0D0E0F10U};
    std::vector<std::uint8_t> stream;
    append_legacy_header(stream, N_FIELD_A, N_INT_TYPE, 0U, swapped);
    finish_legacy_tag(stream, true, GPropertyGuid, swapped, false);
    put_name(stream, N_NONE, 0U, swapped);

    PackageOwner package = make_package(stream, swapped, kLegacyNoExtUe5Version);
    CHECK(package != nullptr);
    const uasset_tagged_stream_range range = {0U, stream.size(), 0U, 0U};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_tagged_properties(package.get(), &range, &list, nullptr) ==
          UASSET_OK);
    CHECK(list != nullptr && uasset_tagged_property_list_count(list) == 1U);
    if (list == nullptr) {
        return false;
    }
    std::uint8_t expected_property_guid[16];
    expected_guid_bytes(GPropertyGuid, expected_property_guid);
    uasset_tagged_property_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_tagged_property_list_get(list, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.modern == 0U && info.root_type.index == static_cast<std::int32_t>(N_INT_TYPE) &&
          info.has_property_guid &&
          std::memcmp(info.property_guid, expected_property_guid, 16U) == 0);
    CHECK(!info.has_tag_extensions && info.extension_mask == 0U && info.extension_offset == 0U &&
          info.extension_size == 0U && info.extension_payload_offset == 0U &&
          info.extension_payload_size == 0U);
    uasset_tagged_property_list_release(list);
    return true;
}

} // namespace

int main() {
    if (!test_full_legacy_metadata(false) || !test_full_legacy_metadata(true)) {
        return 1;
    }
    if (!test_legacy_extension_gate(false) || !test_legacy_extension_gate(true)) {
        return 1;
    }
    return 0;
}
