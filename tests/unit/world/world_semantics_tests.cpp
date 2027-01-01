// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_semantics.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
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

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ENGINE,
    N_WORLD,
    N_LEVEL,
    N_WORLD_SETTINGS,
    N_WORLD_PARTITION,
    N_OBJECT_PROPERTY,
    N_EXPORT,
    N_SETTINGS_EXPORT,
    N_TARGET_EXPORT,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",           "/Script/CoreUObject", "Package",        "Class",
    "Object",         "/Script/Engine",      "World",          "Level",
    "WorldSettings",  "WorldPartition",      "ObjectProperty", "WorldExport",
    "SettingsExport", "TargetExport"};

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, bool swapped) {
    put_name(out, name, swapped);
    put_word(out, 0U, swapped);
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

void tag_object_property(std::vector<std::uint8_t>& out, std::uint32_t field, std::int32_t ref,
                         bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, swapped);
    put_word(out, 4U, swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(ref), swapped);
}

std::vector<std::uint8_t> build_property_payload(const std::vector<std::uint32_t>& fields,
                                                 const std::vector<std::int32_t>& refs,
                                                 bool swapped, std::size_t& script_end) {
    std::vector<std::uint8_t> payload;
    payload.push_back(0U); /* class stream root control byte */
    for (std::size_t index = 0U; index < fields.size(); ++index)
        tag_object_property(payload, fields[index], refs[index], swapped);
    put_none(payload, swapped);
    script_end = payload.size();
    for (std::uint32_t index = 0U; index < 4U; ++index)
        payload.push_back(0U); /* absent lazy GUID marker */
    return payload;
}

bool init_package(PackageOwner& package, bool swapped) {
    package.reset(uasset_package_create(nullptr));
    if (package == nullptr)
        return false;
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(package.get(), GNames[name], &index, nullptr) != UASSET_OK)
            return false;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    return true;
}

bool add_class_import(uasset_package* package, std::uint32_t class_name, std::uint32_t& out_index) {
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(class_name);
    imported.package_name.index = static_cast<std::int32_t>(N_ENGINE);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    return uasset_package_add_import(package, &imported, &out_index, nullptr) == UASSET_OK;
}

bool add_script_export(uasset_package* package, std::int32_t class_index, std::uint32_t object_name,
                       std::vector<std::uint8_t> payload, std::size_t script_start,
                       std::size_t script_end, std::uint32_t& out_index) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(script_start);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), &out_index,
                                     nullptr) == UASSET_OK;
}

bool add_dummy_export(uasset_package* package, std::int32_t class_index, std::uint32_t object_name,
                      std::uint32_t& out_index) {
    const std::vector<std::uint8_t> payload(1U, 0U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(object_name);
    entry.first_export_dependency = -1;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), &out_index,
                                     nullptr) == UASSET_OK;
}

Fixture make_native_fixture(bool swapped, std::vector<std::uint8_t> payload,
                            std::size_t script_start, std::size_t script_end) {
    Fixture fixture;
    if (!init_package(fixture.package, swapped))
        return fixture;
    std::uint32_t import_index = 0U;
    if (!add_class_import(fixture.package.get(), N_WORLD, import_index))
        return Fixture{};
    std::uint32_t export_index = 0U;
    if (!add_script_export(fixture.package.get(), -static_cast<std::int32_t>(import_index) - 1,
                           N_EXPORT, std::move(payload), script_start, script_end, export_index))
        return Fixture{};
    return fixture;
}

