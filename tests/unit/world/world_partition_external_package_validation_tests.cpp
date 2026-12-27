// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_validation.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
#include "core/versioning.h"
#include "support/allocation/allocation_failure_support.h"

namespace libuasset::c_api_detail {
uasset_status collect_ofpa_descriptor_references(const uasset_package* package,
                                                 const uasset_wp_actor_descriptor_info* info,
                                                 uasset_ofpa_external_package_report** out_report,
                                                 uasset_error* error);
}

namespace {

constexpr long kValidationFailurePointLimit = 64;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::int32_t kFortniteMainGateVersion = 273;
constexpr std::int32_t kFortniteSeasonGateVersion = 6;
constexpr std::int32_t kUe5ReleaseGateVersion = 55;
constexpr std::int32_t kUe5MainGateVersion = 20;
constexpr std::int32_t kPreSoftPathFortniteMainVersion = 98;
constexpr std::size_t kGuidBytes = 16U;
constexpr std::size_t kBoundsValidityVectorBytes = 52U;
constexpr std::uintptr_t kSentinelHandle = 0x1234U;

constexpr const char* kExistingPath =
    "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7";
constexpr const char* kMissingPath =
    "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";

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

std::uint32_t add_name(uasset_package* package, const std::string& text) {
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package, text.c_str(), &index, nullptr) == UASSET_OK);
    return index;
}

void add_import(uasset_package* package, std::uint32_t package_name_index,
                std::uint8_t has_package_name, std::int32_t outer_index,
                std::uint32_t object_name_index) {
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = 1;
    imported.class_name.index = 2;
    imported.object_name.index = static_cast<std::int32_t>(object_name_index);
    imported.package_name.index = static_cast<std::int32_t>(package_name_index);
    imported.has_package_name = has_package_name;
    imported.outer_index = outer_index;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package, &imported, &import_index, nullptr) == UASSET_OK);
}

void add_soft_package_ref(uasset_package* package, std::uint32_t name_index) {
    package->package.soft_package_references.references.push_back(
        libuasset::NameRef{static_cast<std::int32_t>(name_index), 0});
}

void add_legacy_fname_soft_path(uasset_package* package, std::uint32_t asset_path_name) {
    libuasset::SoftObjectPath path;
    path.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    path.legacy_asset_path = libuasset::NameRef{static_cast<std::int32_t>(asset_path_name), 0};
    CHECK(set_fstring(path.legacy_sub_path, "Sub"));
    package->package.soft_object_paths.entries.push_back(path);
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

struct ProbeState {
    std::vector<std::string> calls;
    std::vector<std::string> existing;
    std::string fail_path;
    uasset_status failure_status = UASSET_OK;
    uasset_status failure_error_code = UASSET_OK;
    std::string failure_message;
    std::string failure_section;
};

uasset_status exists_probe(void* user_data, const char* package_path, uint8_t* out_exists,
                           uasset_error* error) {
    ProbeState* state = static_cast<ProbeState*>(user_data);
    state->calls.push_back(package_path != nullptr ? package_path : "");
    if (!state->fail_path.empty() && state->calls.back() == state->fail_path) {
        if (error != nullptr) {
            uasset_error_clear(error);
            error->code = state->failure_error_code;
            error->severity = UASSET_SEVERITY_ERROR;
            std::snprintf(error->message, sizeof(error->message), "%s",
                          state->failure_message.c_str());
            std::snprintf(error->section, sizeof(error->section), "%s",
                          state->failure_section.c_str());
        }
        return state->failure_status;
    }
    bool exists = false;
    for (const std::string& candidate : state->existing) {
        if (candidate == state->calls.back()) {
            exists = true;
            break;
        }
    }
    *out_exists = exists ? 1U : 0U;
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
        bytes.insert(bytes.end(), count, 0U);
    }
};

