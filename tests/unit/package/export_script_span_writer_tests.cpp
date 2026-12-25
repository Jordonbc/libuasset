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
using Package = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

bool check_version(std::int32_t version, const std::filesystem::path& directory) {
    Package package(lu_package_create(nullptr), lu_package_release);
    if (!package) {
        return false;
    }
    // Fixture control only: public authoring targets UE5.9 by default.
    package->package.summary.versions.ue5 = version;
    const std::uint8_t payload[]{0x34, 0x12};
    lu_export_info info{};
    std::uint32_t name = 0, index = UINT32_MAX;
    if (lu_package_add_name(package.get(), "ExactClass", &name, nullptr) != LU_OK) {
        return false;
    }
    std::int32_t class_index = 0;
    if (lu_test_add_object_class_import(package.get(), &class_index, nullptr) != LU_OK) {
        return false;
    }
    info.class_index = class_index;
    info.object_name.index = static_cast<std::int32_t>(name);
    info.first_export_dependency = -1;

    const bool stores_offsets = version >= 1010;
    const char* diagnostic = stores_offsets ? "empty" : "does not store";
    info.script_serialization_start_offset = 1;
    info.script_serialization_end_offset = stores_offsets ? 1 : 2;
    lu_error error{};
    if (lu_package_add_export(package.get(), &info, payload, sizeof(payload), &index, &error) !=
            LU_ERROR_INVALID_ARGUMENT ||
        index != UINT32_MAX || std::string(error.message).find(diagnostic) == std::string::npos ||
        lu_package_export_count(package.get()) != 0) {
        return false;
    }

    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = 0;
    if (lu_package_add_export(package.get(), &info, payload, sizeof(payload), &index, &error) !=
            LU_OK ||
        index != 0 || lu_package_get_export(package.get(), index, &info, &error) != LU_OK ||
        info.has_script_offsets != stores_offsets || info.script_serialization_start_offset != 0 ||
        info.script_serialization_end_offset != 0) {
        return false;
    }

    // Inject impossible internal metadata after valid C authoring. The write
    // validator must reject it before building bytes, even without reparse.
    auto& internal = package->package.exports.entries().front();
    internal.script_serialization_start_offset = 1;
    internal.script_serialization_end_offset = stores_offsets ? 1 : 2;
    lu_write_options options{};
    lu_write_options_init(&options);
    options.verify_after_write = 0;
    std::uint8_t* result = nullptr;
    std::size_t size = 0;
    const auto write = lu_package_write_memory(package.get(), &options, &result, &size, &error);
    const std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)> holder(result,
                                                                             lu_buffer_release);
    if (write != LU_ERROR_MALFORMED_STRUCTURE || result != nullptr || size != 0 ||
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
    if (lu_package_write_file(package.get(), reinterpret_cast<const char*>(name_utf8.c_str()),
                              &options, &error) != LU_ERROR_MALFORMED_STRUCTURE) {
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
