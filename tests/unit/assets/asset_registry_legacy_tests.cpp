// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/asset_registry.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package_sections.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::size_t GSectionPrefix = 16U;

struct Writer {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }

    void u32(std::uint32_t value) {
        for (std::size_t index = 0U; index < 4U; ++index) {
            const unsigned shift = static_cast<unsigned>(swapped ? 3U - index : index) * 8U;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }

    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }

    void fstring(const char* text) {
        const std::size_t length = std::strlen(text);
        u32(static_cast<std::uint32_t>(length + 1U));
        for (std::size_t index = 0U; index < length; ++index) {
            bytes.push_back(static_cast<std::uint8_t>(text[index]));
        }
        bytes.push_back(0U);
    }
};

std::vector<std::uint8_t> build_main_record(bool swapped, bool empty_objects) {
    Writer writer;
    writer.swapped = swapped;
    if (empty_objects) {
        writer.i32(0);
        return writer.bytes;
    }
    writer.i32(1); /* ObjectCount begins at section start when offset field is absent. */
    writer.fstring("/Game/Test/TestAsset");
    writer.fstring("Blueprint");
    writer.i32(1); /* TagCount. */
    writer.fstring("Key");
    writer.fstring("Value");
    return writer.bytes;
}

libuasset::Status read_section(const std::vector<std::uint8_t>& section_bytes, bool swapped,
                               std::int32_t ue4, bool filter_editor_only,
                               libuasset::AssetRegistrySection& out) {
    std::vector<std::uint8_t> buffer(GSectionPrefix, 0U);
    buffer.insert(buffer.end(), section_bytes.begin(), section_bytes.end());
    libuasset::BinaryReader reader(buffer, swapped);
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = ue4;
    versions.ue5 = 1018;
    versions.licensee = 0;
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    return out.read(reader, static_cast<std::int32_t>(GSectionPrefix), versions, 2, 1, names,
                    buffer.size(), limits, diagnostics, filter_editor_only);
}

void check_parsed_section(const libuasset::AssetRegistrySection& section, bool empty_objects) {
    CHECK(section.present);
    CHECK(!section.has_dependency_offset_field);
    CHECK(section.dependency_data_offset == -1);
    CHECK(!section.dependency.present);
    CHECK(section.dependency.import_used_in_game.num_bits == 0);
    CHECK(section.dependency.soft_package_used_in_game.num_bits == 0);
    if (empty_objects) {
        CHECK(section.objects.empty());
        CHECK(section.end_offset == GSectionPrefix + 4U);
    } else {
        CHECK(section.objects.size() == 1U);
        if (section.objects.size() == 1U) {
            const libuasset::RegistryObjectEntry& object = section.objects[0];
            CHECK(object.object_path.to_utf8() == "/Game/Test/TestAsset");
            CHECK(object.object_class_name.to_utf8() == "Blueprint");
            CHECK(object.tags.size() == 1U);
            if (object.tags.size() == 1U) {
                CHECK(object.tags[0].key.to_utf8() == "Key");
                CHECK(object.tags[0].value.to_utf8() == "Value");
            }
        }
        CHECK(section.end_offset > GSectionPrefix + 4U);
    }
}

void check_effective_defaults(const libuasset::AssetRegistrySection& section) {
    uasset_package handle;
    handle.package.asset_registry = section;
    handle.package.imports.entries().resize(2U);
    handle.package.soft_package_references.references.resize(1U);
    handle.package.summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    std::uint8_t used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              &handle, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &used, &error) ==
              UASSET_OK &&
          used == 1U);
    used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              &handle, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 1U, &used, &error) ==
              UASSET_OK &&
          used == 1U);
    used = 9U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              &handle, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 0U, &used, &error) ==
              UASSET_OK &&
          used == 1U);
    used = 77U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              &handle, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 2U, &used, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          used == 77U);
    used = 77U;
    CHECK(uasset_package_get_asset_registry_effective_used_in_game(
              &handle, UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME, 1U, &used, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          used == 77U);
}

void test_pre_dependency_and_filtered_formats(void) {
    for (const bool swapped : {false, true}) {
        for (const bool empty_objects : {false, true}) {
            const std::vector<std::uint8_t> section_bytes =
                build_main_record(swapped, empty_objects);

            libuasset::AssetRegistrySection pre_dependency;
            CHECK(read_section(section_bytes, swapped, 520, false, pre_dependency).has_value());
            check_parsed_section(pre_dependency, empty_objects);
            check_effective_defaults(pre_dependency);

            libuasset::AssetRegistrySection filtered;
            CHECK(read_section(section_bytes, swapped, 521, true, filtered).has_value());
            check_parsed_section(filtered, empty_objects);
            check_effective_defaults(filtered);
        }
    }
}

} // namespace

int main() {
    test_pre_dependency_and_filtered_formats();
    return GFailures == 0 ? 0 : 1;
}
