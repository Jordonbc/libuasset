// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_validation.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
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

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::int32_t kFortniteMainGateVersion = 273;
constexpr std::int32_t kFortniteSeasonGateVersion = 6;
constexpr std::int32_t kUe5ReleaseGateVersion = 55;
constexpr std::int32_t kUe5MainGateVersion = 20;
constexpr std::int32_t kUe5SpecialGateVersion = 5;
constexpr std::int32_t kFortniteReleaseGateVersion = 30;
constexpr std::int32_t kFortniteMainHistoricalVersion = 272;
constexpr std::uintptr_t kProbeFailureSentinelHandle = 0x1234U;
constexpr std::uintptr_t kIncompleteVersionSentinelHandle = 0x5678U;
constexpr std::size_t kDescriptorGuidBytes = 16U;
constexpr std::size_t kDescriptorRelativeBoundsPairBytes = 168U;
constexpr std::size_t kDescriptorAbsoluteFlagBytes = 12U;

PackageOwner make_package(bool swapped, const char* package_name,
                          const std::vector<const char*>& classes) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    if (owner == nullptr)
        return owner;
    std::uint32_t index = 0U;
    if (uasset_package_add_name(owner.get(), "None", &index, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    std::uint32_t core_pkg = 0U;
    std::uint32_t class_name = 0U;
    std::uint32_t engine_pkg = 0U;
    if (uasset_package_add_name(owner.get(), "/Script/CoreUObject", &core_pkg, nullptr) !=
            UASSET_OK ||
        uasset_package_add_name(owner.get(), "Class", &class_name, nullptr) != UASSET_OK ||
        uasset_package_add_name(owner.get(), "/Script/Engine", &engine_pkg, nullptr) != UASSET_OK)
        return PackageOwner(nullptr, uasset_package_release);
    for (std::size_t class_index = 0U; class_index < classes.size(); ++class_index) {
        std::uint32_t object_name = 0U;
        if (uasset_package_add_name(owner.get(), classes[class_index], &object_name, nullptr) !=
            UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
        uasset_import_info imported;
        std::memset(&imported, 0, sizeof(imported));
        imported.class_package.index = static_cast<std::int32_t>(core_pkg);
        imported.class_name.index = static_cast<std::int32_t>(class_name);
        imported.object_name.index = static_cast<std::int32_t>(object_name);
        imported.package_name.index = static_cast<std::int32_t>(engine_pkg);
        imported.has_package_name = 1U;
        imported.outer_index = 0;
        std::uint32_t import_index = 0U;
        if (uasset_package_add_import(owner.get(), &imported, &import_index, nullptr) != UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
        std::uint32_t export_object = 0U;
        const std::string export_name = std::string("Export") + std::to_string(class_index);
        if (uasset_package_add_name(owner.get(), export_name.c_str(), &export_object, nullptr) !=
            UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
        uasset_export_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.class_index = -static_cast<std::int32_t>(import_index) - 1;
        entry.object_name.index = static_cast<std::int32_t>(export_object);
        entry.first_export_dependency = -1;
        const std::vector<std::uint8_t> payload(1U, 0U);
        std::uint32_t export_index = 0U;
        if (uasset_package_add_export(owner.get(), &entry, payload.data(), payload.size(),
                                      &export_index, nullptr) != UASSET_OK)
            return PackageOwner(nullptr, uasset_package_release);
    }
    libuasset::ValueResult<libuasset::FString> parsed =
        libuasset::FString::from_ascii(package_name);
    if (!parsed)
        return PackageOwner(nullptr, uasset_package_release);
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

bool set_registry_metadata(uasset_package* package, const std::string& class_path,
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

std::uint32_t add_name(uasset_package* package, const std::string& text) {
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package, text.c_str(), &index, nullptr) == UASSET_OK);
    return index;
}

void add_import(uasset_package* package, std::uint32_t package_name_index,
                std::uint8_t has_package_name) {
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = 1;
    imported.class_name.index = 2;
    imported.object_name.index = 1;
    imported.package_name.index = static_cast<std::int32_t>(package_name_index);
    imported.has_package_name = has_package_name;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package, &imported, &import_index, nullptr) == UASSET_OK);
}

void add_soft_package_ref(uasset_package* package, std::uint32_t name_index) {
    package->package.soft_package_references.references.push_back(
        libuasset::NameRef{static_cast<std::int32_t>(name_index), 0});
}

void add_modern_soft_path(uasset_package* package, std::uint32_t package_name_index,
                          std::uint32_t asset_name_index) {
    libuasset::SoftObjectPath path;
    path.package_name = libuasset::NameRef{static_cast<std::int32_t>(package_name_index), 0};
    path.asset_name = libuasset::NameRef{static_cast<std::int32_t>(asset_name_index), 0};
    path.sub_path.bytes = "sub";
    package->package.soft_object_paths.entries.push_back(path);
}

void add_legacy_soft_path(uasset_package* package, const std::string& package_path) {
    libuasset::SoftObjectPath path;
    path.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    CHECK(set_fstring(path.legacy_full_path, package_path + ".Asset"));
    package->package.soft_object_paths.entries.push_back(path);
}

struct ProbeState {
    std::vector<std::string> calls;
    std::vector<std::string> existing;
    std::string fail_path;
    uasset_status failure_status = UASSET_OK;
    std::string failure_message;
};

bool contains_text(const std::vector<std::string>& values, const std::string& value) {
    for (const std::string& candidate : values) {
        if (candidate == value)
            return true;
    }
    return false;
}

uasset_status exists_probe(void* user_data, const char* package_path, uint8_t* out_exists,
                           uasset_error* error) {
    ProbeState* state = static_cast<ProbeState*>(user_data);
    state->calls.push_back(package_path != nullptr ? package_path : "");
    if (!state->fail_path.empty() && state->calls.back() == state->fail_path) {
        if (error != nullptr) {
            uasset_error_clear(error);
            error->code = state->failure_status;
            error->severity = UASSET_SEVERITY_ERROR;
            std::snprintf(error->message, sizeof(error->message), "%s",
                          state->failure_message.c_str());
        }
        return state->failure_status;
    }
    *out_exists = contains_text(state->existing, state->calls.back()) ? 1U : 0U;
    return UASSET_OK;
}

struct DescriptorWriter {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }

    void u32(std::uint32_t value) {
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }

    void name(std::uint32_t index) {
        u32(index);
        u32(0U);
    }

    void utf8(const char* text) {
        const std::size_t length = std::strlen(text);
        u32(static_cast<std::uint32_t>(length));
        bytes.insert(bytes.end(), text, text + length);
    }

    void zeros(std::size_t count) {
        static constexpr std::array<std::uint8_t, kDescriptorRelativeBoundsPairBytes> kZeros{};
        bytes.insert(bytes.end(), kZeros.begin(),
                     kZeros.begin() + static_cast<std::ptrdiff_t>(count));
    }
};

std::vector<std::uint8_t> build_actor_descriptor(bool swapped, std::uint32_t actor_package_name,
                                                 std::uint32_t actor_path_name,
                                                 std::uint32_t hlod_package_name,
                                                 std::uint32_t hlod_asset_name,
                                                 std::uint32_t edl_package_name,
                                                 std::uint32_t edl_asset_name) {
    DescriptorWriter writer;
    writer.swapped = swapped;
    writer.u32(0U);
    writer.zeros(kDescriptorGuidBytes);
    writer.zeros(kDescriptorRelativeBoundsPairBytes);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(0U);
    writer.u32(0U);
    writer.u32(0U);
    writer.u32(0U);
    writer.u8(0U);
    writer.name(actor_package_name);
    writer.name(actor_path_name);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(1U);
    writer.name(hlod_package_name);
    writer.name(hlod_asset_name);
    writer.utf8("hlod");
    writer.name(0U);
    writer.zeros(kDescriptorGuidBytes);
    writer.zeros(kDescriptorAbsoluteFlagBytes);
    writer.zeros(kDescriptorGuidBytes);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(1U);
    writer.name(edl_package_name);
    writer.name(edl_asset_name);
    writer.utf8("edl");
    writer.u32(0U);
    return writer.bytes;
}

uasset_world_partition_versions descriptor_versions() {
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    versions.has_fortnite_main = 1U;
    versions.has_fortnite_season = 1U;
    versions.has_ue5_release = 1U;
    versions.has_ue5_main = 1U;
    versions.has_ue5_special = 1U;
    versions.has_fortnite_release = 1U;
    versions.fortnite_main = kFortniteMainGateVersion;
    versions.fortnite_season = kFortniteSeasonGateVersion;
    versions.ue5_release = kUe5ReleaseGateVersion;
    versions.ue5_main = kUe5MainGateVersion;
    versions.ue5_special = kUe5SpecialGateVersion;
    versions.fortnite_release = kFortniteReleaseGateVersion;
    return versions;
}

void test_external_reference_sources(bool swapped) {
    const std::string existing = "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string missing = "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string content_bundle =
        "/Game/__ExternalActors__/ContentBundle/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string edl = "/Game/__ExternalActors__/EDL/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string legacy = "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D9";
    const std::string external_objects =
        "/Game/__ExternalObjects__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string plain = "/Game/Maps/Other";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (package == nullptr)
        return;
    const std::uint32_t n_existing = add_name(package.get(), existing);
    const std::uint32_t n_missing = add_name(package.get(), missing);
    const std::uint32_t n_content_bundle = add_name(package.get(), content_bundle);
    const std::uint32_t n_edl = add_name(package.get(), edl);
    const std::uint32_t n_external_objects = add_name(package.get(), external_objects);
    const std::uint32_t n_plain = add_name(package.get(), plain);
    const std::uint32_t n_asset = add_name(package.get(), "Asset");

    add_import(package.get(), n_missing, 1U);
    add_import(package.get(), n_existing, 1U);
    add_import(package.get(), n_missing, 0U);
    add_import(package.get(), n_external_objects, 1U);
    add_import(package.get(), n_plain, 1U);
    add_soft_package_ref(package.get(), n_missing);
    add_soft_package_ref(package.get(), n_content_bundle);
    add_soft_package_ref(package.get(), n_external_objects);
    add_soft_package_ref(package.get(), n_plain);
    add_modern_soft_path(package.get(), n_existing, n_asset);
    add_modern_soft_path(package.get(), n_edl, n_asset);
    add_modern_soft_path(package.get(), n_missing, n_asset);
    add_modern_soft_path(package.get(), n_plain, n_asset);
    add_modern_soft_path(package.get(), n_external_objects, n_asset);
    add_legacy_soft_path(package.get(), legacy);

    ProbeState probe;
    probe.existing.push_back(existing);
    uasset_ofpa_external_package_report* report = nullptr;
    uasset_ofpa_external_package_missing_info out_of_range;
    std::memset(&out_of_range, 0, sizeof(out_of_range));
    uasset_string sentinel_path = {nullptr, 0U};
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.size() == 5U);
        if (probe.calls.size() == 5U) {
            CHECK(probe.calls[0] == missing && probe.calls[1] == existing &&
                  probe.calls[2] == content_bundle && probe.calls[3] == edl &&
                  probe.calls[4] == legacy);
        }
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.total_reference_count == 8U &&
              info.unique_package_count == 5U && info.existing_package_count == 1U &&
              info.missing_package_count == 4U && info.callback_invoked == 1U);
        CHECK(uasset_ofpa_external_package_report_missing_count(report) == 4U);
        const char* expected_paths[4] = {missing.c_str(), content_bundle.c_str(), edl.c_str(),
                                         legacy.c_str()};
        const std::uint32_t expected_kinds[4] = {
            UASSET_OFPA_EXTERNAL_REFERENCE_IMPORT_TABLE,
            UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_PACKAGE_REFERENCE,
            UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_OBJECT_PATH,
            UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_OBJECT_PATH};
        const std::uint32_t expected_indices[4] = {0U, 1U, 1U, 5U};
        const std::uint32_t expected_counts[4] = {3U, 1U, 1U, 1U};
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            uasset_ofpa_external_package_missing_info missing_info;
            std::memset(&missing_info, 0, sizeof(missing_info));
            uasset_string path = {nullptr, 0U};
            CHECK(uasset_ofpa_external_package_report_get_missing(report, index, &missing_info,
                                                                  &path, nullptr) == UASSET_OK);
            CHECK(missing_info.struct_size == sizeof(missing_info) &&
                  missing_info.source_kind == expected_kinds[index] &&
                  missing_info.source_index == expected_indices[index] &&
                  missing_info.reference_count == expected_counts[index]);
            CHECK(path.data != nullptr && std::string(path.data) == expected_paths[index]);
            uasset_string_release(&path);
        }
        std::memset(&out_of_range, 0x5A, sizeof(out_of_range));
        const uasset_ofpa_external_package_missing_info sentinel = out_of_range;
        CHECK(uasset_ofpa_external_package_report_get_missing(report, 4U, &out_of_range,
                                                              &sentinel_path, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              std::memcmp(&out_of_range, &sentinel, sizeof(out_of_range)) == 0 &&
              sentinel_path.data == nullptr);
        uasset_ofpa_external_package_report_release(report);
    }

    ProbeState failure;
    failure.fail_path = missing;
    failure.failure_status = UASSET_ERROR_IO;
    failure.failure_message = "probe failure";
    uasset_ofpa_external_package_report* sentinel_output =
        reinterpret_cast<uasset_ofpa_external_package_report*>(
            static_cast<std::uintptr_t>(kProbeFailureSentinelHandle));
    uasset_ofpa_external_package_report* output = sentinel_output;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_ofpa_external_packages(
              package.get(), nullptr, exists_probe, &failure, &output, &error) == UASSET_ERROR_IO);
    CHECK(output == sentinel_output && error.code == UASSET_ERROR_IO &&
          std::strstr(error.message, "probe failure") != nullptr);
    CHECK(failure.calls.size() == 1U && failure.calls[0] == missing);

    CHECK(uasset_package_validate_ofpa_external_packages(nullptr, nullptr, exists_probe, nullptr,
                                                         &output,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, nullptr, nullptr,
                                                         &output,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         nullptr, nullptr,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_partition_versions bad_versions;
    std::memset(&bad_versions, 0, sizeof(bad_versions));
    bad_versions.struct_size = 4U;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), &bad_versions, exists_probe,
                                                         nullptr, &output,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_ofpa_external_package_validation_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_ofpa_external_package_validation_info info_sentinel = info;
    CHECK(uasset_ofpa_external_package_report_get_info(nullptr, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&info, &info_sentinel, sizeof(info)) == 0);
    CHECK(uasset_ofpa_external_package_report_missing_count(nullptr) == 0U);
    CHECK(uasset_ofpa_external_package_report_get_missing(nullptr, 0U, &out_of_range,
                                                          &sentinel_path, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_ofpa_external_package_report_release(nullptr);
}

void test_malformed_ofpa_reference_errors(bool swapped) {
    const char* malformed_paths[] = {
        "/Game/__ExternalActors__/Bad", "/Game/__ExternalObjects__/Maps/MyMap/Short",
        "/Game/__ExternalActors__/ContentBundle//Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7",
        "/Game/__ExternalActors__/EDL//Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7"};
    for (const char* malformed : malformed_paths) {
        PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
        CHECK(package != nullptr);
        if (package == nullptr)
            continue;
        add_soft_package_ref(package.get(), add_name(package.get(), malformed));
        ProbeState probe;
        uasset_ofpa_external_package_report* report =
            reinterpret_cast<uasset_ofpa_external_package_report*>(
                static_cast<std::uintptr_t>(kProbeFailureSentinelHandle));
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                             &probe, &report, &error) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(report == reinterpret_cast<uasset_ofpa_external_package_report*>(
                            static_cast<std::uintptr_t>(kProbeFailureSentinelHandle)) &&
              error.code == UASSET_ERROR_MALFORMED_STRUCTURE && probe.calls.empty());
    }
    // Ordinary foreign and valid external-object paths remain outside collection scope.
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (package != nullptr) {
        add_soft_package_ref(package.get(), add_name(package.get(), "/Game/Maps/Other"));
        add_soft_package_ref(package.get(),
                             add_name(package.get(), "/Game/__ExternalObjects__/Maps/MyMap/5/K6/"
                                                     "U13DYS1L4SFVIB861F35D7"));
        ProbeState probe;
        uasset_ofpa_external_package_report* report = nullptr;
        CHECK(uasset_package_validate_ofpa_external_packages(
                  package.get(), nullptr, exists_probe, &probe, &report, nullptr) == UASSET_OK);
        CHECK(report != nullptr && probe.calls.empty());
        if (report != nullptr) {
            uasset_ofpa_external_package_validation_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) ==
                      UASSET_OK &&
                  info.total_reference_count == 0U && info.unique_package_count == 0U);
            uasset_ofpa_external_package_report_release(report);
        }
    }
}