std::vector<std::uint8_t> build_soft_path_descriptor(bool swapped, std::uint32_t actor_package_name,
                                                     std::uint32_t actor_path_name,
                                                     std::uint32_t hlod_package_name,
                                                     std::uint32_t hlod_asset_name,
                                                     std::uint32_t edl_package_name,
                                                     std::uint32_t edl_asset_name) {
    DescriptorWriter writer;
    writer.swapped = swapped;
    writer.u32(0U);
    writer.name(0U);
    writer.name(0U);
    writer.zeros(kGuidBytes);
    writer.zeros(168U);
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
    writer.zeros(kGuidBytes);
    writer.zeros(12U);
    writer.zeros(kGuidBytes);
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

std::vector<std::uint8_t> build_hard_fname_descriptor(bool swapped,
                                                      std::uint32_t actor_package_name,
                                                      std::uint32_t actor_path_name,
                                                      std::uint32_t hlod_layer_name) {
    DescriptorWriter writer;
    writer.swapped = swapped;
    writer.u32(0U);
    writer.name(0U);
    writer.name(0U);
    writer.zeros(kGuidBytes);
    writer.zeros(kGuidBytes);
    writer.zeros(kBoundsValidityVectorBytes);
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
    writer.name(hlod_layer_name);
    writer.name(0U);
    writer.zeros(kGuidBytes);
    writer.zeros(kGuidBytes);
    writer.u8(0U);
    writer.u8(0U);
    writer.u8(0U);
    return writer.bytes;
}

uasset_world_partition_versions descriptor_versions(std::int32_t fortnite_main) {
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    versions.has_fortnite_main = 1U;
    versions.has_fortnite_season = 1U;
    versions.has_ue5_release = 1U;
    versions.has_ue5_main = 1U;
    versions.fortnite_main = fortnite_main;
    versions.fortnite_season = kFortniteSeasonGateVersion;
    versions.ue5_release = kUe5ReleaseGateVersion;
    versions.ue5_main = kUe5MainGateVersion;
    return versions;
}

void test_import_package_only_and_chain(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    const std::uint32_t n_missing = add_name(package.get(), kMissingPath);
    add_import(package.get(), n_missing, 0U, 0, n_missing);
    add_import(package.get(), 0U, 0U, -1, 0U);
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.size() == 1U && probe.calls[0] == kMissingPath);
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.total_reference_count == 2U && info.unique_package_count == 1U &&
              info.missing_package_count == 1U);
        uasset_ofpa_external_package_missing_info missing;
        std::memset(&missing, 0, sizeof(missing));
        uasset_string path = {nullptr, 0U};
        CHECK(uasset_ofpa_external_package_report_get_missing(report, 0U, &missing, &path,
                                                              nullptr) == UASSET_OK);
        CHECK(missing.source_kind == UASSET_OFPA_EXTERNAL_REFERENCE_IMPORT_TABLE &&
              missing.source_index == 0U && missing.reference_count == 2U);
        CHECK(path.data != nullptr && std::string(path.data) == kMissingPath);
        uasset_string_release(&path);
        uasset_ofpa_external_package_report_release(report);
    }
}

void test_import_outer_link_errors(bool swapped) {
    const std::int32_t links[] = {INT32_MIN, 2};
    const char* messages[] = {"Import outer chain is out of range",
                              "Import outer chain export link is out of range"};
    for (std::size_t index = 0U; index < 2U; ++index) {
        PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
        CHECK(package != nullptr);
        if (!package)
            continue;
        const std::uint32_t name_index = add_name(package.get(), kMissingPath);
        add_import(package.get(), name_index, 0U, links[index], name_index);
        ProbeState probe;
        uasset_ofpa_external_package_report* report = nullptr;
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                             &probe, &report, &error) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(report == nullptr && error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::strcmp(error.message, messages[index]) == 0 && probe.calls.empty());
    }
}

void test_case_variant_dedup(bool swapped) {
    const std::string mixed = "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string folded = "/Game/__ExternalActors__/Maps/MyMap/5/K6/u13dys1l4sfvib861f35d8";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), mixed));
    add_soft_package_ref(package.get(), add_name(package.get(), folded));
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.size() == 1U && probe.calls[0] == mixed);
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.total_reference_count == 2U && info.unique_package_count == 1U &&
              info.missing_package_count == 1U);
        uasset_ofpa_external_package_missing_info missing;
        std::memset(&missing, 0, sizeof(missing));
        uasset_string path = {nullptr, 0U};
        CHECK(uasset_ofpa_external_package_report_get_missing(report, 0U, &missing, &path,
                                                              nullptr) == UASSET_OK);
        CHECK(missing.reference_count == 2U && path.data != nullptr &&
              std::string(path.data) == mixed);
        uasset_string_release(&path);
        uasset_ofpa_external_package_report_release(report);
    }
}

void test_legacy_fname_soft_path_colon_stripping(bool swapped) {
    const std::string path_with_sub = std::string(kMissingPath) + ":Actor.Sub";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_legacy_fname_soft_path(package.get(), add_name(package.get(), path_with_sub));
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.size() == 1U && probe.calls[0] == kMissingPath);
        uasset_ofpa_external_package_report_release(report);
    }
}

