// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/external_schema.h>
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

using ContextOwner = std::unique_ptr<uasset_external_schema_context,
                                     decltype(&uasset_external_schema_context_release)>;

ContextOwner make_context() {
    uasset_external_schema_context* raw = nullptr;
    CHECK(uasset_external_schema_context_create(nullptr, &raw, nullptr) == UASSET_OK);
    return ContextOwner(raw, uasset_external_schema_context_release);
}

uasset_ofpa_external_package_report*
validate_with_context(const uasset_package* package,
                      const uasset_world_partition_versions* versions,
                      uasset_external_schema_context* context) {
    uasset_ofpa_external_package_report* report = nullptr;
    const uasset_status status = uasset_package_validate_ofpa_external_packages_with_context(
        package, versions, context, &report, nullptr);
    CHECK(status == UASSET_OK);
    return report;
}

void test_registered_context_equivalence(bool swapped) {
    const std::string existing_folded =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/u13dys1l4sfvib861f35d7";
    const std::string missing_other =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D9";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner registered = make_package(swapped, kExistingPath, {});
    PackageOwner registered_other = make_package(swapped, missing_other.c_str(), {});
    CHECK(package != nullptr && registered != nullptr && registered_other != nullptr);
    if (!package || !registered || !registered_other)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kExistingPath));
    add_soft_package_ref(package.get(), add_name(package.get(), existing_folded));
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    const std::uint32_t import_name = add_name(package.get(), missing_other);
    add_import(package.get(), import_name, 0U, 0, import_name);

    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    CHECK(uasset_external_schema_context_add_package(context.get(), existing_folded.c_str(),
                                                     registered.get(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.get(), missing_other.c_str(),
                                                     registered_other.get(), nullptr) == UASSET_OK);

    ProbeState probe;
    probe.existing = {kExistingPath, missing_other};
    uasset_ofpa_external_package_report* probe_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(
              package.get(), nullptr, exists_probe, &probe, &probe_report, nullptr) == UASSET_OK);
    uasset_ofpa_external_package_report* context_report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(probe_report != nullptr && context_report != nullptr);
    if (probe_report != nullptr && context_report != nullptr) {
        uasset_ofpa_external_package_validation_info probe_info;
        uasset_ofpa_external_package_validation_info context_info;
        std::memset(&probe_info, 0, sizeof(probe_info));
        std::memset(&context_info, 0, sizeof(context_info));
        CHECK(uasset_ofpa_external_package_report_get_info(probe_report, &probe_info, nullptr) ==
              UASSET_OK);
        CHECK(uasset_ofpa_external_package_report_get_info(context_report, &context_info,
                                                           nullptr) == UASSET_OK);
        CHECK(context_info.callback_invoked == 0U && probe_info.callback_invoked == 1U);
        CHECK(probe_info.total_reference_count == context_info.total_reference_count);
        CHECK(probe_info.unique_package_count == context_info.unique_package_count);
        CHECK(probe_info.existing_package_count == context_info.existing_package_count);
        CHECK(probe_info.missing_package_count == context_info.missing_package_count);
        CHECK(context_info.total_reference_count == 5U && context_info.unique_package_count == 3U);
        CHECK(context_info.existing_package_count == 2U &&
              context_info.missing_package_count == 1U);
        CHECK(uasset_ofpa_external_package_report_missing_count(probe_report) ==
              uasset_ofpa_external_package_report_missing_count(context_report));
        for (std::uint32_t index = 0U;
             index < uasset_ofpa_external_package_report_missing_count(context_report); ++index) {
            uasset_ofpa_external_package_missing_info probe_missing;
            uasset_ofpa_external_package_missing_info context_missing;
            std::memset(&probe_missing, 0, sizeof(probe_missing));
            std::memset(&context_missing, 0, sizeof(context_missing));
            uasset_string probe_path = {nullptr, 0U};
            uasset_string context_path = {nullptr, 0U};
            CHECK(uasset_ofpa_external_package_report_get_missing(
                      probe_report, index, &probe_missing, &probe_path, nullptr) == UASSET_OK);
            CHECK(uasset_ofpa_external_package_report_get_missing(context_report, index,
                                                                  &context_missing, &context_path,
                                                                  nullptr) == UASSET_OK);
            CHECK(probe_missing.source_kind == context_missing.source_kind &&
                  probe_missing.source_index == context_missing.source_index &&
                  probe_missing.reference_count == context_missing.reference_count);
            CHECK(probe_path.data != nullptr && context_path.data != nullptr &&
                  std::string(probe_path.data) == std::string(context_path.data));
            uasset_string_release(&probe_path);
            uasset_string_release(&context_path);
        }
    }
    uasset_ofpa_external_package_report_release(probe_report);
    uasset_ofpa_external_package_report_release(context_report);
}