void test_actor_descriptor_external_references(bool swapped) {
    const std::string actor_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
    const std::string hlod_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string edl_package = "/Game/__ExternalActors__/EDL/5/K6/U13DYS1L4SFVIB861F35D9";
    const std::string actor_path = "/Game/Maps/MyMap.MyMap:PersistentLevel.Actor";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (package == nullptr)
        return;
    const std::uint32_t n_actor = add_name(package.get(), actor_package);
    const std::uint32_t n_actor_path = add_name(package.get(), actor_path);
    const std::uint32_t n_hlod = add_name(package.get(), hlod_package);
    const std::uint32_t n_edl = add_name(package.get(), edl_package);
    const std::uint32_t n_hlod_asset = add_name(package.get(), "HlodAsset");
    const std::uint32_t n_edl_asset = add_name(package.get(), "EdlAsset");
    const std::vector<std::uint8_t> descriptor = build_actor_descriptor(
        swapped, n_actor, n_actor_path, n_hlod, n_hlod_asset, n_edl, n_edl_asset);
    const std::string metadata = encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                                 {kFortniteMainGateVersion}, descriptor);
    CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));

    uasset_world_partition_versions versions = descriptor_versions();
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    uasset_error descriptor_error;
    std::memset(&descriptor_error, 0, sizeof(descriptor_error));
    const uasset_status descriptor_status = uasset_package_validate_ofpa_external_packages(
        package.get(), &versions, exists_probe, &probe, &report, &descriptor_error);
    if (descriptor_status != UASSET_OK)
        std::fprintf(stderr, "descriptor validation: %s (%s)\n", descriptor_error.message,
                     descriptor_error.section);
    CHECK(descriptor_status == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.total_reference_count == 3U && info.unique_package_count == 3U &&
              info.existing_package_count == 0U && info.missing_package_count == 3U &&
              info.callback_invoked == 1U);
        CHECK(probe.calls.size() == 3U);
        if (probe.calls.size() == 3U) {
            CHECK(probe.calls[0] == actor_package && probe.calls[1] == hlod_package &&
                  probe.calls[2] == edl_package);
        }
        const char* expected_paths[3] = {actor_package.c_str(), hlod_package.c_str(),
                                         edl_package.c_str()};
        for (std::uint32_t index = 0U; index < 3U; ++index) {
            uasset_ofpa_external_package_missing_info missing_info;
            std::memset(&missing_info, 0, sizeof(missing_info));
            uasset_string path = {nullptr, 0U};
            CHECK(uasset_ofpa_external_package_report_get_missing(report, index, &missing_info,
                                                                  &path, nullptr) == UASSET_OK);
            CHECK(missing_info.source_kind == UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR &&
                  missing_info.source_index == 0U && missing_info.reference_count == 1U);
            CHECK(path.data != nullptr && std::string(path.data) == expected_paths[index]);
            uasset_string_release(&path);
        }
        uasset_ofpa_external_package_report_release(report);
    }

    ProbeState null_probe;
    uasset_ofpa_external_package_report* null_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &null_probe, &null_report,
                                                         nullptr) == UASSET_OK);
    CHECK(null_report != nullptr);
    if (null_report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(null_report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.total_reference_count == 0U && info.unique_package_count == 0U &&
              info.missing_package_count == 0U && info.callback_invoked == 0U);
        CHECK(null_probe.calls.empty() &&
              uasset_ofpa_external_package_report_missing_count(null_report) == 0U);
        uasset_ofpa_external_package_report_release(null_report);
    }

    uasset_world_partition_versions incomplete = versions;
    incomplete.has_ue5_main = 0U;
    ProbeState decode_probe;
    uasset_ofpa_external_package_report* sentinel_output =
        reinterpret_cast<uasset_ofpa_external_package_report*>(
            static_cast<std::uintptr_t>(kIncompleteVersionSentinelHandle));
    uasset_ofpa_external_package_report* output = sentinel_output;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), &incomplete, exists_probe,
                                                         &decode_probe, &output, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(output == sentinel_output && decode_probe.calls.empty());
}