void test_aliased_get_missing_outputs(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr)
        return;
    std::vector<std::uint8_t> storage(sizeof(uasset_ofpa_external_package_missing_info) +
                                      sizeof(uasset_string));
    std::memset(storage.data(), 0x5A, storage.size());
    const std::vector<std::uint8_t> before = storage;
    uasset_ofpa_external_package_missing_info* aliased_info =
        reinterpret_cast<uasset_ofpa_external_package_missing_info*>(storage.data());
    uasset_string* aliased_path = reinterpret_cast<uasset_string*>(
        storage.data() + sizeof(uasset_ofpa_external_package_missing_info) - 4U);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_ofpa_external_package_report_get_missing(report, 0U, aliased_info, aliased_path,
                                                          &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && storage == before);
    CHECK(uasset_ofpa_external_package_report_get_missing(
              report, 0U, aliased_info, reinterpret_cast<uasset_string*>(aliased_info), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(storage == before);
    uasset_ofpa_external_package_report_release(report);
}

void test_callback_error_consistency(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    ProbeState probe;
    probe.fail_path = kMissingPath;
    probe.failure_status = UASSET_ERROR_IO;
    probe.failure_error_code = UASSET_ERROR_INVALID_ARGUMENT;
    probe.failure_message = "callback failure";
    probe.failure_section = "callback-section";
    uasset_ofpa_external_package_report* sentinel_output =
        reinterpret_cast<uasset_ofpa_external_package_report*>(
            static_cast<std::uintptr_t>(kSentinelHandle));
    uasset_ofpa_external_package_report* output = sentinel_output;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_ofpa_external_packages(
              package.get(), nullptr, exists_probe, &probe, &output, &error) == UASSET_ERROR_IO);
    CHECK(output == sentinel_output && error.code == UASSET_ERROR_IO);
    CHECK(std::strcmp(error.message, "callback failure") == 0);
    CHECK(std::strcmp(error.section, "callback-section") == 0);
}

void test_malformed_ofpa_path_registry_flags(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/__ExternalActors__/Maps/MyMap/Short", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    const std::string metadata = encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                                 {kFortniteMainGateVersion}, {0xAAU, 0xBBU});
    CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
    uasset_ofpa_package_validation report;
    std::memset(&report, 0, sizeof(report));
    CHECK(uasset_package_validate_ofpa_package_metadata(package.get(), nullptr, &report, nullptr) ==
          UASSET_OK);
    CHECK((report.issue_flags & UASSET_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH) != 0U);
    CHECK((report.issue_flags & UASSET_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE) ==
          0U);
    CHECK(report.has_actor_registry_metadata == 1U);
}

void test_descriptor_soft_paths_and_flags(bool swapped) {
    const std::string actor_package = kExistingPath;
    const std::string actor_path_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string hlod_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D9";
    const std::string edl_package = "/Game/__ExternalActors__/EDL/5/K6/U13DYS1L4SFVIB861F35D7";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    const std::vector<std::uint8_t> descriptor = build_soft_path_descriptor(
        swapped, add_name(package.get(), actor_package),
        add_name(package.get(), actor_path_package + ".Actor:Sub"),
        add_name(package.get(), hlod_package), add_name(package.get(), "HlodAsset"),
        add_name(package.get(), edl_package), add_name(package.get(), "EdlAsset"));
    const std::string metadata = encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                                 {kFortniteMainGateVersion}, descriptor);
    CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, exists_probe,
                                                         &probe, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.empty());
        uasset_ofpa_external_package_report_release(report);
    }
    uasset_world_partition_versions versions = descriptor_versions(kFortniteMainGateVersion);
    ProbeState decoded_probe;
    report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), &versions, exists_probe,
                                                         &decoded_probe, &report,
                                                         nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(decoded_probe.calls.size() == 4U);
        if (decoded_probe.calls.size() == 4U) {
            CHECK(decoded_probe.calls[0] == actor_package &&
                  decoded_probe.calls[1] == actor_path_package &&
                  decoded_probe.calls[2] == hlod_package && decoded_probe.calls[3] == edl_package);
        }
        uasset_ofpa_external_package_report_release(report);
    }
}

void test_descriptor_actor_path_soft_branch(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    const std::uint32_t path_name = add_name(package.get(), kMissingPath);
    uasset_wp_actor_descriptor_info info;
    std::memset(&info, 0, sizeof(info));
    info.has_actor_path = 1U;
    info.actor_path_is_soft_path = 1U;
    info.actor_path_soft.has_package_name = 1U;
    info.actor_path_soft.package_name = uasset_name_ref{static_cast<std::int32_t>(path_name), 0U};
    uasset_ofpa_external_package_report* report = nullptr;
    CHECK(libuasset::c_api_detail::collect_ofpa_descriptor_references(package.get(), &info, &report,
                                                                      nullptr) == UASSET_OK);
    CHECK(report != nullptr && uasset_ofpa_external_package_report_missing_count(report) == 1U);
    if (report != nullptr)
        uasset_ofpa_external_package_report_release(report);
}

