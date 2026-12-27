// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/cdo_properties.h>
#include <libuasset/advanced/property/property_delta.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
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

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t kUe4Version = 522;
constexpr std::uint32_t kModernUe5Version = 1018;
constexpr std::uint32_t kLegacyUe5Version = 1011;
constexpr std::uint32_t kBytesPerWord = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kWordsPerName = 2U;
constexpr std::uint32_t kClassDefaultObjectFlag = 0x10U;
constexpr std::uint32_t kSkipSerializeFlag = 0x20U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_INT,
    N_ASSET,
    N_PRESENT,
    N_DEFAULT,
    N_SKIPPED,
    N_MISSING,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",  "/Script/CoreUObject", "Package",      "Class",        "Object",      "IntProperty",
    "Asset", "PresentField",        "DefaultField", "SkippedField", "MissingField"};

void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kBytesPerWord; ++index) {
        const std::uint32_t shift = (swapped ? kBytesPerWord - 1U - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    for (std::uint32_t word = 0U; word < kWordsPerName; ++word) {
        put_word(out, word == 0U ? index : 0U, swapped);
    }
}

void put_modern_tag(Bytes& out, std::uint32_t name, bool skipped, std::int32_t value,
                    bool swapped) {
    put_name(out, name, swapped);
    put_name(out, N_INT, swapped);
    put_i32(out, 0, swapped); /* Type-tree root inner count. */
    put_i32(out, skipped ? 0 : 4, swapped);
    out.push_back(skipped ? static_cast<std::uint8_t>(kSkipSerializeFlag) : 0U);
    if (!skipped) {
        put_i32(out, value, swapped);
    }
}

void put_legacy_tag(Bytes& out, std::uint32_t name, std::int32_t value, bool swapped) {
    put_name(out, name, swapped);
    put_name(out, N_INT, swapped);
    put_i32(out, 4, swapped);
    put_i32(out, 0, swapped); /* ArrayIndex. */
    out.push_back(0U);        /* HasPropertyGuid (UE4 >= 503). */
    out.push_back(0U);        /* Extension mask (UE5 >= 1011). */
    put_i32(out, value, swapped);
}

void add_import(uasset_package* package, std::uint32_t class_name, std::uint32_t object_name,
                std::int32_t outer) {
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = static_cast<std::int32_t>(class_name);
    import.object_name.index = static_cast<std::int32_t>(object_name);
    import.outer_index = outer;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(package, &import, &index, nullptr) == UASSET_OK);
}

PackageOwner make_cdo_package(bool swapped, bool modern, std::uint32_t& out_script_end) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = modern ? kModernUe5Version : kLegacyUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    add_import(package.get(), N_PACKAGE, N_CORE, 0);
    add_import(package.get(), N_CLASS, N_OBJECT, -1);

    Bytes payload;
    payload.push_back(0U); /* Root class-control mask. */
    if (modern) {
        put_modern_tag(payload, N_PRESENT, false, 42, swapped);
        put_modern_tag(payload, N_SKIPPED, true, 0, swapped);
    } else {
        put_legacy_tag(payload, N_PRESENT, 42, swapped);
    }
    put_name(payload, N_NONE, swapped);
    out_script_end = static_cast<std::uint32_t>(payload.size());
    payload.push_back(0xDEU); /* Opaque native tail (for example sparse class data). */
    payload.push_back(0xADU);
    payload.push_back(0xBEU);

    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.object_flags = kClassDefaultObjectFlag;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(out_script_end);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK &&
          index == 0U);
    return package;
}

