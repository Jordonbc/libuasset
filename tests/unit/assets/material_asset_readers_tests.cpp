#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/libuasset.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "unit/world/world_asset_fixture.h"

namespace {
using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void test_cached_stream_decoding() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(add_name(package, "None") == 0U);
    CHECK(add_name(package, "CachedValue") == 1U);
    CHECK(add_name(package, "IntProperty") == 2U);

    std::vector<uint8_t> stream;
    tag_int(stream, 1U, 2U, 7);
    tag_terminator(stream);

    std::vector<uint8_t> saved;
    put_bool32(saved, true);
    saved.insert(saved.end(), stream.begin(), stream.end());

    for (int variant = 0; variant < 2; ++variant) {
        uasset_material_cached_stream_info info;
        std::memset(&info, 0, sizeof(info));
        size_t consumed = 0U;
        uasset_status status = UASSET_OK;
        if (variant == 0) {
            status = uasset_package_decode_material_interface_cached_stream(
                package, saved.data(), saved.size(), 1U, &info, &consumed, nullptr);
        } else {
            status = uasset_package_decode_material_instance_cached_stream(
                package, saved.data(), saved.size(), 1U, &info, &consumed, nullptr);
        }
        CHECK(status == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_saved_cached_data == 1U &&
              info.saved_cached_data == 1U && info.has_cached_stream == 1U);
        CHECK(info.cached_stream_offset == 4U && info.cached_stream_length == stream.size());
        CHECK(consumed == saved.size());

        std::vector<uint8_t> unsaved;
        put_bool32(unsaved, false);
        unsaved.insert(unsaved.end(), {0xA1U, 0xB2U});
        std::memset(&info, 0, sizeof(info));
        consumed = 0U;
        if (variant == 0) {
            status = uasset_package_decode_material_interface_cached_stream(
                package, unsaved.data(), unsaved.size(), 1U, &info, &consumed, nullptr);
        } else {
            status = uasset_package_decode_material_instance_cached_stream(
                package, unsaved.data(), unsaved.size(), 1U, &info, &consumed, nullptr);
        }
        CHECK(status == UASSET_OK);
        CHECK(consumed == 4U && info.has_saved_cached_data == 1U && info.saved_cached_data == 0U &&
              info.has_cached_stream == 0U && info.cached_stream_offset == 0U &&
              info.cached_stream_length == 0U);

        std::memset(&info, 0, sizeof(info));
        consumed = 99U;
        if (variant == 0) {
            status = uasset_package_decode_material_interface_cached_stream(
                package, saved.data(), saved.size(), 0U, &info, &consumed, nullptr);
        } else {
            status = uasset_package_decode_material_instance_cached_stream(
                package, saved.data(), saved.size(), 0U, &info, &consumed, nullptr);
        }
        CHECK(status == UASSET_OK);
        CHECK(consumed == 0U && info.has_saved_cached_data == 0U && info.saved_cached_data == 0U &&
              info.has_cached_stream == 0U);

        std::vector<uint8_t> malformed;
        put_bool32(malformed, true);
        malformed.push_back(0x00U);
        uasset_material_cached_stream_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        info = sentinel;
        consumed = 77U;
        if (variant == 0) {
            status = uasset_package_decode_material_interface_cached_stream(
                package, malformed.data(), malformed.size(), 1U, &info, &consumed, nullptr);
        } else {
            status = uasset_package_decode_material_instance_cached_stream(
                package, malformed.data(), malformed.size(), 1U, &info, &consumed, nullptr);
        }
        CHECK(status != UASSET_OK);
        CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0 && consumed == 77U);

        std::vector<uint8_t> truncated = {0U, 0U, 0U};
        if (variant == 0) {
            status = uasset_package_decode_material_interface_cached_stream(
                package, truncated.data(), truncated.size(), 1U, &info, &consumed, nullptr);
        } else {
            status = uasset_package_decode_material_instance_cached_stream(
                package, truncated.data(), truncated.size(), 1U, &info, &consumed, nullptr);
        }
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    CHECK(uasset_package_decode_material_interface_cached_stream(
              nullptr, nullptr, 0U, 0U, nullptr, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

/** Adds one local export referring to an import class. */
bool add_export(uasset_package* package, int32_t class_index, uint32_t object_name, int32_t outer_index,
                uint32_t* out_index) {
    const uint8_t payload[1] = {0U};
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.outer_index = outer_index;
    entry.object_name.index = static_cast<int32_t>(object_name);
    entry.first_export_dependency = -1;
    return uasset_package_add_export(package, &entry, payload, sizeof(payload), out_index, nullptr) ==
           UASSET_OK;
}

void test_editor_only_data_lookup() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Class",
                                 "/Script/Engine",
                                 "Material",
                                 "MatAsset",
                                 "OtherAsset",
                                 "MatAssetEditorOnlyData",
                                 "DataTable",
                                 "DataTableAsset",
                                 "DataTableAssetEditorOnlyData"};
    for (uint32_t index = 0U; index < sizeof(names) / sizeof(names[0]); ++index) {
        CHECK(add_name(package.get(), names[index]) == index);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 4;
    import.package_name.index = 3;
    import.has_package_name = 1U;
    uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 0U);
    import.object_name.index = 8;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);

