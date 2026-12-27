// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr uasset_custom_version_key GFortniteMain{0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                  0x0deac7d6U};
constexpr int32_t GTrailingNulsVersion = 193;
constexpr std::uint32_t GNone = 0;
constexpr std::uint32_t GCore = 1;
constexpr std::uint32_t GPackageClass = 2;
constexpr std::uint32_t GClass = 3;
constexpr std::uint32_t GObject = 4;
constexpr std::uint32_t GHolder = 5;
constexpr std::uint32_t GSoftType = 6;
constexpr std::uint32_t GPath = 7;
constexpr std::uint32_t GAsset = 8;
constexpr std::uint32_t GClassAlias = 9;
constexpr std::uint32_t GAssetAlias = 10;
constexpr std::uint32_t GValue = 11;
constexpr std::int32_t GNullEntry = 1;
constexpr std::int32_t GNonNullEntry = 0;

void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t i = 0U; i < 4U; ++i)
        out.push_back(static_cast<std::uint8_t>(value >> ((swapped ? 3U - i : i) * 8U)));
}

void name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    word(out, index, swapped);
    word(out, 0U, swapped);
}

void tag(std::vector<std::uint8_t>& out, std::uint32_t type_index, std::uint32_t size,
         bool swapped) {
    name(out, GValue, swapped);
    name(out, type_index, swapped);
    word(out, 0U, swapped);
    word(out, size, swapped);
    out.push_back(0U);
}

Owner make_package(bool swapped, std::uint32_t type_index) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (!p)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018U;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    CHECK(uasset_package_declare_custom_version(p.get(), GFortniteMain, GTrailingNulsVersion,
                                                nullptr) == UASSET_OK);
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Holder",
                                 "SoftObjectProperty",
                                 "/Game/Asset",
                                 "Asset",
                                 "SoftClassProperty",
                                 "AssetObjectProperty",
                                 "Value"};
    for (const char* text : names) {
        std::uint32_t index = 0U;
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info imp{};
    imp.class_package.index = GCore;
    imp.class_name.index = GPackageClass;
    imp.object_name.index = GCore;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = GClass;
    imp.outer_index = -1;
    imp.object_name.index = GObject;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);

    std::vector<libuasset::SoftObjectPath>& table = p->package.soft_object_paths.entries;
    libuasset::SoftObjectPath non_null;
    non_null.package_name = {GPath, 0};
    non_null.asset_name = {GAsset, 0};
    table.push_back(non_null);
    table.push_back(libuasset::SoftObjectPath{});
    p->package.summary.soft_object_paths_count = static_cast<std::int32_t>(table.size());

    std::vector<std::uint8_t> payload{0U};
    tag(payload, type_index, 4U, swapped);
    word(payload, static_cast<std::uint32_t>(GNonNullEntry), swapped);
    name(payload, GNone, swapped);
    const std::size_t script_end = payload.size();
    word(payload, 0U, swapped);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = GHolder;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    CHECK(uasset_package_add_export(p.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    return p;
}

uasset_object_property_frame frame_of(const Owner& p) {
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) == UASSET_OK);
    if (list != nullptr)
        uasset_tagged_property_list_release(list);
    return frame;
}

std::vector<std::uint8_t> payload_of(const Owner& p) {
    const std::uint8_t* raw = nullptr;
    size_t size = 0U;
    CHECK(uasset_package_get_export_payload(p.get(), 0U, &raw, &size, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> out;
    if (raw != nullptr)
        out.assign(raw, raw + size);
    return out;
}

bool is_null_soft_path(const Owner& p, const uasset_tagged_stream_range& stream,
                       std::int32_t index) {
    uasset_soft_path_value value{};
    CHECK(uasset_package_get_soft_path_property(p.get(), &stream, 0U, &value, nullptr) ==
          UASSET_OK);
    const bool null = value.table_index == index &&
                      value.package_name.index == static_cast<std::int32_t>(GNone) &&
                      value.asset_name.index == static_cast<std::int32_t>(GNone) &&
                      value.sub_path.length == 0U;
    uasset_string_release(&value.sub_path);
    return null;
}

void test_null_soft_path_clear() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, GSoftType);
        if (!p)
            continue;
        const uasset_object_property_frame frame = frame_of(p);
        const std::vector<std::uint8_t> before = payload_of(p);
        CHECK(uasset_package_clear_soft_path_property_to_null(p.get(), &frame.stream, 0U,
                                                              GNonNullEntry, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(uasset_package_clear_soft_path_property_to_null(
                  p.get(), &frame.stream, 0U, -1, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_clear_soft_path_property_to_null(
                  p.get(), &frame.stream, 0U, 99, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(payload_of(p) == before);
        CHECK(uasset_package_clear_soft_path_property_to_null(p.get(), &frame.stream, 0U,
                                                              GNullEntry, nullptr) == UASSET_OK);
        CHECK(is_null_soft_path(p, frame.stream, GNullEntry));
        CHECK(uasset_package_soft_object_path_count(p.get()) == 2U);
        CHECK(uasset_package_clear_soft_path_property_to_null(p.get(), &frame.stream, 0U,
                                                              GNullEntry, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_alias_read_but_reject_writes() {
    for (const bool swapped : {false, true}) {
        for (const std::uint32_t alias : {GClassAlias, GAssetAlias}) {
            Owner p = make_package(swapped, alias);
            if (!p)
                continue;
            const uasset_object_property_frame frame = frame_of(p);
            uasset_soft_path_value view{};
            CHECK(uasset_package_get_soft_path_property(p.get(), &frame.stream, 0U, &view,
                                                        nullptr) == UASSET_OK);
            CHECK(view.table_index == GNonNullEntry);
            uasset_string_release(&view.sub_path);
            const std::vector<std::uint8_t> before = payload_of(p);
            uasset_property_value* value = nullptr;
            CHECK(uasset_package_decode_property_value(p.get(), &frame.stream, 0U, &value,
                                                       nullptr) == UASSET_OK);
            uasset_property_value_release(value);
            CHECK(uasset_package_set_soft_path_property_index(p.get(), &frame.stream, 0U,
                                                              GNullEntry, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(uasset_package_clear_soft_path_property_to_null(p.get(), &frame.stream, 0U,
                                                                  GNullEntry, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(payload_of(p) == before);
        }
    }
}
} // namespace

int main() {
    test_null_soft_path_clear();
    test_alias_read_but_reject_writes();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
