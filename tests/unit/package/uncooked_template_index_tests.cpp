// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "support/schema/class_import_fixture.h"

namespace {
using Package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using OwnedBytes = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
constexpr std::uint8_t kPayload[] = {0x11, 0x22, 0x33};
constexpr std::size_t kTemplateOffset = 2 * sizeof(std::int32_t);
constexpr std::int32_t kTemplate = 2; // second export
constexpr std::int32_t kObjectClassIndex = -2;

Package make_authored_package() {
    Package fresh(uasset_package_create(nullptr), uasset_package_release);
    if (!fresh) {
        return fresh;
    }
    std::int32_t class_index = 0;
    if (uasset_test_add_object_class_import(fresh.get(), &class_index, nullptr) != UASSET_OK ||
        class_index != kObjectClassIndex) {
        return Package(nullptr, uasset_package_release);
    }
    for (const char* object : {"Asset", "Target"}) {
        uasset_export_info info{};
        std::uint32_t name = 0, index = 0;
        if (uasset_package_add_name(fresh.get(), object, &name, nullptr) != UASSET_OK) {
            return Package(nullptr, uasset_package_release);
        }
        info.class_index = class_index;
        info.object_name.index = static_cast<std::int32_t>(name);
        info.first_export_dependency = -1;
        if (uasset_package_add_export(fresh.get(), &info, kPayload, sizeof(kPayload), &index,
                                      nullptr) != UASSET_OK) {
            return Package(nullptr, uasset_package_release);
        }
    }
    return fresh;
}

bool diagnostic_is_template(const uasset_error& error) {
    return std::string_view(error.section) == "export-table" &&
           std::string_view(error.message).find("TemplateIndex must be 0") !=
               std::string_view::npos;
}

bool refuses_authoring(std::int32_t ue4, const std::filesystem::path& output_dir) {
    auto package = make_authored_package();
    if (!package) {
        return false;
    }
    // Public authoring defaults to UE5.9. Exercise the older field gates by
    // explicitly selecting old versions in this isolated programmatic fixture.
    package->package.summary.versions.ue4 = ue4;
    if (ue4 < 522) {
        package->package.summary.versions.ue5 = 0;
    }
    uasset_export_info info{};
    info.class_index = kObjectClassIndex;
    std::uint32_t name = 0, index = UINT32_MAX;
    if (uasset_package_add_name(package.get(), "Attempt", &name, nullptr) != UASSET_OK) {
        return false;
    }
    info.object_name.index = static_cast<std::int32_t>(name);
    info.first_export_dependency = -1;
    info.template_index = 1;
    uasset_error error{};
    const auto add = uasset_package_add_export(package.get(), &info, nullptr, 0, &index, &error);
    const bool author_ok = add == UASSET_ERROR_INVALID_ARGUMENT && diagnostic_is_template(error) &&
                           index == UINT32_MAX && uasset_package_export_count(package.get()) == 2;
    if (!author_ok) {
        std::fprintf(stderr, "UE4 %d add status: %d; %s\n", ue4, add, error.message);
    }
    // Use an independent fresh object even when a red authoring test admitted
    // the previous invalid export.
    package = make_authored_package();
    if (!package) {
        return false;
    }
    package->package.summary.versions.ue4 = ue4;
    if (ue4 < 522) {
        package->package.summary.versions.ue5 = 0;
    }

    // Represent impossible state reached by a native caller. The writer must
    // fail independently of authoring, without relying on post-write reparse.
    package->package.exports.entries().front().template_index = kTemplate;
    uasset_write_options write;
    uasset_write_options_init(&write);
    write.verify_after_write = 0;
    std::uint8_t* bytes = nullptr;
    std::size_t length = 17;
    const auto status = uasset_package_write_memory(package.get(), &write, &bytes, &length, &error);
    const OwnedBytes holder(bytes, uasset_buffer_release);
    if (status != UASSET_ERROR_MALFORMED_STRUCTURE || !diagnostic_is_template(error) ||
        bytes != nullptr || length != 17) {
        std::fprintf(stderr, "UE4 %d write status: %d; %s\n", ue4, status, error.message);
        return false;
    }
    if (output_dir.empty()) {
        return author_ok;
    }
    const auto output = output_dir / ("existing-" + std::to_string(ue4) + ".uasset");
    constexpr std::string_view sentinel = "existing bytes must remain";
    {
        std::ofstream file(output, std::ios::binary);
        if (!(file << sentinel)) {
            return false;
        }
    }
    const auto utf8 = output.u8string();
    if (uasset_package_write_file(package.get(), reinterpret_cast<const char*>(utf8.c_str()),
                                  &write, &error) != UASSET_ERROR_MALFORMED_STRUCTURE ||
        !diagnostic_is_template(error)) {
        return false;
    }
    std::ifstream file(output, std::ios::binary);
    return author_ok && file && std::string(std::istreambuf_iterator<char>(file), {}) == sentinel;
}

bool preserves_loaded_value() {
    auto authored = make_authored_package();
    if (!authored) {
        return false;
    }
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    if (uasset_package_write_memory(authored.get(), nullptr, &bytes, &size, nullptr) != UASSET_OK) {
        return false;
    }
    const OwnedBytes source(bytes, uasset_buffer_release);
    const Package seed(uasset_package_open_memory(bytes, size, nullptr, nullptr),
                       uasset_package_release);
    if (!seed || !seed->package.summary.has_saved_hash ||
        seed->package.summary.payload_toc_offset > 0) {
        return false;
    }
    const auto table_start = static_cast<std::size_t>(seed->package.export_range.offset);
    const auto hash_start = static_cast<std::size_t>(seed->package.summary.saved_hash_offset);
    if (table_start + kTemplateOffset + sizeof(kTemplate) > size || hash_start + 20 > size) {
        return false;
    }
    // Independently author a raw nonzero wire field. The ordinary supported
    // writer never emits this when creating an uncooked package. Reader
    // tolerance allows inspecting and exactly preserving this existing field.
    std::vector<std::uint8_t> wire(bytes, bytes + size);
    wire[table_start + kTemplateOffset] = static_cast<std::uint8_t>(kTemplate);
    std::fill_n(wire.begin() + static_cast<std::ptrdiff_t>(hash_start), 20, 0);
    const auto hash = libuasset::blake3_20(std::span<const std::uint8_t>(wire));
    std::copy(hash.begin(), hash.end(), wire.begin() + static_cast<std::ptrdiff_t>(hash_start));
    uasset_open_options open;
    uasset_open_options_init(&open);
    open.verify_saved_hash = 1;
    const Package loaded(uasset_package_open_memory(wire.data(), wire.size(), &open, nullptr),
                         uasset_package_release);
    uasset_export_info info{};
    if (!loaded || uasset_package_get_export(loaded.get(), 0, &info, nullptr) != UASSET_OK ||
        info.template_index != kTemplate) {
        return false;
    }
    bytes = nullptr;
    size = 0;
    if (uasset_package_write_memory(loaded.get(), nullptr, &bytes, &size, nullptr) != UASSET_OK) {
        return false;
    }
    const OwnedBytes rewritten(bytes, uasset_buffer_release);
    return size == wire.size() && std::equal(wire.begin(), wire.end(), bytes);
}
} // namespace

int main(int argc, char** argv) {
    std::filesystem::path output;
    if (argc == 2) {
        output = argv[1];
        std::error_code error;
        std::filesystem::create_directories(output, error);
        if (error) {
            return 1;
        }
    }
    bool ok = preserves_loaded_value();
    if (!ok) {
        std::fputs("Loaded raw TemplateIndex did not round-trip byte-exactly\n", stderr);
    }
    for (const std::int32_t version : {507, 508, 522}) {
        if (!refuses_authoring(version, output)) {
            std::fprintf(stderr, "Fresh uncooked TemplateIndex was not rejected at UE4 %d\n",
                         version);
            ok = false;
        }
    }
    return ok ? 0 : 1;
}