    uint32_t export_index = 0U;
    CHECK(add_export(package.get(), -1, 5U, 0, &export_index) && export_index == 0U);
    CHECK(add_export(package.get(), -1, 6U, 0, &export_index) && export_index == 1U);
    CHECK(add_export(package.get(), -1, 7U, 2, &export_index) && export_index == 2U);
    CHECK(add_export(package.get(), -1, 7U, 1, &export_index) && export_index == 3U);
    CHECK(add_export(package.get(), -2, 9U, 0, &export_index) && export_index == 4U);
    CHECK(add_export(package.get(), -2, 10U, 5, &export_index) && export_index == 5U);

    uint8_t present = 9U;
    uint32_t found = 99U;
    CHECK(uasset_package_find_material_editor_only_data_export(package.get(), 0U, &present, &found,
                                                           nullptr) == UASSET_OK);
    CHECK(present == 1U && found == 3U);

    present = 9U;
    found = 99U;
    CHECK(uasset_package_find_material_editor_only_data_export(package.get(), 1U, &present, &found,
                                                           nullptr) == UASSET_OK);
    CHECK(present == 0U && found == 0U);

    present = 9U;
    found = 99U;
    CHECK(uasset_package_find_material_editor_only_data_export(
              package.get(), 4U, &present, &found, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(present == 9U && found == 99U);

    CHECK(uasset_package_find_material_editor_only_data_export(package.get(), 99U, &present, &found,
                                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_find_material_editor_only_data_export(nullptr, 0U, &present, &found,
                                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_find_material_editor_only_data_export(package.get(), 0U, nullptr, &found,
                                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_find_material_editor_only_data_export(package.get(), 0U, &present, nullptr,
                                                           nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_cached_stream_export_decode() {
    std::vector<uint8_t> stream;
    tag_int(stream, 5U, 6U, 7);
    tag_terminator(stream);
    std::vector<uint8_t> tail;
    put_bool32(tail, true);
    tail.insert(tail.end(), stream.begin(), stream.end());
    tail.push_back(0x5AU);
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload({}, tail, &script_end);
    const std::vector<std::string> extra = {"CachedValue", "IntProperty"};
    PackageOwner package = make_class_package("/Script/Engine", "MaterialInterface", payload,
                                              static_cast<int64_t>(script_end), extra);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_material_cached_stream_export_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_material_interface_cached_stream_export(package.get(), 0U, 1U, &info,
                                                                    nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.export_index == 0U &&
          info.has_saved_cached_data == 1U && info.saved_cached_data == 1U &&
          info.has_cached_stream == 1U);
    CHECK(info.native_tail_offset == static_cast<uint64_t>(script_end) + 4U &&
          info.native_tail_size == tail.size());
    CHECK(info.cached_stream_offset == info.native_tail_offset + 4U &&
          info.cached_stream_length == stream.size());
    CHECK(info.consumed_size == 4U + stream.size() &&
          info.opaque_tail_offset == info.native_tail_offset + info.consumed_size &&
          info.opaque_tail_size == 1U);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_material_interface_cached_stream_export(package.get(), 0U, 0U, &info,
                                                                    nullptr) == UASSET_OK);
    CHECK(info.has_saved_cached_data == 0U && info.saved_cached_data == 0U &&
          info.has_cached_stream == 0U && info.cached_stream_offset == 0U &&
          info.consumed_size == 0U && info.opaque_tail_offset == info.native_tail_offset &&
          info.opaque_tail_size == tail.size());

    CHECK(uasset_package_decode_material_interface_cached_stream_export(
              package.get(), 9U, 1U, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_material_interface_cached_stream_export(
              nullptr, 0U, 1U, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_material_interface_cached_stream_export(
              package.get(), 0U, 1U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    PackageOwner other = make_class_package("/Script/Engine", "MaterialInstanceConstant", payload,
                                            static_cast<int64_t>(script_end), extra);
    CHECK(other != nullptr);
    if (other != nullptr) {
        CHECK(uasset_package_decode_material_interface_cached_stream_export(
                  other.get(), 0U, 1U, &info, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_material_subobjects() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Class",
                                 "/Script/Engine",
                                 "Material",
                                 "MatAsset",
                                 "MatAssetEditorOnlyData",
                                 "MaterialExpressionConstant",
                                 "ExprAsset",
                                 "OtherAsset"};
    for (uint32_t index = 0U; index < sizeof(names) / sizeof(names[0]); ++index) {
        CHECK(add_name(package.get(), names[index]) == index);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 4;
    import.package_name.index = 3;
    import.has_package_name = 1U;
    import.outer_index = 0;
    uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 0U);
    import.object_name.index = 7;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);

    uint32_t export_index = 0U;
    CHECK(add_export(package.get(), -1, 5U, 0, &export_index) && export_index == 0U);
    CHECK(add_export(package.get(), -1, 6U, 1, &export_index) && export_index == 1U);
    CHECK(add_export(package.get(), -2, 8U, 1, &export_index) && export_index == 2U);
    CHECK(add_export(package.get(), -1, 9U, 0, &export_index) && export_index == 3U);

    uasset_material_interface_subobjects_info summary;
    std::memset(&summary, 0, sizeof(summary));
    CHECK(uasset_package_get_material_interface_subobjects_info(package.get(), 0U, &summary, nullptr) ==
          UASSET_OK);
    CHECK(summary.struct_size == sizeof(summary) && summary.material_export_index == 0U &&
          summary.subobject_count == 2U && summary.editor_only_data_count == 1U);

    uasset_material_interface_subobject_info child;
    std::memset(&child, 0, sizeof(child));
    CHECK(uasset_package_get_material_interface_subobject(package.get(), 0U, 0U, &child, nullptr) ==
          UASSET_OK);
    CHECK(child.struct_size == sizeof(child) && child.export_index == 1U &&
          child.object_name.index == 6 && child.is_editor_only_data == 1U &&
          child.name_text.data != nullptr &&
          std::strcmp(child.name_text.data, "MatAssetEditorOnlyData") == 0 &&
          child.class_path.data != nullptr &&
          std::strcmp(child.class_path.data, "/Script/Engine.Material") == 0);
    uasset_string_release(&child.name_text);
    uasset_string_release(&child.class_path);

    std::memset(&child, 0, sizeof(child));
    CHECK(uasset_package_get_material_interface_subobject(package.get(), 0U, 1U, &child, nullptr) ==
          UASSET_OK);
    CHECK(child.export_index == 2U && child.object_name.index == 8 &&
          child.is_editor_only_data == 0U && child.name_text.data != nullptr &&
          std::strcmp(child.name_text.data, "ExprAsset") == 0 && child.class_path.data != nullptr &&
          std::strcmp(child.class_path.data, "/Script/Engine.MaterialExpressionConstant") == 0);
    uasset_string_release(&child.name_text);
    uasset_string_release(&child.class_path);

    CHECK(uasset_package_get_material_interface_subobject(package.get(), 0U, 2U, &child, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_material_interface_subobjects_info(package.get(), 9U, &summary, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_material_interface_subobjects_info(nullptr, 0U, &summary, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_material_interface_subobjects_info(package.get(), 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_material_interface_subobject(package.get(), 0U, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

constexpr std::uint32_t kEndianVariantCount = 2U;
constexpr std::uint32_t kExportIndex = 0U;
constexpr std::uint32_t kCachedValueName = 5U;
constexpr std::uint32_t kIntPropertyName = 6U;
constexpr std::uint32_t kBoolFieldSize = 4U;
constexpr std::uint32_t kTagSizeFieldSize = 4U;
constexpr std::int32_t kInterfaceValue = 7;
constexpr std::int32_t kInstanceValue = 11;
constexpr std::uint8_t kOpaqueByte0 = 0xA1U;
constexpr std::uint8_t kOpaqueByte1 = 0xB2U;

void put_u32_ordered(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        for (std::uint32_t shift = 32U; shift > 0U; shift -= 8U) {
            out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
        }
        return;
    }
    put32(out, value);
}

void put_name_ordered(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_u32_ordered(out, index, swapped);
    put_u32_ordered(out, 0U, swapped);
}

void append_tag_int(std::vector<std::uint8_t>& stream, bool swapped, std::int32_t value) {
    put_name_ordered(stream, kCachedValueName, swapped);
    put_name_ordered(stream, kIntPropertyName, swapped);
    put_u32_ordered(stream, 0U, swapped); // Modern inner count.
    put_u32_ordered(stream, kTagSizeFieldSize, swapped);
    stream.push_back(0U); // Tag flags.
    put_u32_ordered(stream, static_cast<std::uint32_t>(value), swapped);
    put_name_ordered(stream, 0U, swapped); // None terminator.
}

void append_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped) {
    put_u32_ordered(out, value ? 1U : 0U, swapped);
}

void test_material_instance_cached_stream_export() {
    const bool endian_variants[kEndianVariantCount] = {false, true};
    for (std::uint32_t variant = 0U; variant < kEndianVariantCount; ++variant) {
        const bool swapped = endian_variants[variant];
        std::vector<std::uint8_t> interface_stream;
        append_tag_int(interface_stream, swapped, kInterfaceValue);
        std::vector<std::uint8_t> instance_stream;
        append_tag_int(instance_stream, swapped, kInstanceValue);

        std::vector<std::uint8_t> tail;
        append_bool32(tail, true, swapped);
        tail.insert(tail.end(), interface_stream.begin(), interface_stream.end());
        append_bool32(tail, true, swapped);
        tail.insert(tail.end(), instance_stream.begin(), instance_stream.end());
        tail.push_back(kOpaqueByte0);
        tail.push_back(kOpaqueByte1);
        std::size_t script_end = 0U;
        const std::vector<std::uint8_t> payload = build_payload({}, tail, &script_end);
        const std::vector<std::string> extra = {"CachedValue", "IntProperty"};
        PackageOwner package = make_class_package("/Script/Engine", "MaterialInstanceConstant",
                                                  payload, static_cast<int64_t>(script_end), extra);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        uasset_material_instance_cached_stream_export_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_material_instance_cached_stream_export(
                  package.get(), kExportIndex, 1U, 1U, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.export_index == kExportIndex);
        CHECK(info.has_interface_saved_cached_data == 1U &&
              info.interface_saved_cached_data == 1U && info.has_interface_cached_stream == 1U);
        CHECK(info.has_saved_cached_data == 1U && info.saved_cached_data == 1U &&
              info.has_cached_stream == 1U);
        CHECK(info.native_tail_size == tail.size());
        CHECK(info.interface_cached_stream_offset == info.native_tail_offset + kBoolFieldSize);
        CHECK(info.interface_cached_stream_length == interface_stream.size());
        CHECK(info.cached_stream_offset ==
              info.native_tail_offset + kBoolFieldSize + interface_stream.size() + kBoolFieldSize);
        CHECK(info.cached_stream_length == instance_stream.size());
        CHECK(info.consumed_size == tail.size() - 2U);
        CHECK(info.opaque_tail_offset == info.native_tail_offset + info.consumed_size);
        CHECK(info.opaque_tail_size == 2U);

        std::vector<std::uint8_t> no_interface_tail;
        append_bool32(no_interface_tail, true, swapped);
        no_interface_tail.insert(no_interface_tail.end(), instance_stream.begin(),
                                 instance_stream.end());
        no_interface_tail.push_back(kOpaqueByte0);
        std::size_t no_interface_script_end = 0U;
        const std::vector<std::uint8_t> no_interface_payload =
            build_payload({}, no_interface_tail, &no_interface_script_end);
        PackageOwner no_interface_package =
            make_class_package("/Script/Engine", "MaterialInstanceConstant", no_interface_payload,
                               static_cast<int64_t>(no_interface_script_end), extra);
        CHECK(no_interface_package != nullptr);
        if (no_interface_package != nullptr) {
            no_interface_package->package.byte_swapped = swapped;
            no_interface_package->package.summary.byte_swapped = swapped;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_material_instance_cached_stream_export(
                      no_interface_package.get(), kExportIndex, 0U, 1U, &info, nullptr) == UASSET_OK);
            CHECK(info.has_interface_saved_cached_data == 0U &&
                  info.has_interface_cached_stream == 0U);
            CHECK(info.interface_cached_stream_offset == 0U &&
                  info.interface_cached_stream_length == 0U);
            CHECK(info.has_saved_cached_data == 1U && info.has_cached_stream == 1U);
            CHECK(info.cached_stream_offset == info.native_tail_offset + kBoolFieldSize);
            CHECK(info.cached_stream_length == instance_stream.size());
            CHECK(info.opaque_tail_size == 1U);
        }

        std::vector<std::uint8_t> no_instance_tail;
        append_bool32(no_instance_tail, true, swapped);
        no_instance_tail.insert(no_instance_tail.end(), interface_stream.begin(),
                                interface_stream.end());
        no_instance_tail.push_back(kOpaqueByte0);
        std::size_t no_instance_script_end = 0U;
        const std::vector<std::uint8_t> no_instance_payload =
            build_payload({}, no_instance_tail, &no_instance_script_end);
        PackageOwner no_instance_package =
            make_class_package("/Script/Engine", "MaterialInstanceConstant", no_instance_payload,
                               static_cast<int64_t>(no_instance_script_end), extra);
        CHECK(no_instance_package != nullptr);
        if (no_instance_package != nullptr) {
            no_instance_package->package.byte_swapped = swapped;
            no_instance_package->package.summary.byte_swapped = swapped;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_material_instance_cached_stream_export(
                      no_instance_package.get(), kExportIndex, 1U, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.has_interface_saved_cached_data == 1U &&
                  info.has_interface_cached_stream == 1U);
            CHECK(info.interface_cached_stream_length == interface_stream.size());
            CHECK(info.has_saved_cached_data == 0U && info.has_cached_stream == 0U);
            CHECK(info.cached_stream_offset == 0U && info.cached_stream_length == 0U);
            CHECK(info.opaque_tail_size == 1U);
        }

        std::vector<std::uint8_t> no_gates_tail = {kOpaqueByte0, kOpaqueByte1};
        std::size_t no_gates_script_end = 0U;
        const std::vector<std::uint8_t> no_gates_payload =
            build_payload({}, no_gates_tail, &no_gates_script_end);
        PackageOwner no_gates_package =
            make_class_package("/Script/Engine", "MaterialInstanceConstant", no_gates_payload,
                               static_cast<int64_t>(no_gates_script_end), extra);
        CHECK(no_gates_package != nullptr);
        if (no_gates_package != nullptr) {
            no_gates_package->package.byte_swapped = swapped;
            no_gates_package->package.summary.byte_swapped = swapped;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_material_instance_cached_stream_export(
                      no_gates_package.get(), kExportIndex, 0U, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.has_interface_saved_cached_data == 0U && info.has_saved_cached_data == 0U &&
                  info.consumed_size == 0U);
            CHECK(info.opaque_tail_offset == info.native_tail_offset &&
                  info.opaque_tail_size == no_gates_tail.size());
        }

        std::vector<std::uint8_t> bad_instance_stream;
        append_tag_int(bad_instance_stream, swapped, kInstanceValue);
        bad_instance_stream.erase(bad_instance_stream.begin() + 1, bad_instance_stream.end());
        std::vector<std::uint8_t> bad_tail;
        append_bool32(bad_tail, true, swapped);
        bad_tail.insert(bad_tail.end(), interface_stream.begin(), interface_stream.end());
        append_bool32(bad_tail, true, swapped);
        bad_tail.insert(bad_tail.end(), bad_instance_stream.begin(), bad_instance_stream.end());
        std::size_t bad_script_end = 0U;
        const std::vector<std::uint8_t> bad_payload = build_payload({}, bad_tail, &bad_script_end);
        PackageOwner bad_package =
            make_class_package("/Script/Engine", "MaterialInstanceConstant", bad_payload,
                               static_cast<int64_t>(bad_script_end), extra);
        CHECK(bad_package != nullptr);
        if (bad_package != nullptr) {
            bad_package->package.byte_swapped = swapped;
            bad_package->package.summary.byte_swapped = swapped;
            uasset_material_instance_cached_stream_export_info sentinel;
            std::memset(&sentinel, 0x5A, sizeof(sentinel));
            info = sentinel;
            CHECK(uasset_package_decode_material_instance_cached_stream_export(
                      bad_package.get(), kExportIndex, 1U, 1U, &info, nullptr) != UASSET_OK);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
        }

        PackageOwner other = make_class_package("/Script/Engine", "Material", payload,
                                                static_cast<int64_t>(script_end), extra);
        CHECK(other != nullptr);
        if (other != nullptr) {
            other->package.byte_swapped = swapped;
            other->package.summary.byte_swapped = swapped;
            CHECK(uasset_package_decode_material_instance_cached_stream_export(
                      other.get(), kExportIndex, 1U, 1U, &info, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
    CHECK(uasset_package_decode_material_instance_cached_stream_export(
              nullptr, kExportIndex, 1U, 1U, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_cached_stream_decoding();
    test_editor_only_data_lookup();
    test_cached_stream_export_decode();
    test_material_subobjects();
    test_material_instance_cached_stream_export();
    return GFailures == 0 ? 0 : 1;
}
