#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"
#include "support/schema/class_import_fixture.h"

namespace {
using Package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

bool check_version(std::int32_t version, const std::filesystem::path& directory) {
    Package package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return false;
    }
    // Fixture control only: public authoring targets UE5.9 by default.
    package->package.summary.versions.ue5 = version;
    const std::uint8_t payload[]{0x34, 0x12};
    uasset_export_info info{};
    std::uint32_t name = 0, index = UINT32_MAX;
    if (uasset_package_add_name(package.get(), "ExactClass", &name, nullptr) != UASSET_OK) {
        return false;
    }
    std::int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package.get(), &class_index, nullptr) != UASSET_OK) {
        return false;
    }
    info.class_index = class_index;
    info.object_name.index = static_cast<std::int32_t>(name);
    info.first_export_dependency = -1;

    const bool stores_offsets = version >= 1010;
    const char* diagnostic = stores_offsets ? "empty" : "does not store";
    info.script_serialization_start_offset = 1;
    info.script_serialization_end_offset = stores_offsets ? 1 : 2;
    uasset_error error{};
    if (uasset_package_add_export(package.get(), &info, payload, sizeof(payload), &index, &error) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        index != UINT32_MAX || std::string(error.message).find(diagnostic) == std::string::npos ||
        uasset_package_export_count(package.get()) != 0) {
        return false;
    }

    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = 0;
    if (uasset_package_add_export(package.get(), &info, payload, sizeof(payload), &index, &error) !=
            UASSET_OK ||
        index != 0 || uasset_package_get_export(package.get(), index, &info, &error) != UASSET_OK ||
        info.has_script_offsets != stores_offsets || info.script_serialization_start_offset != 0 ||
        info.script_serialization_end_offset != 0) {
        return false;
    }

    // Inject impossible internal metadata after valid C authoring. The write
    // validator must reject it before building bytes, even without reparse.
    auto& internal = package->package.exports.entries().front();
    internal.script_serialization_start_offset = 1;
    internal.script_serialization_end_offset = stores_offsets ? 1 : 2;
    uasset_write_options options{};
    uasset_write_options_init(&options);
    options.verify_after_write = 0;
    std::uint8_t* result = nullptr;
    std::size_t size = 0;
    const auto write = uasset_package_write_memory(package.get(), &options, &result, &size, &error);
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> holder(result,
                                                                             uasset_buffer_release);
    if (write != UASSET_ERROR_MALFORMED_STRUCTURE || result != nullptr || size != 0 ||
        std::string(error.message).find(diagnostic) == std::string::npos) {
        return false;
    }

    if (directory.empty()) {
        return true;
    }
    const auto output = directory / (stores_offsets ? "current.uasset" : "legacy.uasset");
    const std::string sentinel("existing output cannot change");
    {
        std::ofstream proof(output, std::ios::binary);
        proof << sentinel;
        if (!proof) {
            return false;
        }
    }
    const auto name_utf8 = output.u8string();
    if (uasset_package_write_file(package.get(), reinterpret_cast<const char*>(name_utf8.c_str()),
                              &options, &error) != UASSET_ERROR_MALFORMED_STRUCTURE) {
        return false;
    }
    std::ifstream proof(output, std::ios::binary);
    return proof && std::string(std::istreambuf_iterator<char>(proof), {}) == sentinel;
}
} // namespace

int main(int argc, char** argv) {
    std::filesystem::path output_dir;
    if (argc == 2) {
        output_dir = argv[1];
        std::error_code error;
        std::filesystem::create_directories(output_dir, error);
        if (error) {
            return 1;
        }
    }
    for (const std::int32_t version : {1009, 1010, 1018}) {
        if (!check_version(version, output_dir)) {
            std::fprintf(stderr, "Script span writer case failed at UE5 version %d\n", version);
            return 1;
        }
    }
    return 0;
}