void test_world_native_loading(bool swapped) {
    std::vector<std::uint8_t> payload;
    put_word(payload, 0U, swapped);                             /* script placeholder */
    put_word(payload, 0U, swapped);                             /* absent lazy-GUID marker */
    put_word(payload, static_cast<std::uint32_t>(-1), swapped); /* PersistentLevel import */
    put_word(payload, 0U, swapped);                             /* ExtraReferencedObjects count */
    put_word(payload, 0U, swapped);                             /* StreamingLevels count */
    Fixture fixture = make_native_fixture(swapped, std::move(payload), 0U, 4U);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_world_native* native = nullptr;
    CHECK(uasset_package_decode_world_native(fixture.package.get(), 0U,
                                             UASSET_WORLD_ARCHIVE_LOADING_SAVING, &native,
                                             nullptr) == UASSET_OK);
    CHECK(native != nullptr);
    if (native != nullptr) {
        CHECK(uasset_world_native_persistent_level(native) == -1);
        CHECK(uasset_world_native_level_count(native) == 0U);
        CHECK(uasset_world_native_current_level(native) == 0);
        CHECK(uasset_world_native_native_end_offset(native) == 20U);
        uasset_string url = {nullptr, 0U};
        CHECK(uasset_world_native_get_url(native, &url, nullptr) == UASSET_OK &&
              url.data != nullptr && url.length == 0U);
        uasset_string_release(&url);
        uasset_world_native_release(native);
    }
    uasset_world_native* legacy = nullptr;
    CHECK(uasset_package_decode_world_native(fixture.package.get(), 0U,
                                             UASSET_WORLD_ARCHIVE_LEGACY_EDITOR_VIEWS, &legacy,
                                             nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          legacy == nullptr);
}

void test_world_native_non_loading(bool swapped) {
    const char* url_text = "Map";
    std::vector<std::uint8_t> payload;
    put_word(payload, 0U, swapped);                             /* script placeholder */
    put_word(payload, 0U, swapped);                             /* absent lazy-GUID marker */
    put_word(payload, 0U, swapped);                             /* PersistentLevel null */
    put_word(payload, 2U, swapped);                             /* Levels count */
    put_word(payload, 0U, swapped);                             /* Level[0] null */
    put_word(payload, static_cast<std::uint32_t>(-1), swapped); /* Level[1] import */
    put_word(payload, 0U, swapped);                             /* CurrentLevel */
    put_word(payload, static_cast<std::uint32_t>(std::strlen(url_text) + 1U), swapped);
    payload.insert(payload.end(), url_text, url_text + std::strlen(url_text));
    payload.push_back(0U);
    for (unsigned index = 0U; index < 8U; ++index) {
        put_word(payload, 0U, swapped); /* NetDriver, LineBatchers and transient refs */
    }
    put_word(payload, 0U, swapped); /* ExtraReferencedObjects count */
    put_word(payload, 0U, swapped); /* StreamingLevels count */
    const std::size_t native_end = 28U;
    Fixture fixture = make_native_fixture(swapped, std::move(payload), 0U, 4U);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr)
        return;
    uasset_world_native* native = nullptr;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    const uasset_status status = uasset_package_decode_world_native(
        fixture.package.get(), 0U, UASSET_WORLD_ARCHIVE_NON_LOADING, &native, &error);
    if (status != UASSET_OK)
        std::fprintf(stderr, "native non-loading error: %s\n", error.message);
    CHECK(status == UASSET_OK);
    CHECK(native != nullptr);
    if (native != nullptr) {
        CHECK(uasset_world_native_persistent_level(native) == 0);
        CHECK(uasset_world_native_level_count(native) == 2U);
        std::int32_t ref = 9;
        CHECK(uasset_world_native_get_level_ref(native, 0U, &ref, nullptr) == UASSET_OK &&
              ref == 0);
        CHECK(uasset_world_native_get_level_ref(native, 1U, &ref, nullptr) == UASSET_OK &&
              ref == -1);
        CHECK(uasset_world_native_get_level_ref(native, 2U, &ref, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_world_native_current_level(native) == 0);
        CHECK(uasset_world_native_native_end_offset(native) == native_end);
        uasset_string url = {nullptr, 0U};
        CHECK(uasset_world_native_get_url(native, &url, nullptr) == UASSET_OK &&
              url.data != nullptr && url.length == 0U);
        uasset_string_release(&url);
        uasset_world_native_release(native);
    }
}

Fixture make_partition_fixture(bool swapped, bool include_settings_field,
                               std::int32_t partition_ref, bool include_partition_field,
                               std::uint32_t settings_class_name) {
    Fixture fixture;
    if (!init_package(fixture.package, swapped))
        return fixture;
    std::uint32_t level_import = 0U;
    std::uint32_t settings_import = 0U;
    if (!add_class_import(fixture.package.get(), N_LEVEL, level_import) ||
        !add_class_import(fixture.package.get(), settings_class_name, settings_import))
        return Fixture{};
    std::vector<std::uint32_t> level_fields;
    std::vector<std::int32_t> level_refs;
    if (include_settings_field) {
        level_fields.push_back(N_WORLD_SETTINGS);
        level_refs.push_back(2);
    }
    std::size_t level_end = 0U;
    std::vector<std::uint8_t> level_payload =
        build_property_payload(level_fields, level_refs, swapped, level_end);
    std::uint32_t export_index = 0U;
    if (!add_script_export(fixture.package.get(), -static_cast<std::int32_t>(level_import) - 1,
                           N_EXPORT, std::move(level_payload), 0U, level_end, export_index))
        return Fixture{};

    std::vector<std::uint32_t> settings_fields;
    std::vector<std::int32_t> settings_refs;
    if (include_partition_field) {
        settings_fields.push_back(N_WORLD_PARTITION);
        settings_refs.push_back(partition_ref);
    }
    std::size_t settings_end = 0U;
    std::vector<std::uint8_t> settings_payload =
        build_property_payload(settings_fields, settings_refs, swapped, settings_end);
    if (!add_script_export(fixture.package.get(), -static_cast<std::int32_t>(settings_import) - 1,
                           N_SETTINGS_EXPORT, std::move(settings_payload), 0U, settings_end,
                           export_index))
        return Fixture{};
    if (!add_dummy_export(fixture.package.get(), -static_cast<std::int32_t>(settings_import) - 1,
                          N_TARGET_EXPORT, export_index))
        return Fixture{};
    return fixture;
}

void test_partition_status_cases(bool swapped) {
    {
        Fixture fixture = make_partition_fixture(swapped, true, 3, true, N_WORLD_SETTINGS);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0x5A, sizeof(status));
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) == UASSET_OK);
            CHECK(status.struct_size == sizeof(status) && status.has_world_settings == 1U &&
                  status.world_settings_ref == 2 && status.world_settings_is_local == 1U &&
                  status.world_settings_export_index == 1U &&
                  status.has_world_partition_property == 1U && status.world_partition_ref == 3 &&
                  status.world_partition_reference_kind == UASSET_REFERENCE_EXPORT &&
                  status.world_partition_is_local == 1U &&
                  status.world_partition_export_index == 2U && status.is_partitioned == 1U);
        }
    }
    {
        Fixture fixture = make_partition_fixture(swapped, true, 0, true, N_WORLD_SETTINGS);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0, sizeof(status));
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) == UASSET_OK);
            CHECK(status.has_world_partition_property == 1U && status.world_partition_ref == 0 &&
                  status.world_partition_reference_kind == UASSET_REFERENCE_NULL &&
                  status.world_partition_is_local == 0U &&
                  status.world_partition_export_index == 0U && status.is_partitioned == 0U);
        }
    }
    {
        Fixture fixture = make_partition_fixture(swapped, true, -1, true, N_WORLD_SETTINGS);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0, sizeof(status));
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) == UASSET_OK);
            CHECK(status.has_world_partition_property == 1U && status.world_partition_ref == -1 &&
                  status.world_partition_reference_kind == UASSET_REFERENCE_IMPORT &&
                  status.world_partition_is_local == 0U &&
                  status.world_partition_export_index == 0U && status.is_partitioned == 1U);
        }
    }
    {
        Fixture fixture = make_partition_fixture(swapped, false, 0, false, N_WORLD_SETTINGS);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0, sizeof(status));
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) == UASSET_OK);
            CHECK(status.has_world_settings == 0U && status.world_settings_is_local == 0U &&
                  status.has_world_partition_property == 0U && status.is_partitioned == 0U);
        }
    }
    {
        Fixture fixture = make_partition_fixture(swapped, true, 3, true, N_WORLD);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0x5A, sizeof(status));
            const uasset_world_partition_status sentinel = status;
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::memcmp(&status, &sentinel, sizeof(status)) == 0);
        }
    }
    {
        Fixture fixture = make_partition_fixture(swapped, true, 3, true, N_LEVEL);
        CHECK(fixture.package != nullptr);
        if (fixture.package != nullptr) {
            uasset_world_partition_status status;
            std::memset(&status, 0x5A, sizeof(status));
            const uasset_world_partition_status sentinel = status;
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 0U, &status,
                                                          nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::memcmp(&status, &sentinel, sizeof(status)) == 0);
            CHECK(uasset_package_classify_world_partition(NULL, 0U, &status, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_classify_world_partition(
                      fixture.package.get(), 0U, NULL, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_classify_world_partition(fixture.package.get(), 9U, &status,
                                                          nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_world_native_loading(is_swapped);
        test_world_native_non_loading(is_swapped);
        test_partition_status_cases(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
