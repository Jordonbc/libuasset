// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "package/package.h"
#include "package/package_writer_validation.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t GFortniteMainA = 0x601D1886U;
constexpr std::uint32_t GFortniteMainB = 0xAC644F84U;
constexpr std::uint32_t GFortniteMainC = 0xAA16D3DEU;
constexpr std::uint32_t GFortniteMainD = 0x0DEAC7D6U;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

Bytes write_ok(uasset_package* package, uasset_error& error) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    const CBuffer guard(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr);
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << "write failed: status=" << status << " msg=" << error.message << '\n';
        return {};
    }
    return Bytes(data, data + size);
}

CPackage open_verify(const Bytes& bytes, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
}

CPackage build_package(bool swapped) {
    CPackage package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    const recon_bytes value = re_nested_value("writer validation payload", swapped ? 1 : 0);
    const recon_bytes first = re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(re_add_exports(package.get(), &first, nullptr, 0U) == UASSET_OK);
    return package;
}

void test_late_custom_version_and_duplicate_warning(bool swapped) {
    const libuasset::Guid fortnite_main{GFortniteMainA, GFortniteMainB, GFortniteMainC,
                                        GFortniteMainD};
    {
        CPackage package = build_package(swapped);
        libuasset::SoftObjectPath path_entry;
        path_entry.package_name.index = 1;
        path_entry.asset_name.index = 5;
        path_entry.sub_path.bytes = "sub";
        package->package.soft_object_paths.entries.push_back(path_entry);
        libuasset::CustomVersionEntry custom;
        custom.key = fortnite_main;
        custom.version = 273;
        package->package.summary.custom_versions.entries().push_back(custom);
        libuasset::HeaderBlobs blobs;
        blobs.has_soft_paths_field = true;
        blobs.soft_paths = {1U};
        std::vector<libuasset::UsedCustomVersion> used;
        libuasset::collect_writer_custom_version_usage(package->package, blobs, used);
        CHECK(used.size() == 1U);
        if (used.size() == 1U) {
            CHECK(used[0].key == fortnite_main && used[0].present && used[0].version == 273);
        }
        libuasset::PackageSummary missing = package->package.summary;
        missing.custom_versions.entries().clear();
        const libuasset::Status missing_status =
            libuasset::validate_used_custom_versions(missing, used, 0U);
        CHECK(!missing_status.has_value());
        if (!missing_status) {
            CHECK(missing_status.error().category == libuasset::ErrorCategory::preservation);
            CHECK(missing_status.error().has_offset);
            CHECK(missing_status.error().path.find("custom-versions/") == 0U);
            CHECK(missing_status.error().limit == "present-in-final-summary");
            CHECK(missing_status.error().no_output);
        }
    }

    {
        const libuasset::Guid delayed_key{0x11223345U, 0x55667789U, 0x99AABBCCU, 0xDDEEFF01U};
        CPackage package = build_package(swapped);
        libuasset::SoftObjectPath path_entry;
        path_entry.package_name.index = 1;
        path_entry.asset_name.index = 5;
        path_entry.sub_path.bytes = "gate";
        package->package.soft_object_paths.entries.push_back(path_entry);
        libuasset::CustomVersionEntry fortnite;
        fortnite.key = fortnite_main;
        fortnite.version = 273;
        package->package.summary.custom_versions.entries().push_back(fortnite);
        uasset_custom_version_key public_key{delayed_key.a, delayed_key.b, delayed_key.c,
                                             delayed_key.d};
        CHECK(uasset_custom_version_register(public_key, "DelayedBoundTestKey", 17, 1U, nullptr) ==
              UASSET_OK);
        const libuasset::Status held =
            libuasset::validate_custom_version(delayed_key, 100, nullptr);
        CHECK(!held.has_value());
        package->package.summary.custom_versions.add(
            libuasset::CustomVersionEntry{delayed_key, 100, libuasset::FString::empty(), false});
        uasset_error error;
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        const uasset_status status =
            uasset_package_write_memory(package.get(), nullptr, &data, &size, &error);
        CHECK(status == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(data == nullptr && size == 0U);
        CHECK(error.no_output == 1U && error.has_custom_version == 1U);
        CHECK(error.custom_version_stored == 100 && error.custom_version_bound == 17);
        CHECK(std::string(error.path).find("custom-versions/") == 0U);
        CHECK(error.has_offset == 1U);
    }

    {
        uasset_error error;
        CPackage package = build_package(swapped);
        const recon_bytes value = re_nested_value("duplicate export payload", swapped ? 1 : 0);
        const recon_bytes duplicate =
            re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
        uasset_export_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_index = -2;
        info.object_name.index = 5;
        info.first_export_dependency = -1;
        info.script_serialization_end_offset = static_cast<std::int64_t>(duplicate.script_end);
        std::uint32_t index = 0U;
        CHECK(uasset_package_add_export(package.get(), &info, duplicate.data, duplicate.size,
                                        &index, nullptr) == UASSET_OK);
        const Bytes written = write_ok(package.get(), error);
        CHECK(!written.empty());
        if (!written.empty()) {
            CPackage reopened = open_verify(written, error);
            CHECK(reopened != nullptr);
            if (reopened) {
                bool warning = false;
                for (const libuasset::Diagnostic& diagnostic :
                     reopened->package.diagnostics.items()) {
                    if (diagnostic.message.find("Duplicate") != std::string::npos) {
                        warning = true;
                    }
                }
                CHECK(warning);
            }
        }
    }
}

void test_world_tile_write_reopen(bool swapped, const char* path) {
    (void)path;
    uasset_error error;
    CPackage package = build_package(swapped);
    libuasset::WorldTileInfoSection section;
    section.present = true;
    section.info.position_x = 3;
    section.info.position_y = -4;
    section.info.position_z = 5;
    section.info.bounds = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
    section.info.layer.name = libuasset::FString::from_ascii("LayerA");
    section.info.layer.reserved0 = 11;
    section.info.layer.reserved1_x = 12;
    section.info.layer.reserved1_y = 13;
    section.info.layer.streaming_distance = 14;
    section.info.layer.distance_streaming_enabled = true;
    section.info.hide_in_tile_view = true;
    section.info.parent_tile_package_name = libuasset::FString::from_ascii("/Game/Parent");
    section.info.z_order = 7;
    libuasset::WorldTileLodInfo lod;
    lod.relative_streaming_distance = 99;
    lod.reserved0 = 1.5F;
    lod.reserved1 = 2.5F;
    lod.reserved2 = 8;
    lod.reserved3 = 9;
    section.info.lod_info.push_back(lod);
    package->package.world_tile_info = section;
    const Bytes baseline = write_ok(package.get(), error);
    CHECK(!baseline.empty());
    if (baseline.empty()) {
        return;
    }
    CPackage reopened = open_verify(baseline, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    CHECK(reopened->package.world_tile_info.present);
    CHECK(reopened->package.summary.world_tile_info_data_offset > 0);
    CHECK(reopened->package.world_tile_info.info.position_x == 3);
    CHECK(reopened->package.world_tile_info.info.position_y == -4);
    CHECK(reopened->package.world_tile_info.info.layer.name.to_utf8() == "LayerA");
    CHECK(reopened->package.world_tile_info.info.parent_tile_package_name.to_utf8() ==
          "/Game/Parent");
    CHECK(reopened->package.world_tile_info.info.lod_info.size() == 1U);
    if (!reopened->package.world_tile_info.info.lod_info.empty()) {
        CHECK(reopened->package.world_tile_info.info.lod_info[0].relative_streaming_distance == 99);
    }
    const Bytes untouched = write_ok(reopened.get(), error);
    CHECK(untouched == baseline);
    reopened->package.world_tile_info.info.position_x = 77;
    reopened->package.world_tile_modified = true;
    const Bytes edited = write_ok(reopened.get(), error);
    CHECK(!edited.empty());
    if (!edited.empty()) {
        CPackage after_edit = open_verify(edited, error);
        CHECK(after_edit != nullptr);
        if (after_edit) {
            CHECK(after_edit->package.world_tile_info.info.position_x == 77);
        }
    }
    CPackage gated = build_package(swapped);
    gated->package.world_tile_info.present = true;
    gated->package.summary.versions.ue4 =
        static_cast<std::int32_t>(libuasset::ue4_version::kWorldLevelInfo) - 1;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(gated.get(), nullptr, &data, &size, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr && size == 0U);
    CHECK(error.no_output == 1U && error.has_offset == 1U);
    CHECK(std::string(error.section) == "world-tile-info");
    CHECK(std::string(error.message).find("world-level") != std::string::npos);
    const std::string limit_text(error.limit);
    CHECK(limit_text.find("522") != std::string::npos ||
          limit_text.find("FileVersionUE4") != std::string::npos);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    test_late_custom_version_and_duplicate_warning(false);
    test_late_custom_version_and_duplicate_warning(true);
    test_world_tile_write_reopen(false, argv[1]);
    test_world_tile_write_reopen(true, argv[1]);
    std::error_code ignored;
    std::filesystem::remove(argv[1], ignored);
    return GFailures == 0 ? 0 : 1;
}
