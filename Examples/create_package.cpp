// SPDX-License-Identifier: MPL-2.0

/*
 * create_package: build a minimal valid package programmatically, write it to a
 * new file (never overwriting an existing path), then reopen it read-only and
 * print a short summary.
 */

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string_view>
#include <system_error>

namespace {

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};

using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

class OwnedString {
public:
    OwnedString() noexcept : value_{nullptr, 0U} {}
    explicit OwnedString(uasset_string owned) noexcept : value_(owned) {}
    ~OwnedString() { uasset_string_release(&value_); }

    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;

    OwnedString(OwnedString&& other) noexcept : value_(other.value_) {
        other.value_ = {nullptr, 0U};
    }

    OwnedString& operator=(OwnedString&& other) noexcept {
        if (this != &other) {
            uasset_string_release(&value_);
            value_ = other.value_;
            other.value_ = {nullptr, 0U};
        }
        return *this;
    }

    uasset_string* out() noexcept { return &value_; }

    std::string_view view() const noexcept {
        return value_.data != nullptr ? std::string_view(value_.data, value_.length)
                                      : std::string_view{};
    }

private:
    uasset_string value_;
};

void print_error(const char* context, uasset_status status, const uasset_error& error) {
    std::cerr << context << ": " << uasset_status_name(status) << " (status "
              << static_cast<int>(status) << ")\n";
    if (error.category[0] != '\0') {
        std::cerr << "  category: " << error.category << '\n';
    }
    if (error.message[0] != '\0') {
        std::cerr << "  message: " << error.message << '\n';
    }
    if (error.section[0] != '\0') {
        std::cerr << "  section: " << error.section << '\n';
    }
    if (error.path[0] != '\0') {
        std::cerr << "  path: " << error.path << '\n';
    }
    if (error.limit[0] != '\0') {
        std::cerr << "  limit: " << error.limit << '\n';
    }
    if (error.has_offset != 0U) {
        std::cerr << "  offset: " << error.offset << '\n';
    }
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <output.uasset>\n";
}

bool add_name(uasset_package* package, const char* text, std::int32_t& out_index,
              uasset_error& error) {
    std::uint32_t index = 0U;
    if (uasset_package_add_name(package, text, &index, &error) != UASSET_OK) {
        return false;
    }
    out_index = static_cast<std::int32_t>(index);
    return true;
}

bool add_import(uasset_package* package, std::int32_t class_package, std::int32_t class_name,
                std::int32_t outer_index, std::int32_t object_name, uasset_error& error) {
    uasset_import_info info{};
    std::uint32_t index = 0U;
    info.class_package.index = class_package;
    info.class_name.index = class_name;
    info.outer_index = outer_index;
    info.object_name.index = object_name;
    return uasset_package_add_import(package, &info, &index, &error) == UASSET_OK;
}

PackagePtr build_minimal_package(uasset_error& error) {
    static const std::uint8_t payload[1] = {0U};
    std::int32_t none_name = 0;
    std::int32_t core_package = 0;
    std::int32_t package_name = 0;
    std::int32_t class_name = 0;
    std::int32_t object_name = 0;
    std::int32_t asset_name = 0;
    uasset_export_info export_info{};
    std::uint32_t export_index = 0U;

    PackagePtr package(uasset_package_create(&error));
    if (!package) {
        return package;
    }

    // Name index 0 is conventionally "None".
    if (!add_name(package.get(), "None", none_name, error) || none_name != 0 ||
        !add_name(package.get(), "/Script/CoreUObject", core_package, error) ||
        !add_name(package.get(), "Package", package_name, error) ||
        !add_name(package.get(), "Class", class_name, error) ||
        !add_name(package.get(), "Object", object_name, error) ||
        !add_name(package.get(), "TestAsset", asset_name, error)) {
        return nullptr;
    }

    // Import 0: the package object. Import 1: the UObject class.
    if (!add_import(package.get(), core_package, package_name, 0, core_package, error) ||
        !add_import(package.get(), core_package, class_name, -1, object_name, error)) {
        return nullptr;
    }

    export_info.class_index = -2; // reference to import 1 (Object/Class)
    export_info.super_index = 0;
    export_info.template_index = 0;
    export_info.outer_index = 0;
    export_info.object_name.index = asset_name;
    export_info.object_flags = 0U;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = 1;
    if (uasset_package_add_export(package.get(), &export_info, payload, sizeof(payload),
                                  &export_index, &error) != UASSET_OK) {
        return nullptr;
    }
    return package;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        usage(argc > 0 ? argv[0] : "create_package");
        return 2;
    }
    const char* output_path = argv[1];

    // Refuse to clobber an existing file.
    std::error_code exists_error;
    const bool output_exists = std::filesystem::exists(output_path, exists_error);
    if (exists_error) {
        std::cerr << "Failed to check output path \"" << output_path
                  << "\": " << exists_error.message() << '\n';
        return 1;
    }
    if (output_exists) {
        std::cerr << "Refusing to overwrite existing file: " << output_path << '\n';
        return 1;
    }

    uasset_error error{};
    uasset_error_clear(&error);
    PackagePtr package = build_minimal_package(error);
    if (!package) {
        const uasset_status status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to create package", status, error);
        return 1;
    }

    uasset_error_clear(&error);
    uasset_status status = uasset_package_validate(package.get(), 0U, &error);
    if (status != UASSET_OK) {
        print_error("Created package failed validation", status, error);
        return 1;
    }

    // Programmatic packages cannot verify a stored SavedHash; the writer computes
    // the serialized digest and self-verifies the output with these options.
    uasset_write_options write_options{};
    uasset_write_options_init(&write_options);
    uasset_error_clear(&error);
    status = uasset_package_write_file(package.get(), output_path, &write_options, &error);
    if (status != UASSET_OK) {
        print_error("Failed to write package", status, error);
        return 1;
    }
    package.reset();

    std::cout << "Wrote package: " << output_path << '\n';

    // Reopen the written file read-only and inspect it.
    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    uasset_error_clear(&error);
    const PackagePtr reopened(uasset_package_open_file(output_path, &open_options, &error));
    if (!reopened) {
        const uasset_status open_status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to reopen written package", open_status, error);
        return 1;
    }

    uasset_package_metadata metadata{};
    uasset_error_clear(&error);
    status = uasset_package_get_metadata(reopened.get(), &metadata, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read reopened metadata", status, error);
        return 1;
    }
    // Take ownership of the embedded owned string so RAII releases it.
    const OwnedString package_name(metadata.package_name);
    metadata.package_name = {nullptr, 0U};

    std::cout << "Reopened package: "
              << (package_name.view().empty() ? std::string_view("(none)") : package_name.view())
              << '\n';
    std::cout << "  names:   " << metadata.name_count << '\n';
    std::cout << "  imports: " << metadata.import_count << '\n';
    std::cout << "  exports: " << metadata.export_count << '\n';

    uasset_error_clear(&error);
    status = uasset_package_validate(reopened.get(), 1U, &error);
    if (status != UASSET_OK) {
        print_error("Reopened package failed validation", status, error);
        return 1;
    }
    std::cout << "Reopened package validation: valid (SavedHash verified)\n";
    return 0;
}
