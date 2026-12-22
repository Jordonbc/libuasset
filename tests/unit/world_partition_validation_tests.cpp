#include <libuasset/libuasset_world_partition.h>
#include <libuasset/libuasset_world_partition_descriptor.h>
#include <libuasset/libuasset_world_partition_validation.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "base64.h"
#include "c_api_internal.h"
#include "versioning.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

PackageOwner make_package(bool swapped, const char* package_name,
                          const std::vector<const char*>& classes) {
    PackageOwner owner(lu_package_create(nullptr), lu_package_release);
    if (owner == nullptr)
        return owner;
    std::uint32_t index = 0U;
    if (lu_package_add_name(owner.get(), "None", &index, nullptr) != LU_OK)
        return PackageOwner(nullptr, lu_package_release);
    std::uint32_t core_pkg = 0U;
    std::uint32_t class_name = 0U;
    std::uint32_t engine_pkg = 0U;
    if (lu_package_add_name(owner.get(), "/Script/CoreUObject", &core_pkg, nullptr) != LU_OK ||
        lu_package_add_name(owner.get(), "Class", &class_name, nullptr) != LU_OK ||
        lu_package_add_name(owner.get(), "/Script/Engine", &engine_pkg, nullptr) != LU_OK)
        return PackageOwner(nullptr, lu_package_release);
    for (std::size_t class_index = 0U; class_index < classes.size(); ++class_index) {
        std::uint32_t object_name = 0U;
        if (lu_package_add_name(owner.get(), classes[class_index], &object_name, nullptr) !=
            LU_OK)
            return PackageOwner(nullptr, lu_package_release);
        lu_import_info imported;
        std::memset(&imported, 0, sizeof(imported));
        imported.class_package.index = static_cast<std::int32_t>(core_pkg);
        imported.class_name.index = static_cast<std::int32_t>(class_name);
        imported.object_name.index = static_cast<std::int32_t>(object_name);
        imported.package_name.index = static_cast<std::int32_t>(engine_pkg);
        imported.has_package_name = 1U;
        imported.outer_index = 0;
        std::uint32_t import_index = 0U;
        if (lu_package_add_import(owner.get(), &imported, &import_index, nullptr) != LU_OK)
            return PackageOwner(nullptr, lu_package_release);
        std::uint32_t export_object = 0U;
        const std::string export_name = std::string("Export") + std::to_string(class_index);
        if (lu_package_add_name(owner.get(), export_name.c_str(), &export_object, nullptr) !=
            LU_OK)
            return PackageOwner(nullptr, lu_package_release);
        lu_export_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.class_index = -static_cast<std::int32_t>(import_index) - 1;
        entry.object_name.index = static_cast<std::int32_t>(export_object);
        entry.first_export_dependency = -1;
        const std::vector<std::uint8_t> payload(1U, 0U);
        std::uint32_t export_index = 0U;
        if (lu_package_add_export(owner.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != LU_OK)
            return PackageOwner(nullptr, lu_package_release);
    }
    libuasset::ValueResult<libuasset::FString> parsed =
        libuasset::FString::from_ascii(package_name);
    if (!parsed)
        return PackageOwner(nullptr, lu_package_release);
    owner->package.summary.package_name = *parsed;
    owner->package.summary.versions.ue4 = 522;
    owner->package.summary.versions.ue5 = 1018;
    owner->package.byte_swapped = swapped;
    owner->package.summary.byte_swapped = swapped;
    return owner;
}

bool set_fstring(libuasset::FString& out, const std::string& text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed)
        return false;
    out = *parsed;
    return true;
}

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t byte = 0U; byte < 4U; ++byte)
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
}

std::string encode_metadata(const std::vector<libuasset::Guid>& keys,
                            const std::vector<std::int32_t>& versions,
                            const std::vector<std::uint8_t>& descriptor) {
    std::vector<std::uint8_t> raw;
    put_word(raw, static_cast<std::uint32_t>(keys.size()));
    for (std::size_t index = 0U; index < keys.size(); ++index) {
        put_word(raw, keys[index].a);
        put_word(raw, keys[index].b);
        put_word(raw, keys[index].c);
        put_word(raw, keys[index].d);
        put_word(raw, static_cast<std::uint32_t>(versions[index]));
    }
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    return libuasset::encode_base64(raw);
}

bool set_registry_metadata(lu_package* package, const std::string& class_path,
                           const std::string& metadata) {
    package->package.asset_registry.present = true;
    package->package.asset_registry.objects.resize(1U);
    libuasset::RegistryObjectEntry& entry = package->package.asset_registry.objects[0];
    entry.tags.resize(2U);
    if (!set_fstring(entry.tags[0].key, "ActorMetaDataClass") ||
        !set_fstring(entry.tags[0].value, class_path) ||
        !set_fstring(entry.tags[1].key, "ActorMetaData") ||
        !set_fstring(entry.tags[1].value, metadata))
        return false;
    return true;
}

