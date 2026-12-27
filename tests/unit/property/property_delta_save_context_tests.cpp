// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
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

constexpr std::uint32_t kWordsPerName = 2U;
constexpr std::uint32_t kBytesPerWord = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kUe4Version = 522;
constexpr std::uint32_t kUe5Version = 1018;
constexpr std::uint32_t kSkipSerializeFlag = 0x20U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_INT,
    N_ASSET,
    N_TRANSIENT,
    N_EDITOR_ONLY,
    N_NO_DEFAULT,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",  "/Script/CoreUObject", "Package",         "Class",         "Object", "IntProperty",
    "Asset", "TransientField",      "EditorOnlyField", "NoDefaultField"};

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

void put_tag(Bytes& out, std::uint32_t name, bool skipped, std::uint32_t value, bool swapped) {
    put_name(out, name, swapped);
    put_name(out, N_INT, swapped);
    put_i32(out, 0, swapped); /* Type-tree inner count. */
    put_i32(out, skipped ? 0 : 4, swapped);
    out.push_back(skipped ? static_cast<std::uint8_t>(kSkipSerializeFlag) : 0U);
    if (!skipped) {
        put_i32(out, static_cast<std::int32_t>(value), swapped);
    }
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

void add_export(uasset_package* package, const Bytes& stream, std::size_t script_end,
                const char* object_name) {
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 6;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(package, &entry, stream.data(), stream.size(), &index,
                                    nullptr) == UASSET_OK);
    (void)object_name;
}

PackageOwner make_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    add_import(package.get(), N_PACKAGE, N_CORE, 0);
    add_import(package.get(), N_CLASS, N_OBJECT, -1);

    Bytes stream;
    stream.push_back(0U); /* Root class-control mask. */
    put_name(stream, N_NONE, swapped);
    const std::size_t script_end = stream.size();
    put_word(stream, 0U, swapped); /* Lazy marker absent. */
    add_export(package.get(), stream, script_end, "Main");

    Bytes skipped;
    skipped.push_back(0U);
    put_tag(skipped, N_NO_DEFAULT, true, 0U, swapped);
    put_name(skipped, N_NONE, swapped);
    const std::size_t skipped_end = skipped.size();
    put_word(skipped, 0U, swapped);
    add_export(package.get(), skipped, skipped_end, "Skipped");
    return package;
}

void test_endian(bool swapped) {
    PackageOwner package = make_package(swapped);
    if (!package) {
        return;
    }
    uasset_property_delta_field fields[2]{};
    fields[0].struct_size = sizeof(fields[0]);
    fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[0].name.index = N_TRANSIENT;
    fields[0].root_type.index = N_INT;
    fields[0].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT;
    fields[1].struct_size = sizeof(fields[1]);
    fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fields[1].name.index = N_EDITOR_ONLY;
    fields[1].root_type.index = N_INT;
    fields[1].save_property_flags = UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY;

    uasset_property_delta_context context{};
    context.struct_size = sizeof(context);
    context.field_count = 2U;
    context.fields = fields;
    context.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING;
    uasset_property_delta_result* result = nullptr;
    uasset_error error{};
    CHECK(uasset_package_resolve_property_delta(package.get(), 0U, nullptr, &context, &result,
                                                &error) == UASSET_OK &&
          result != nullptr);
    if (result == nullptr) {
        return;
    }
    uasset_property_delta_filter_summary filter_summary{};
    CHECK(uasset_property_delta_result_get_filter_summary(result, &filter_summary, &error) ==
              UASSET_OK &&
          filter_summary.classified_count == 2U && filter_summary.filtered_count == 2U &&
          filter_summary.transient_count == 1U && filter_summary.editor_only_count == 1U);
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        uasset_property_delta_field_result field_result{};
        CHECK(uasset_property_delta_result_get_field(result, index, &field_result, &error) ==
                  UASSET_OK &&
              (field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U &&
              (field_result.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) == 0U);
    }
    uasset_property_delta_result_release(result);
    result = nullptr;

    uasset_property_delta_field skipped_field{};
    skipped_field.struct_size = sizeof(skipped_field);
    skipped_field.flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    skipped_field.name.index = N_NO_DEFAULT;
    skipped_field.root_type.index = N_INT;
    context.field_count = 1U;
    context.fields = &skipped_field;
    context.save_context_flags = 0U;
    result = reinterpret_cast<uasset_property_delta_result*>(0x1234U);
    const uasset_status status = uasset_package_resolve_property_delta(package.get(), 1U, nullptr,
                                                                       &context, &result, &error);
    CHECK(status == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          result == reinterpret_cast<uasset_property_delta_result*>(0x1234U) &&
          error.code == UASSET_ERROR_SCHEMA_UNRESOLVED);
}

} // namespace

int main() {
    test_endian(false);
    test_endian(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_delta_save_context\n");
        return 0;
    }
    std::fprintf(stderr, "%d property delta save-context check(s) failed\n", GFailures);
    return 1;
}