void test_descriptor_hard_fnames(bool swapped) {
    const std::string actor_package = kExistingPath;
    const std::string actor_path_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string hlod_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D9";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    const std::vector<std::uint8_t> descriptor =
        build_hard_fname_descriptor(swapped, add_name(package.get(), actor_package),
                                    add_name(package.get(), actor_path_package + ".Actor:Sub"),
                                    add_name(package.get(), hlod_package + ":Layer.Sub"));
    const std::string metadata = encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                                 {kFortniteMainGateVersion}, descriptor);
    CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
    uasset_world_partition_versions versions = descriptor_versions(kPreSoftPathFortniteMainVersion);
    ProbeState probe;
    uasset_ofpa_external_package_report* report = nullptr;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    const uasset_status status = uasset_package_validate_ofpa_external_packages(
        package.get(), &versions, exists_probe, &probe, &report, &error);
    if (status != UASSET_OK)
        std::fprintf(stderr, "hard fname decode: %s (%s)\n", error.message, error.section);
    CHECK(status == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(probe.calls.size() == 3U);
        if (probe.calls.size() == 3U) {
            CHECK(probe.calls[0] == actor_package && probe.calls[1] == actor_path_package &&
                  probe.calls[2] == hlod_package);
        }
        uasset_ofpa_external_package_report_release(report);
    }
}

uasset_status noop_exists_probe(void* user_data, const char* package_path, uint8_t* out_exists,
                                uasset_error* error) {
    (void)user_data;
    (void)package_path;
    (void)error;
    *out_exists = 0U;
    return UASSET_OK;
}

void test_validation_allocation_containment(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    uasset_error warm_error;
    std::memset(&warm_error, 0, sizeof(warm_error));
    uasset_ofpa_external_package_report* warm_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(package.get(), nullptr, noop_exists_probe,
                                                         nullptr, &warm_report,
                                                         &warm_error) == UASSET_OK);
    if (warm_report != nullptr)
        uasset_ofpa_external_package_report_release(warm_report);
    const long baseline = allocation_test::live_allocations();
    bool saw_injected_failure = false;
    bool saw_success = false;
    for (long failure_index = 0; failure_index <= kValidationFailurePointLimit; ++failure_index) {
        uasset_ofpa_external_package_report* sentinel =
            reinterpret_cast<uasset_ofpa_external_package_report*>(
                static_cast<std::uintptr_t>(kSentinelHandle));
        uasset_ofpa_external_package_report* output = sentinel;
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        bool escaped = false;
        uasset_status status = UASSET_ERROR_INTERNAL;
        allocation_test::begin_injection(failure_index);
        try {
            status = uasset_package_validate_ofpa_external_packages(
                package.get(), nullptr, noop_exists_probe, nullptr, &output, &error);
        } catch (...) {
            escaped = true;
        }
        const long attempts = allocation_test::GAllocationAttempts.load(std::memory_order_relaxed);
        allocation_test::end_injection();
        CHECK(!escaped);
        if (status == UASSET_OK) {
            CHECK(output != nullptr && output != sentinel);
            if (output != nullptr)
                uasset_ofpa_external_package_report_release(output);
            CHECK(allocation_test::live_allocations() == baseline);
            saw_success = true;
            if (attempts <= failure_index)
                break;
            continue;
        }
        if (attempts > failure_index)
            saw_injected_failure = true;
        CHECK(status == UASSET_ERROR_INTERNAL);
        CHECK(output == sentinel && error.code == UASSET_ERROR_INTERNAL);
        CHECK(allocation_test::live_allocations() == baseline);
    }
    CHECK(saw_injected_failure);
    CHECK(saw_success);
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_import_package_only_and_chain(is_swapped);
        test_import_outer_link_errors(is_swapped);
        test_case_variant_dedup(is_swapped);
        test_legacy_fname_soft_path_colon_stripping(is_swapped);
        test_aliased_get_missing_outputs(is_swapped);
        test_callback_error_consistency(is_swapped);
        test_malformed_ofpa_path_registry_flags(is_swapped);
        test_descriptor_soft_paths_and_flags(is_swapped);
        test_descriptor_actor_path_soft_branch(is_swapped);
        test_descriptor_hard_fnames(is_swapped);
    }
    test_validation_allocation_containment(false);
    return allocation_test::GFailures == 0 ? 0 : 1;
}