void test_marker_consistency(bool swapped) {
    {
        PackageOwner package =
            make_package(swapped, "/Game/Map", {"World", "WorldPartition"});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags =
                libuasset::package_flags::kContainsMap |
                libuasset::package_flags::kContainsMapData;
            package->package.world_tile_info.present = true;
            lu_ofpa_package_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.struct_size == sizeof(report) && report.issue_flags == 0U);
            CHECK(report.export_count == 2U && report.world_export_count == 1U &&
                  report.world_partition_export_count == 1U && report.contains_map == 1U &&
                  report.contains_map_data == 1U && report.has_world_tile == 1U &&
                  report.has_world_export == 1U && report.has_world_partition_export == 1U);
            CHECK(report.has_actor_registry_metadata == 0U &&
                  report.package_path_is_ofpa == 0U &&
                  report.external_package_existence_unverified == 1U);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags = libuasset::package_flags::kContainsMap;
            package->package.world_tile_info.present = true;
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags ==
                  LU_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT);
            CHECK(report.contains_map == 1U && report.world_export_count == 0U &&
                  report.has_world_tile == 1U);
        }
    }
    {
        PackageOwner package =
            make_package(swapped, "/Game/Map", {"World", "WorldPartition"});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags = 0U;
            package->package.world_tile_info.present = true;
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags ==
                  (LU_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG |
                   LU_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG |
                   LU_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG));
            CHECK(report.contains_map == 0U && report.world_export_count == 1U &&
                  report.world_partition_export_count == 1U);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags = libuasset::package_flags::kContainsMapData;
            package->package.world_tile_info.present = true;
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags == 0U && report.contains_map == 0U &&
                  report.contains_map_data == 1U && report.has_world_tile == 1U);
        }
    }
}

void test_ofpa_package_and_registry(bool swapped) {
    const std::string actor_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string object_package =
        "/Game/__ExternalObjects__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::string metadata = encode_metadata(
                {libuasset::kFortniteMainBranchObjectVersionKey}, {273}, {0xAAU, 0xBBU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags == 0U && report.package_path_is_ofpa == 1U &&
                  report.package_path_kind == LU_OFPA_PACKAGE_EXTERNAL_ACTORS &&
                  report.package_path_scheme == LU_OFPA_PACKAGING_SCHEME_REDUCED &&
                  report.package_path_has_scheme == 1U);
            CHECK(report.has_actor_registry_metadata == 1U &&
                  report.actor_registry_object_index == 0U &&
                  report.actor_metadata_version_count == 1U &&
                  report.actor_metadata_known_version_count == 1U &&
                  report.actor_metadata_unknown_version_count == 0U &&
                  report.actor_metadata_historical_gate_count == 0U &&
                  report.descriptor_size == 2U &&
                  report.actor_registry_opaque_required == 1U &&
                  report.actor_registry_consistency_checked == 0U);
        }
    }
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags ==
                      LU_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY &&
                  report.has_actor_registry_metadata == 0U);
        }
    }
    {
        PackageOwner package = make_package(swapped, object_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags == 0U && report.package_path_is_ofpa == 1U &&
                  report.package_path_kind == LU_OFPA_PACKAGE_EXTERNAL_OBJECTS &&
                  report.package_path_scheme == LU_OFPA_PACKAGING_SCHEME_REDUCED);
        }
    }
    {
        PackageOwner package =
            make_package(swapped, "/Game/__ExternalActors__/Maps/MyMap/Short", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags ==
                  LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::string metadata = encode_metadata(
                {libuasset::kFortniteMainBranchObjectVersionKey}, {272}, {0xCCU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags ==
                  LU_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE);
            CHECK(report.has_actor_registry_metadata == 1U &&
                  report.actor_metadata_historical_gate_count == 1U &&
                  report.actor_registry_opaque_required == 1U);
        }
    }
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            const libuasset::Guid unknown{1U, 2U, 3U, 4U};
            const std::string metadata =
                encode_metadata({unknown}, {1}, {0xDDU, 0xEEU, 0xFFU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            lu_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) == LU_OK);
            CHECK(report.issue_flags == 0U &&
                  report.actor_metadata_unknown_version_count == 1U &&
                  report.actor_registry_opaque_required == 1U &&
                  report.descriptor_size == 3U);
        }
    }
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", "not-base64!"));
            lu_ofpa_package_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            const lu_ofpa_package_validation sentinel = report;
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                            nullptr) ==
                      LU_ERROR_MALFORMED_STRUCTURE &&
                  std::memcmp(&report, &sentinel, sizeof(report)) == 0);
            CHECK(lu_package_validate_ofpa_package_metadata(nullptr, nullptr, &report, nullptr) ==
                  LU_ERROR_INVALID_ARGUMENT);
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), nullptr, nullptr,
                                                            nullptr) ==
                  LU_ERROR_INVALID_ARGUMENT);
            lu_world_partition_versions bad_versions;
            std::memset(&bad_versions, 0, sizeof(bad_versions));
            bad_versions.struct_size = 4U;
            CHECK(lu_package_validate_ofpa_package_metadata(package.get(), &bad_versions,
                                                            &report, nullptr) ==
                  LU_ERROR_INVALID_ARGUMENT);
        }
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_marker_consistency(is_swapped);
        test_ofpa_package_and_registry(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