void test_registered_context_descriptor_equivalence(bool swapped) {
    const std::string actor_package = kExistingPath;
    const std::string actor_package_folded =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/u13dys1l4sfvib861f35d7";
    const std::string actor_path_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D8";
    const std::string hlod_package =
        "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D9";
    const std::string edl_package = "/Game/__ExternalActors__/EDL/5/K6/U13DYS1L4SFVIB861F35D7";
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner registered_actor = make_package(swapped, actor_package_folded.c_str(), {});
    PackageOwner registered_hlod = make_package(swapped, hlod_package.c_str(), {});
    CHECK(package != nullptr && registered_actor != nullptr && registered_hlod != nullptr);
    if (!package || !registered_actor || !registered_hlod)
        return;
    const std::vector<std::uint8_t> descriptor = build_soft_path_descriptor(
        swapped, add_name(package.get(), actor_package),
        add_name(package.get(), actor_path_package + ".Actor:Sub"),
        add_name(package.get(), hlod_package), add_name(package.get(), "HlodAsset"),
        add_name(package.get(), edl_package), add_name(package.get(), "EdlAsset"));
    const std::string metadata = encode_metadata({libuasset::kFortniteMainBranchObjectVersionKey},
                                                 {kFortniteMainGateVersion}, descriptor);
    CHECK(set_registry_metadata(package.get(), "/Script/Engine.Actor", metadata));
    uasset_world_partition_versions versions = descriptor_versions(kFortniteMainGateVersion);

    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    CHECK(uasset_external_schema_context_add_package(context.get(), actor_package_folded.c_str(),
                                                     registered_actor.get(), nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context.get(), hlod_package.c_str(),
                                                     registered_hlod.get(), nullptr) == UASSET_OK);

    ProbeState probe;
    probe.existing = {actor_package, hlod_package};
    uasset_ofpa_external_package_report* probe_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(
              package.get(), &versions, exists_probe, &probe, &probe_report, nullptr) == UASSET_OK);
    uasset_ofpa_external_package_report* context_report =
        validate_with_context(package.get(), &versions, context.get());
    CHECK(probe_report != nullptr && context_report != nullptr);
    if (probe_report != nullptr && context_report != nullptr) {
        uasset_ofpa_external_package_validation_info probe_info;
        uasset_ofpa_external_package_validation_info context_info;
        std::memset(&probe_info, 0, sizeof(probe_info));
        std::memset(&context_info, 0, sizeof(context_info));
        CHECK(uasset_ofpa_external_package_report_get_info(probe_report, &probe_info, nullptr) ==
              UASSET_OK);
        CHECK(uasset_ofpa_external_package_report_get_info(context_report, &context_info,
                                                           nullptr) == UASSET_OK);
        CHECK(probe_info.callback_invoked == 1U && context_info.callback_invoked == 0U);
        CHECK(probe_info.total_reference_count == context_info.total_reference_count);
        CHECK(probe_info.unique_package_count == context_info.unique_package_count);
        CHECK(probe_info.existing_package_count == context_info.existing_package_count);
        CHECK(probe_info.missing_package_count == context_info.missing_package_count);
        CHECK(context_info.total_reference_count == 4U && context_info.unique_package_count == 4U);
        CHECK(context_info.existing_package_count == 2U &&
              context_info.missing_package_count == 2U);
        CHECK(probe.calls.size() == 4U);
        const std::uint32_t missing_count =
            uasset_ofpa_external_package_report_missing_count(context_report);
        CHECK(missing_count == 2U &&
              uasset_ofpa_external_package_report_missing_count(probe_report) == missing_count);
        for (std::uint32_t index = 0U; index < missing_count; ++index) {
            uasset_ofpa_external_package_missing_info probe_missing;
            uasset_ofpa_external_package_missing_info context_missing;
            std::memset(&probe_missing, 0, sizeof(probe_missing));
            std::memset(&context_missing, 0, sizeof(context_missing));
            uasset_string probe_path = {nullptr, 0U};
            uasset_string context_path = {nullptr, 0U};
            CHECK(uasset_ofpa_external_package_report_get_missing(
                      probe_report, index, &probe_missing, &probe_path, nullptr) == UASSET_OK);
            CHECK(uasset_ofpa_external_package_report_get_missing(context_report, index,
                                                                  &context_missing, &context_path,
                                                                  nullptr) == UASSET_OK);
            CHECK(probe_missing.source_kind == context_missing.source_kind &&
                  probe_missing.source_index == context_missing.source_index &&
                  probe_missing.reference_count == context_missing.reference_count);
            CHECK(probe_path.data != nullptr && context_path.data != nullptr &&
                  std::string(probe_path.data) == std::string(context_path.data));
            uasset_string_release(&probe_path);
            uasset_string_release(&context_path);
        }
    }
    uasset_ofpa_external_package_report_release(probe_report);
    uasset_ofpa_external_package_report_release(context_report);

    uasset_world_partition_versions invalid_versions =
        descriptor_versions(kFortniteMainGateVersion);
    invalid_versions.has_ue5_main = 0U;
    uasset_ofpa_external_package_report* sentinel =
        reinterpret_cast<uasset_ofpa_external_package_report*>(
            static_cast<std::uintptr_t>(kSentinelHandle));
    uasset_ofpa_external_package_report* probe_output = sentinel;
    uasset_ofpa_external_package_report* context_output = sentinel;
    uasset_error probe_error;
    uasset_error context_error;
    std::memset(&probe_error, 0, sizeof(probe_error));
    std::memset(&context_error, 0, sizeof(context_error));
    ProbeState invalid_probe;
    const uasset_status probe_status = uasset_package_validate_ofpa_external_packages(
        package.get(), &invalid_versions, exists_probe, &invalid_probe, &probe_output,
        &probe_error);
    const uasset_status context_status =
        uasset_package_validate_ofpa_external_packages_with_context(
            package.get(), &invalid_versions, context.get(), &context_output, &context_error);
    CHECK(probe_status != UASSET_OK && probe_status == context_status);
    CHECK(probe_output == sentinel && context_output == sentinel);
    CHECK(probe_error.code == context_error.code &&
          std::strcmp(probe_error.message, context_error.message) == 0 &&
          std::strcmp(probe_error.section, context_error.section) == 0);
    CHECK(invalid_probe.calls.empty());
}