void test_case(bool swapped, bool modern) {
    std::uint32_t script_end = 0U;
    PackageOwner package = make_cdo_package(swapped, modern, script_end);
    if (!package) {
        return;
    }
    uasset_object_payload_info frame{};
    uasset_error error{};
    CHECK(uasset_package_get_cdo_properties_frame(package.get(), 0U, &frame, &error) == UASSET_OK);
    CHECK(frame.is_class_default_object == 1U && frame.has_script_block == 1U &&
          frame.marker_size == 0U && frame.script_offset == 0U && frame.script_size == script_end &&
          frame.native_tail_offset == script_end && frame.native_tail_size == 3U);

    const std::uint8_t* before_data = nullptr;
    std::size_t before_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &before_data, &before_size,
                                            nullptr) == UASSET_OK);
    Bytes before;
    if (before_data != nullptr) {
        before.assign(before_data, before_data + before_size);
    }

    std::uint8_t default_skipped[4] = {};
    std::uint8_t default_omitted[4] = {};
    for (std::uint32_t index = 0U; index < kBytesPerWord; ++index) {
        const std::uint32_t shift = (swapped ? kBytesPerWord - 1U - index : index) * kBitsPerByte;
        default_skipped[index] = static_cast<std::uint8_t>((7U >> shift) & kByteMask);
        default_omitted[index] = static_cast<std::uint8_t>((9U >> shift) & kByteMask);
    }
    uasset_property_delta_field fields[4]{};
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[0].name.index = N_PRESENT;
    fields[0].root_type.index = N_INT;
    fields[0].default_value = default_skipped;
    fields[0].default_value_size = sizeof(default_skipped);
    fields[1].struct_size = sizeof(fields[1]);
    fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[1].name.index = N_DEFAULT;
    fields[1].root_type.index = N_INT;
    fields[1].default_value = default_omitted;
    fields[1].default_value_size = sizeof(default_omitted);
    fields[2].struct_size = sizeof(fields[2]);
    fields[2].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
                      UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
    fields[2].default_value = default_skipped;
    fields[2].default_value_size = sizeof(default_skipped);
    fields[2].name.index = N_SKIPPED;
    fields[2].root_type.index = N_INT;
    fields[3].struct_size = sizeof(fields[3]);
    fields[3].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[3].name.index = N_MISSING;
    fields[3].root_type.index = N_INT;

    uasset_property_delta_context context{};
    context.struct_size = sizeof(context);
    context.field_count = 4U;
    context.fields = fields;
    uasset_property_delta_result* result = nullptr;
    CHECK(uasset_package_resolve_cdo_properties(package.get(), 0U, nullptr, &context, &result,
                                                &error) == UASSET_OK &&
          result != nullptr);
    if (result == nullptr) {
        return;
    }
    uasset_property_delta_summary summary{};
    CHECK(uasset_property_delta_result_get_summary(result, &summary, &error) == UASSET_OK &&
          summary.present_count == 1U && summary.reconstructed_default_count == 2U &&
          summary.skipped_tag_count == (modern ? 1U : 0U) && summary.unresolved_count == 1U);
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        uasset_property_delta_field_result field_result{};
        CHECK(uasset_property_delta_result_get_field(result, index, &field_result, &error) ==
              UASSET_OK);
        if (index == 0U) {
            CHECK((field_result.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U);
        } else if (index == 1U) {
            CHECK((field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) != 0U);
        } else if (index == 2U) {
            if (modern) {
                CHECK((field_result.flags & UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE) != 0U &&
                      (field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) != 0U);
            } else {
                CHECK((field_result.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) != 0U);
            }
        } else {
            CHECK((field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) != 0U);
        }
    }
    const uasset_property_value* value = nullptr;
    uasset_value_node_info node{};
    CHECK(uasset_property_delta_result_get_value(result, 0U, &value, &error) == UASSET_OK &&
          value != nullptr &&
          uasset_property_value_get_node(value, 0U, &node, &error) == UASSET_OK &&
          node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == 42);
    CHECK(uasset_property_delta_result_get_value(result, 1U, &value, &error) == UASSET_OK &&
          value != nullptr &&
          uasset_property_value_get_node(value, 0U, &node, &error) == UASSET_OK &&
          node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == 9);
    if (modern) {
        CHECK(uasset_property_delta_result_get_value(result, 2U, &value, &error) == UASSET_OK &&
              value != nullptr &&
              uasset_property_value_get_node(value, 0U, &node, &error) == UASSET_OK &&
              node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == 7);
    }
    uasset_property_delta_result_release(result);

    const std::uint8_t* after_data = nullptr;
    std::size_t after_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &after_data, &after_size, nullptr) ==
          UASSET_OK);
    CHECK(after_size == before.size());
    if (after_data != nullptr && after_size == before.size()) {
        CHECK(std::memcmp(after_data, before.data(), before.size()) == 0);
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_case(swapped, true);
        test_case(swapped, false);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.cdo_properties\n");
        return 0;
    }
    std::fprintf(stderr, "%d CDO property check(s) failed\n", GFailures);
    return 1;
}
