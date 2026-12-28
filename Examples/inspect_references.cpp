// SPDX-License-Identifier: MPL-2.0

/*
 * inspect_references: print the import/export tables of a package and its
 * hard/soft external dependencies without loading any external packages.
 *
 * Consumes only the installed public C ABI; package, dependency snapshot and
 * owned strings are released through local RAII helpers on every path.
 */

#include <libuasset/libuasset.h>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string_view>

namespace {

/// Owns a library-allocated uasset_string and exposes it as string_view.
class OwnedString {
  public:
    OwnedString() noexcept = default;
    explicit OwnedString(uasset_string owned) noexcept : string_(owned) {}

    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;

    ~OwnedString() { uasset_string_release(&string_); }

    uasset_string* out() noexcept { return &string_; }

    std::string_view view() const noexcept {
        return string_.data != nullptr ? std::string_view(string_.data, string_.length)
                                       : std::string_view{};
    }

  private:
    uasset_string string_{};
};

/// Takes ownership of an owned string embedded in a C output struct so RAII
/// releases it and the struct no longer aliases the buffer.
OwnedString take_owned(uasset_string& string) noexcept {
    uasset_string moved = string;
    string = {};
    return OwnedString(moved);
}

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};
using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

struct DependencySnapshotDeleter {
    void operator()(uasset_dependency_snapshot* snapshot) const noexcept {
        uasset_dependency_snapshot_release(snapshot);
    }
};
using DependencySnapshotPtr =
    std::unique_ptr<uasset_dependency_snapshot, DependencySnapshotDeleter>;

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
    if (error.has_offset != 0U) {
        std::cerr << "  offset: " << error.offset << '\n';
    }
}

bool print_object(uasset_package* package, uasset_object_kind kind, std::uint32_t index,
                  uasset_error& error) {
    uasset_object_metadata metadata{};
    uasset_error_clear(&error);
    const uasset_status status =
        uasset_package_get_object_metadata(package, kind, index, &metadata, &error);
    if (status != UASSET_OK) {
        print_error(kind == UASSET_OBJECT_IMPORT ? "Failed to read import metadata"
                                                 : "Failed to read export metadata",
                    status, error);
        return false;
    }
    const OwnedString name = take_owned(metadata.name);
    const OwnedString path = take_owned(metadata.path);
    const OwnedString class_path = take_owned(metadata.class_path);

    const bool is_export = kind == UASSET_OBJECT_EXPORT;
    std::cout << "  " << (is_export ? "export" : "import") << "[" << index << "] name=\""
              << name.view() << "\" path=\"" << path.view() << "\" class_path=\""
              << class_path.view() << "\"";
    if (is_export) {
        std::cout << " is_asset=" << (metadata.is_asset != 0U ? 1 : 0);
    }
    std::cout << '\n';
    return true;
}

bool print_dependency_category(const uasset_dependency_snapshot* snapshot,
                               uasset_dependency_category category, const char* label,
                               uasset_error& error) {
    const std::uint32_t count = uasset_dependency_snapshot_count(snapshot, category);
    std::cout << label << " dependencies: " << count << '\n';
    for (std::uint32_t i = 0U; i < count; ++i) {
        OwnedString name;
        uasset_error_clear(&error);
        const uasset_status status =
            uasset_dependency_snapshot_get(snapshot, category, i, name.out(), &error);
        if (status != UASSET_OK) {
            print_error("Failed to read dependency", status, error);
            return false;
        }
        std::cout << "  " << label << "[" << i << "] " << name.view() << '\n';
    }
    return true;
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <package.uasset|package.umap>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        usage(argc > 0 ? argv[0] : "inspect_references");
        return 2;
    }

    uasset_open_options options{};
    uasset_open_options_init(&options);

    uasset_error error{};
    const PackagePtr package(uasset_package_open_file(argv[1], &options, &error));
    if (!package) {
        const uasset_status status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to open package", status, error);
        return 1;
    }

    uasset_package_metadata metadata{};
    uasset_error_clear(&error);
    uasset_status status = uasset_package_get_metadata(package.get(), &metadata, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read package metadata", status, error);
        return 1;
    }
    const OwnedString package_name = take_owned(metadata.package_name);

    std::cout << "Package: "
              << (package_name.view().empty() ? std::string_view("(none)") : package_name.view())
              << '\n';
    std::cout << "Imports: " << metadata.import_count << '\n';
    for (std::uint32_t i = 0U; i < metadata.import_count; ++i) {
        if (!print_object(package.get(), UASSET_OBJECT_IMPORT, i, error)) {
            return 1;
        }
    }
    std::cout << "Exports: " << metadata.export_count << '\n';
    for (std::uint32_t i = 0U; i < metadata.export_count; ++i) {
        if (!print_object(package.get(), UASSET_OBJECT_EXPORT, i, error)) {
            return 1;
        }
    }

    DependencySnapshotPtr snapshot;
    uasset_error_clear(&error);
    uasset_dependency_snapshot* raw_snapshot = nullptr;
    status = uasset_package_read_dependencies(package.get(), &raw_snapshot, &error);
    snapshot.reset(raw_snapshot);
    if (status != UASSET_OK) {
        print_error("Failed to build dependency snapshot", status, error);
        return 1;
    }
    if (!snapshot) {
        print_error("Failed to build dependency snapshot", UASSET_ERROR_INTERNAL, error);
        return 1;
    }

    if (!print_dependency_category(snapshot.get(), UASSET_DEPENDENCY_CATEGORY_HARD, "HARD",
                                   error)) {
        return 1;
    }
    if (!print_dependency_category(snapshot.get(), UASSET_DEPENDENCY_CATEGORY_SOFT, "SOFT",
                                   error)) {
        return 1;
    }
    return 0;
}