void test_context_null_and_removed_report_missing(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner registered = make_package(swapped, kMissingPath, {});
    CHECK(package != nullptr && registered != nullptr);
    if (!package || !registered)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));

    ProbeState probe;
    uasset_ofpa_external_package_report* probe_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages(
              package.get(), nullptr, exists_probe, &probe, &probe_report, nullptr) == UASSET_OK);
    CHECK(probe_report != nullptr &&
          uasset_ofpa_external_package_report_missing_count(probe_report) == 1U);
    uasset_ofpa_external_package_report_release(probe_report);

    uasset_ofpa_external_package_report* null_report =
        validate_with_context(package.get(), nullptr, nullptr);
    CHECK(null_report != nullptr);
    if (null_report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(null_report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.callback_invoked == 0U && info.missing_package_count == 1U &&
              info.existing_package_count == 0U);
        CHECK(uasset_ofpa_external_package_report_missing_count(null_report) == 1U);
    }
    uasset_ofpa_external_package_report_release(null_report);

    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    CHECK(uasset_external_schema_context_add_package(context.get(), kMissingPath, registered.get(),
                                                     nullptr) == UASSET_OK);
    uasset_ofpa_external_package_report* present_report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(present_report != nullptr);
    if (present_report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(present_report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.existing_package_count == 1U && info.missing_package_count == 0U);
    }
    uasset_ofpa_external_package_report_release(present_report);

    CHECK(uasset_external_schema_context_remove_package(context.get(), kMissingPath, nullptr) ==
          UASSET_OK);
    uasset_ofpa_external_package_report* removed_report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(removed_report != nullptr);
    if (removed_report != nullptr) {
        CHECK(uasset_ofpa_external_package_report_missing_count(removed_report) == 1U);
        uasset_ofpa_external_package_missing_info missing;
        std::memset(&missing, 0, sizeof(missing));
        uasset_string path = {nullptr, 0U};
        CHECK(uasset_ofpa_external_package_report_get_missing(removed_report, 0U, &missing, &path,
                                                              nullptr) == UASSET_OK);
        CHECK(path.data != nullptr && std::string(path.data) == kMissingPath);
        uasset_string_release(&path);
    }
    uasset_ofpa_external_package_report_release(removed_report);
}

