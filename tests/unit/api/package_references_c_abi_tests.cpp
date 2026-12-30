// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_TARGET,
    N_VALUE,
    N_LAZY_PROPERTY,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",  "/Script/CoreUObject", "Package", "Class", "Object", "Holder", "Target",
    "Value", "LazyObjectProperty"};

const std::uint32_t GGuidWords[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};

void set_stale_error(uasset_error& error) {
    std::memset(&error, 0x5A, sizeof(error));
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    error.struct_size = static_cast<std::uint32_t>(sizeof(error));
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
}

void check_error(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.section[0] != '\0');
    CHECK(error.no_output == 1U);
}

void put_u32(std::uint8_t* out, std::size_t& pos, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[pos++] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
}

void put_name(std::uint8_t* out, std::size_t& pos, std::uint32_t index) {
    put_u32(out, pos, index);
    put_u32(out, pos, 0U);
}

std::vector<std::uint8_t> holder_payload() {
    std::vector<std::uint8_t> bytes;
    std::uint8_t buffer[64]{};
    std::size_t pos = 0U;
    buffer[pos++] = 0U;
    put_name(buffer, pos, N_VALUE);
    put_name(buffer, pos, N_LAZY_PROPERTY);
    put_u32(buffer, pos, 0U);
    put_u32(buffer, pos, 4U);
    buffer[pos++] = 0U;
    put_u32(buffer, pos, 2U); /* local export index 1 (raw package index +2) */
    put_name(buffer, pos, N_NONE);
    const std::size_t script_end = pos;
    put_u32(buffer, pos, 0U); /* lazy GUID marker absent */
    bytes.assign(buffer, buffer + pos);
    (void)script_end;
    return bytes;
}

std::vector<std::uint8_t> target_payload() {
    std::uint8_t buffer[64]{};
    std::size_t pos = 0U;
    buffer[pos++] = 0U;
    put_name(buffer, pos, N_NONE);
    put_u32(buffer, pos, 1U); /* bHasGuid = true */
    for (std::uint32_t word : GGuidWords) {
        put_u32(buffer, pos, word);
    }
    return std::vector<std::uint8_t>(buffer, buffer + pos);
}