void test_marker_consistency(bool swapped) {
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {"World", "WorldPartition"});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags =
                libuasset::package_flags::kContainsMap | libuasset::package_flags::kContainsMapData;
            package->package.world_tile_info.present = true;
            uasset_ofpa_package_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.struct_size == sizeof(report) && report.issue_flags == 0U);
            CHECK(report.export_count == 2U && report.world_export_count == 1U &&
                  report.world_partition_export_count == 1U && report.contains_map == 1U &&
                  report.contains_map_data == 1U && report.has_world_tile == 1U &&
                  report.has_world_export == 1U && report.has_world_partition_export == 1U);
            CHECK(report.has_actor_registry_metadata == 0U && report.package_path_is_ofpa == 0U &&
                  report.external_package_existence_unverified == 1U);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags = libuasset::package_flags::kContainsMap;
            package->package.world_tile_info.present = true;
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags == UASSET_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT);
            CHECK(report.contains_map == 1U && report.world_export_count == 0U &&
                  report.has_world_tile == 1U);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {"World", "WorldPartition"});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.summary.package_flags = 0U;
            package->package.world_tile_info.present = true;
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags ==
                  (UASSET_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG |
                   UASSET_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG |
                   UASSET_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG));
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
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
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
            const std::string metadata =
                encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                {kFortniteMainGateVersion}, {0xAAU, 0xBBU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags == 0U && report.package_path_is_ofpa == 1U &&
                  report.package_path_kind == UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS &&
                  report.package_path_scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED &&
                  report.package_path_has_scheme == 1U);
            CHECK(report.has_actor_registry_metadata == 1U &&
                  report.actor_registry_object_index == 0U &&
                  report.actor_metadata_version_count == 1U &&
                  report.actor_metadata_known_version_count == 1U &&
                  report.actor_metadata_unknown_version_count == 0U &&
                  report.actor_metadata_historical_gate_count == 0U &&
                  report.descriptor_size == 2U && report.actor_registry_opaque_required == 1U &&
                  report.actor_registry_consistency_checked == 0U);
        }
    }
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags ==
                      UASSET_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY &&
                  report.has_actor_registry_metadata == 0U);
        }
    }
    {
        PackageOwner package = make_package(swapped, object_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags == 0U && report.package_path_is_ofpa == 1U &&
                  report.package_path_kind == UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS &&
                  report.package_path_scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
        }
    }
    {
        PackageOwner package =
            make_package(swapped, "/Game/__ExternalActors__/Maps/MyMap/Short", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags == UASSET_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH);
        }
    }
    {
        PackageOwner package = make_package(swapped, "/Game/Map", {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::string metadata =
                encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                {kFortniteMainHistoricalVersion}, {0xCCU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags ==
                  UASSET_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE);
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
            const std::string metadata = encode_metadata({unknown}, {1}, {0xDDU, 0xEEU, 0xFFU});
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
            uasset_ofpa_package_validation report;
            std::memset(&report, 0, sizeof(report));
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) == UASSET_OK);
            CHECK(report.issue_flags == 0U && report.actor_metadata_unknown_version_count == 1U &&
                  report.actor_registry_opaque_required == 1U && report.descriptor_size == 3U);
        }
    }
    {
        PackageOwner package = make_package(swapped, actor_package.c_str(), {});
        CHECK(package != nullptr);
        if (package != nullptr) {
            CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", "not-base64!"));
            uasset_ofpa_package_validation report;
            std::memset(&report, 0x5A, sizeof(report));
            const uasset_ofpa_package_validation sentinel = report;
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report,
                                                                nullptr) ==
                      UASSET_ERROR_MALFORMED_STRUCTURE &&
                  std::memcmp(&report, &sentinel, sizeof(report)) == 0);
            CHECK(uasset_package_validate_ofpa_package_metadata(
                      nullptr, nullptr, &report, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_validate_ofpa_package_metadata(
                      package.get(), nullptr, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            uasset_world_partition_versions bad_versions;
            std::memset(&bad_versions, 0, sizeof(bad_versions));
            bad_versions.struct_size = 4U;
            CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), &bad_versions,
                                                                &report, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_marker_consistency(is_swapped);
        test_ofpa_package_and_registry(is_swapped);
        test_external_reference_sources(is_swapped);
        test_malformed_ofpa_reference_errors(is_swapped);
        test_actor_descriptor_external_references(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