void test_context_registration_and_argument_errors(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner first = make_package(swapped, kExistingPath, {});
    PackageOwner second = make_package(swapped, kExistingPath, {});
    CHECK(package != nullptr && first != nullptr && second != nullptr);
    if (!package || !first || !second)
        return;
    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_add_package(nullptr, kExistingPath, first.get(), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(context.get(), nullptr, first.get(), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(context.get(), kExistingPath, nullptr,
                                                     &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_package_count(context.get()) == 0U);
    CHECK(uasset_external_schema_context_add_package(context.get(), kExistingPath, first.get(),
                                                     nullptr) == UASSET_OK);
    const std::string folded = "/game/__externalactors__/maps/mymap/5/k6/u13dys1l4sfvib861f35d7";
    CHECK(uasset_external_schema_context_add_package(context.get(), folded.c_str(), first.get(),
                                                     nullptr) == UASSET_OK);
    CHECK(uasset_external_schema_context_package_count(context.get()) == 1U);
    CHECK(uasset_external_schema_context_add_package(context.get(), kExistingPath, second.get(),
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_package_count(context.get()) == 1U);

    add_soft_package_ref(package.get(), add_name(package.get(), kExistingPath));
    uasset_ofpa_external_package_report* report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.unique_package_count == 1U && info.existing_package_count == 1U);
    }
    uasset_ofpa_external_package_report_release(report);

    uasset_ofpa_external_package_report* sentinel =
        reinterpret_cast<uasset_ofpa_external_package_report*>(
            static_cast<std::uintptr_t>(kSentinelHandle));
    uasset_ofpa_external_package_report* output = sentinel;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_ofpa_external_packages_with_context(
              nullptr, nullptr, context.get(), &output, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output == sentinel);
    output = sentinel;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_ofpa_external_packages_with_context(
              package.get(), nullptr, context.get(), nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_partition_versions bad_versions;
    std::memset(&bad_versions, 0, sizeof(bad_versions));
    bad_versions.struct_size = sizeof(bad_versions) - 1U;
    output = sentinel;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_ofpa_external_packages_with_context(
              package.get(), &bad_versions, context.get(), &output, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output == sentinel &&
          std::strcmp(error.message, "Versions struct_size is too small") == 0);
}

void test_context_malformed_inputs_and_no_inspection(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner registered = make_package(swapped, kExistingPath, {});
    CHECK(package != nullptr && registered != nullptr);
    if (!package || !registered)
        return;
    // Registered package carries malformed registry metadata; validation must
    // treat it as path presence only without inspecting or modifying it.
    CHECK(set_registry_metadata(registered.get(), "/Script/Engine.Actor", "not-base64!!"));
    const std::size_t registered_names_before = registered->package.names.size();
    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    CHECK(uasset_external_schema_context_add_package(context.get(), kExistingPath, registered.get(),
                                                     nullptr) == UASSET_OK);
    add_soft_package_ref(package.get(), add_name(package.get(), kExistingPath));
    uasset_ofpa_external_package_report* report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.existing_package_count == 1U && info.missing_package_count == 0U);
    }
    uasset_ofpa_external_package_report_release(report);
    CHECK(registered->package.names.size() == registered_names_before);

    PackageOwner malformed = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(malformed != nullptr);
    if (!malformed)
        return;
    const std::uint32_t name_index = add_name(malformed.get(), kMissingPath);
    add_import(malformed.get(), name_index, 0U, INT32_MIN, name_index);
    uasset_ofpa_external_package_report* probe_report = nullptr;
    uasset_ofpa_external_package_report* context_report = nullptr;
    uasset_error probe_error;
    uasset_error context_error;
    std::memset(&probe_error, 0, sizeof(probe_error));
    std::memset(&context_error, 0, sizeof(context_error));
    ProbeState probe;
    CHECK(uasset_package_validate_ofpa_external_packages(malformed.get(), nullptr, exists_probe,
                                                         &probe, &probe_report, &probe_error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_package_validate_ofpa_external_packages_with_context(
              malformed.get(), nullptr, context.get(), &context_report, &context_error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(probe_report == nullptr && context_report == nullptr && probe.calls.empty());
    CHECK(probe_error.code == context_error.code &&
          std::strcmp(probe_error.message, context_error.message) == 0 &&
          std::strcmp(probe_error.section, context_error.section) == 0);
}

void test_context_ownership_and_lifetime(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    PackageOwner registered = make_package(swapped, kExistingPath, {});
    CHECK(package != nullptr && registered != nullptr);
    if (!package || !registered)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kExistingPath));
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    CHECK(uasset_external_schema_context_add_package(context.get(), kExistingPath, registered.get(),
                                                     nullptr) == UASSET_OK);
    uasset_ofpa_external_package_report* report =
        validate_with_context(package.get(), nullptr, context.get());
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_ofpa_external_package_validation_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_ofpa_external_package_report_get_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.existing_package_count == 1U && info.missing_package_count == 1U);
    }
    uasset_external_schema_context_clear(context.get(), nullptr);
    context.reset();
    CHECK(registered != nullptr);
    uasset_ofpa_package_validation package_info;
    std::memset(&package_info, 0, sizeof(package_info));
    CHECK(uasset_package_validate_ofpa_package_metadata(registered.get(), nullptr, &package_info,
                                                        nullptr) == UASSET_OK);
    registered.reset();
    if (report != nullptr) {
        CHECK(uasset_ofpa_external_package_report_missing_count(report) == 1U);
        uasset_ofpa_external_package_missing_info missing;
        std::memset(&missing, 0, sizeof(missing));
        uasset_string path = {nullptr, 0U};
        CHECK(uasset_ofpa_external_package_report_get_missing(report, 0U, &missing, &path,
                                                              nullptr) == UASSET_OK);
        CHECK(missing.source_kind == UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_PACKAGE_REFERENCE &&
              missing.reference_count == 1U && path.data != nullptr &&
              std::string(path.data) == kMissingPath);
        uasset_string_release(&path);
    }
    uasset_ofpa_external_package_report_release(report);
    uasset_ofpa_external_package_report_release(nullptr);
}

void test_context_allocation_containment(bool swapped) {
    PackageOwner package = make_package(swapped, "/Game/Maps/MyMap", {});
    CHECK(package != nullptr);
    if (!package)
        return;
    add_soft_package_ref(package.get(), add_name(package.get(), kMissingPath));
    ContextOwner context = make_context();
    CHECK(context != nullptr);
    if (!context)
        return;
    uasset_ofpa_external_package_report* warm_report = nullptr;
    CHECK(uasset_package_validate_ofpa_external_packages_with_context(
              package.get(), nullptr, context.get(), &warm_report, nullptr) == UASSET_OK);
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
            status = uasset_package_validate_ofpa_external_packages_with_context(
                package.get(), nullptr, context.get(), &output, &error);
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
        test_registered_context_equivalence(is_swapped);
        test_registered_context_descriptor_equivalence(is_swapped);
        test_context_null_and_removed_report_missing(is_swapped);
        test_context_registration_and_argument_errors(is_swapped);
        test_context_malformed_inputs_and_no_inspection(is_swapped);
        test_context_ownership_and_lifetime(is_swapped);
    }
    test_validation_allocation_containment(false);
    test_context_allocation_containment(false);
    return allocation_test::GFailures == 0 ? 0 : 1;
}