PackageOwner make_reference_package(bool with_valid_exports) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    std::uint32_t indices[N_COUNT]{};
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        if (uasset_package_add_name(package.get(), GNames[index], &indices[index], nullptr) !=
                UASSET_OK ||
            indices[index] != index) {
            CHECK(false);
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (!with_valid_exports) {
        return package;
    }
    const std::vector<std::uint8_t> holder = holder_payload();
    uasset_export_info info{};
    info.class_index = -2;
    info.first_export_dependency = -1;
    info.object_name.index = static_cast<std::int32_t>(N_HOLDER);
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = static_cast<std::int64_t>(holder.size() - 4U);
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &info, holder.data(), holder.size(), &export_index,
                                  nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    const std::vector<std::uint8_t> target = target_payload();
    info.object_name.index = static_cast<std::int32_t>(N_TARGET);
    info.script_serialization_end_offset = 9;
    if (uasset_package_add_export(package.get(), &info, target.data(), target.size(), &export_index,
                                  nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

PackageOwner make_opaque_package() {
    PackageOwner package = make_reference_package(false);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    const std::uint8_t opaque[2] = {0x7FU, 0x11U};
    uasset_export_info info{};
    info.class_index = -2;
    info.first_export_dependency = -1;
    info.object_name.index = static_cast<std::int32_t>(N_HOLDER);
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = 0;
    std::uint32_t export_index = 0U;
    const uasset_status added = uasset_package_add_export(package.get(), &info, opaque,
                                                          sizeof(opaque), &export_index, nullptr);
    CHECK(added == UASSET_OK);
    if (added != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

std::vector<std::uint8_t> write_memory(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CHECK(status == UASSET_OK);
    std::vector<std::uint8_t> bytes;
    if (status == UASSET_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

PackageOwner open_loaded(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    return package;
}

void fill_identity_maps(uasset_package* package, uasset_package_reference_maps& maps,
                        std::vector<std::int32_t>& names, std::vector<std::int32_t>& imports,
                        std::vector<std::int32_t>& soft_paths, std::vector<std::int32_t>& exports) {
    names.resize(package->package.names.size());
    imports.resize(package->package.imports.size());
    soft_paths.resize(package->package.soft_object_paths.entries.size());
    exports.resize(package->package.exports.size());
    for (std::size_t index = 0U; index < names.size(); ++index) {
        names[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0U; index < imports.size(); ++index) {
        imports[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0U; index < soft_paths.size(); ++index) {
        soft_paths[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0U; index < exports.size(); ++index) {
        exports[index] = static_cast<std::int32_t>(index);
    }
    maps.struct_size = sizeof(maps);
    maps.reserved = 0U;
    maps.name_count = static_cast<std::uint32_t>(names.size());
    maps.import_count = static_cast<std::uint32_t>(imports.size());
    maps.soft_path_count = static_cast<std::uint32_t>(soft_paths.size());
    maps.export_count = static_cast<std::uint32_t>(exports.size());
    maps.names = names.empty() ? nullptr : names.data();
    maps.imports = imports.empty() ? nullptr : imports.data();
    maps.soft_paths = soft_paths.empty() ? nullptr : soft_paths.data();
    maps.exports = exports.empty() ? nullptr : exports.data();
}

void test_scan_coverage_and_undecoded_payloads() {
    PackageOwner package = make_reference_package(true);
    CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_package_reference_coverage_info coverage{};
        std::memset(&coverage, 0x5A, sizeof(coverage));
        uasset_error error{};
        set_stale_error(error);
        CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
        CHECK(error.code == UASSET_OK);
        CHECK(coverage.struct_size == sizeof(coverage));
        CHECK(coverage.payloads_covered == 1U);
        CHECK(coverage.payloads_fully_covered == 1U);
        CHECK(coverage.reserved[0] == 0U && coverage.reserved[1] == 0U);
        CHECK(coverage.reserved_padding == 0U);
        CHECK(coverage.reserved2 == 0U);
        CHECK(coverage.undecoded_payload_count == 0U);
        CHECK(coverage.hard_reference_count == 1U);
        CHECK(coverage.name_reference_count > 0U);
        CHECK(coverage.soft_path_reference_count == 0U);
        CHECK(coverage.lazy_reference_target_count == 1U);

        uasset_package_reference_coverage_info untouched{};
        std::memset(&untouched, 0x5A, sizeof(untouched));
        set_stale_error(error);
        CHECK(uasset_package_scan_references(nullptr, &untouched, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&untouched, &coverage, sizeof(coverage)) != 0);
        CHECK(untouched.struct_size == 0x5A5A5A5AU);
        CHECK(uasset_package_scan_references(nullptr, &coverage, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_scan_references(package.get(), nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    PackageOwner opaque = make_opaque_package();
    CHECK(opaque != nullptr);
    if (opaque != nullptr) {
        uasset_package_reference_coverage_info coverage{};
        uasset_error error{};
        CHECK(uasset_package_scan_references(opaque.get(), &coverage, &error) == UASSET_OK);
        CHECK(coverage.payloads_covered == 0U);
        CHECK(coverage.payloads_fully_covered == 0U);
        CHECK(coverage.undecoded_payload_count == 1U);
        CHECK(coverage.reserved[0] == 0U && coverage.reserved[1] == 0U);
        CHECK(coverage.reserved_padding == 0U);
        CHECK(coverage.reserved2 == 0U);
        CHECK(coverage.hard_reference_count == 0U);
        CHECK(coverage.lazy_reference_target_count == 0U);
    }
}

void test_remap_success_failure_atomicity_and_map_policy() {
    PackageOwner package = make_reference_package(true);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_reference_maps maps{};
    std::vector<std::int32_t> names;
    std::vector<std::int32_t> imports;
    std::vector<std::int32_t> soft_paths;
    std::vector<std::int32_t> exports;
    fill_identity_maps(package.get(), maps, names, imports, soft_paths, exports);
    uasset_error error{};

    /* Identity remap succeeds. */
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);

    const std::vector<std::uint8_t> baseline = write_memory(package.get());
    CHECK(!baseline.empty());

    /* Duplicate nonzero targets are rejected and package remains unchanged. */
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_TARGET);
    maps.names = names.data();
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_memory(package.get()) == baseline);
    CHECK(uasset_package_remap_references(package.get(), &maps, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_HOLDER);

    /* Duplicate target zero is also rejected conservatively. */
    names[static_cast<std::size_t>(N_HOLDER)] = 0;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_memory(package.get()) == baseline);
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_HOLDER);

    /* -1 removal targets are rejected by this pure remap entry point. */
    names[static_cast<std::size_t>(N_HOLDER)] = -1;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_memory(package.get()) == baseline);
    CHECK(uasset_package_remap_references(package.get(), &maps, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_HOLDER);

    /* Out-of-range target, count mismatch and null array with nonzero count fail. */
    names[static_cast<std::size_t>(N_HOLDER)] = 999;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_HOLDER);

    maps.name_count = 1U;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    maps.name_count = static_cast<std::uint32_t>(names.size());
    maps.names = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    maps.names = names.data();

    /* Reserved and struct_size validation. */
    maps.reserved = 1U;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    maps.reserved = 0U;
    maps.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    maps.struct_size = sizeof(maps);
    CHECK(uasset_package_remap_references(nullptr, &maps, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_remap_references(package.get(), nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_memory(package.get()) == baseline);

    /* Successful remap swaps Holder/Target name references. */
    names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_TARGET);
    names[static_cast<std::size_t>(N_TARGET)] = static_cast<std::int32_t>(N_HOLDER);
    set_stale_error(error);
    CHECK(uasset_package_remap_references(package.get(), &maps, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    uasset_export_info info{};
    CHECK(uasset_package_get_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.object_name.index == static_cast<std::int32_t>(N_TARGET));
    const std::vector<std::uint8_t> remapped = write_memory(package.get());
    CHECK(!remapped.empty());
    PackageOwner reopened = open_loaded(remapped);
    if (reopened != nullptr) {
        uasset_export_info reread{};
        CHECK(uasset_package_get_export(reopened.get(), 0U, &reread, nullptr) == UASSET_OK);
        CHECK(reread.object_name.index == static_cast<std::int32_t>(N_TARGET));
    }

    /* Opaque payload that needs rewriting fails with package unchanged. */
    PackageOwner opaque = make_opaque_package();
    CHECK(opaque != nullptr);
    if (opaque != nullptr) {
        uasset_package_reference_maps opaque_maps{};
        std::vector<std::int32_t> opaque_names;
        std::vector<std::int32_t> opaque_imports;
        std::vector<std::int32_t> opaque_soft;
        std::vector<std::int32_t> opaque_exports;
        fill_identity_maps(opaque.get(), opaque_maps, opaque_names, opaque_imports, opaque_soft,
                           opaque_exports);
        const std::vector<std::uint8_t> opaque_baseline = write_memory(opaque.get());
        opaque_names[static_cast<std::size_t>(N_HOLDER)] = static_cast<std::int32_t>(N_TARGET);
        opaque_names[static_cast<std::size_t>(N_TARGET)] = static_cast<std::int32_t>(N_HOLDER);
        opaque_maps.names = opaque_names.data();
        set_stale_error(error);
        CHECK(uasset_package_remap_references(opaque.get(), &opaque_maps, &error) ==
              UASSET_ERROR_PRESERVATION);
        check_error(error, UASSET_ERROR_PRESERVATION);
        CHECK(write_memory(opaque.get()) == opaque_baseline);
    }
}

void test_refresh_dependencies_on_loaded_packages() {
    PackageOwner package = make_reference_package(true);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.depends_map.present = false;
    package->package.depends_map.export_dependencies.clear();
    const std::vector<std::uint8_t> absent_bytes = write_memory(package.get());
    CHECK(!absent_bytes.empty());

    PackageOwner loaded = open_loaded(absent_bytes);
    if (loaded == nullptr) {
        return;
    }
    uasset_error error{};
    set_stale_error(error);
    CHECK(uasset_package_refresh_dependencies(loaded.get(), &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(uasset_package_depends_count(loaded.get(), 0U, &error) == 1U);
    std::int32_t dependency = 0;
    CHECK(uasset_package_get_depends(loaded.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
    CHECK(dependency == 2);
    CHECK(uasset_package_depends_count(loaded.get(), 1U, &error) == 0U);
    const std::vector<std::uint8_t> refreshed_bytes = write_memory(loaded.get());
    CHECK(!refreshed_bytes.empty());
    PackageOwner reopened = open_loaded(refreshed_bytes);
    if (reopened != nullptr) {
        CHECK(uasset_package_depends_count(reopened.get(), 0U, &error) == 1U);
        dependency = 0;
        CHECK(uasset_package_get_depends(reopened.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
        CHECK(dependency == 2);
    }

    /* Refresh replaces stale/changing dependency rows on a loaded package. */
    PackageOwner changing = open_loaded(absent_bytes);
    if (changing != nullptr) {
        changing->package.depends_map.present = true;
        changing->package.depends_map.export_dependencies = {{-1}, {-1}};
        set_stale_error(error);
        CHECK(uasset_package_refresh_dependencies(changing.get(), &error) == UASSET_OK);
        CHECK(uasset_package_depends_count(changing.get(), 0U, &error) == 1U);
        dependency = 0;
        CHECK(uasset_package_get_depends(changing.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
        CHECK(dependency == 2);
        CHECK(uasset_package_depends_count(changing.get(), 1U, &error) == 0U);
        const std::vector<std::uint8_t> changed_bytes = write_memory(changing.get());
        CHECK(!changed_bytes.empty());
        PackageOwner changed_reopened = open_loaded(changed_bytes);
        if (changed_reopened != nullptr) {
            CHECK(uasset_package_depends_count(changed_reopened.get(), 0U, &error) == 1U);
            dependency = 0;
            CHECK(uasset_package_get_depends(changed_reopened.get(), 0U, 0U, &dependency, &error) ==
                  UASSET_OK);
            CHECK(dependency == 2);
        }
    }

    CHECK(uasset_package_refresh_dependencies(nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_scan_coverage_and_undecoded_payloads();
    test_remap_success_failure_atomicity_and_map_policy();
    test_refresh_dependencies_on_loaded_packages();
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.package_references_c_abi\n");
        return 0;
    }
    std::fprintf(stderr, "%d reference C ABI check(s) failed\n", GFailures);
    return 1;
}
