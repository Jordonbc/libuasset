// SPDX-License-Identifier: MPL-2.0

/*
 * edit_property: replace one top-level string property in a package and write a
 * new output file. This example demonstrates UASSET_PROPERTY_EDIT_STRING only;
 * the simple API also supports bool, integer, unsigned, float, name and
 * reference edits.
 *
 * The input package is never modified in place, and an existing output path is
 * never overwritten.
 */

#include <libuasset/libuasset.h>

#include <charconv>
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

struct SnapshotDeleter {
    void operator()(uasset_property_snapshot* snapshot) const noexcept {
        uasset_property_snapshot_release(snapshot);
    }
};

using SnapshotPtr = std::unique_ptr<uasset_property_snapshot, SnapshotDeleter>;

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

bool parse_uint32(const char* text, std::uint32_t& out) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    const std::string_view view(text);
    std::uint32_t value = 0U;
    const char* begin = view.data();
    const char* end = view.data() + view.size();
    const auto result = std::from_chars(begin, end, value, 10);
    if (result.ec != std::errc{} || result.ptr != end) {
        return false;
    }
    out = value;
    return true;
}

void usage(const char* program) {
    std::cerr << "Usage: " << program
              << " <input-package> <output-package> <export-index> <property-name> "
                 "<new-utf8-string>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 6) {
        usage(argc > 0 ? argv[0] : "edit_property");
        return 2;
    }
    const char* input_path = argv[1];
    const char* output_path = argv[2];

    std::uint32_t export_index = 0U;
    if (!parse_uint32(argv[3], export_index)) {
        std::cerr << "Invalid export index \"" << argv[3]
                  << "\": expected an unsigned 32-bit integer.\n";
        usage(argv[0]);
        return 2;
    }
    const char* property_name = argv[4];
    const char* new_text = argv[5];

    if (property_name[0] == '\0') {
        std::cerr << "Property name must not be empty.\n";
        usage(argv[0]);
        return 2;
    }
    if (output_path[0] == '\0') {
        std::cerr << "Output path must not be empty.\n";
        usage(argv[0]);
        return 2;
    }
    if (std::string_view(input_path) == std::string_view(output_path)) {
        std::cerr << "Input and output paths must differ; in-place modification is refused.\n";
        return 1;
    }

    // Refuse to overwrite any existing path, including aliases of the input.
    std::error_code exists_error;
    const bool output_exists = std::filesystem::exists(output_path, exists_error);
    if (exists_error) {
        std::cerr << "Failed to check output path \"" << output_path
                  << "\": " << exists_error.message() << '\n';
        return 1;
    }
    if (output_exists) {
        std::cerr << "Output file \"" << output_path
                  << "\" already exists; refusing to overwrite.\n";
        return 1;
    }

    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);

    uasset_error error{};
    uasset_error_clear(&error);
    PackagePtr package(uasset_package_open_file(input_path, &open_options, &error));
    if (!package) {
        const uasset_status status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to open input package", status, error);
        return 1;
    }

    uasset_property_snapshot* raw_snapshot = nullptr;
    uasset_error_clear(&error);
    uasset_status status =
        uasset_package_read_properties(package.get(), export_index, &raw_snapshot, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read properties for the export", status, error);
        return 1;
    }
    SnapshotPtr snapshot(raw_snapshot);

    uasset_property_query query{};
    query.struct_size = static_cast<std::uint32_t>(sizeof(query));
    query.name = property_name;
    uasset_lookup_result lookup = UASSET_LOOKUP_ABSENT;
    std::uint32_t ordinal = 0U;
    std::uint32_t match_count = 0U;
    uasset_error_clear(&error);
    status = uasset_property_snapshot_find(snapshot.get(), &query, &lookup, &ordinal, &match_count,
                                           &error);
    if (status != UASSET_OK) {
        print_error("Failed to find the property", status, error);
        return 1;
    }
    if (lookup == UASSET_LOOKUP_ABSENT) {
        std::cerr << "Property \"" << property_name << "\" is absent from export " << export_index
                  << ".\n";
        return 1;
    }
    if (lookup == UASSET_LOOKUP_AMBIGUOUS) {
        std::cerr << "Property \"" << property_name << "\" is ambiguous in export " << export_index
                  << " (" << match_count << " matches); refusing to guess.\n";
        return 1;
    }

    uasset_property_edit edit{};
    edit.struct_size = static_cast<std::uint32_t>(sizeof(edit));
    edit.kind = UASSET_PROPERTY_EDIT_STRING;
    edit.text = new_text;

    uasset_error_clear(&error);
    status = uasset_property_snapshot_apply_edit(package.get(), snapshot.get(), ordinal, &edit,
                                                 &error);
    if (status != UASSET_OK) {
        if (status == UASSET_ERROR_UNSUPPORTED_OPERATION) {
            print_error("Unsupported edit for this property", status, error);
        } else if (status == UASSET_ERROR_PRESERVATION) {
            print_error("Edit could not preserve package layout (stale/unsupported change)", status,
                        error);
        } else {
            print_error("Failed to apply property edit", status, error);
        }
        return 1;
    }

    // A successful edit stales the snapshot; release it before validating.
    snapshot.reset();

    uasset_error_clear(&error);
    status = uasset_package_validate(package.get(), 0U, &error);
    if (status != UASSET_OK) {
        print_error("Edited package failed validation", status, error);
        return 1;
    }

    uasset_write_options write_options{};
    uasset_write_options_init(&write_options);
    uasset_error_clear(&error);
    status = uasset_package_write_file(package.get(), output_path, &write_options, &error);
    if (status != UASSET_OK) {
        print_error("Failed to write output package", status, error);
        return 1;
    }
    package.reset();

    // Reopen the saved output read-only to confirm the package and property survived.
    uasset_error_clear(&error);
    const PackagePtr reopened(uasset_package_open_file(output_path, &open_options, &error));
    if (!reopened) {
        const uasset_status open_status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to reopen written output package", open_status, error);
        return 1;
    }

    uasset_package_metadata metadata{};
    uasset_error_clear(&error);
    status = uasset_package_get_metadata(reopened.get(), &metadata, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read reopened package metadata", status, error);
        return 1;
    }
    const OwnedString package_name(metadata.package_name);
    metadata.package_name = {nullptr, 0U};

    uasset_property_snapshot* raw_reopened_snapshot = nullptr;
    uasset_error_clear(&error);
    status = uasset_package_read_properties(reopened.get(), export_index, &raw_reopened_snapshot,
                                            &error);
    if (status != UASSET_OK) {
        print_error("Failed to read reopened properties", status, error);
        return 1;
    }
    SnapshotPtr reopened_snapshot(raw_reopened_snapshot);

    lookup = UASSET_LOOKUP_ABSENT;
    ordinal = 0U;
    match_count = 0U;
    uasset_error_clear(&error);
    status = uasset_property_snapshot_find(reopened_snapshot.get(), &query, &lookup, &ordinal,
                                           &match_count, &error);
    if (status != UASSET_OK) {
        print_error("Failed to confirm edited property in reopened package", status, error);
        return 1;
    }
    if (lookup != UASSET_LOOKUP_FOUND) {
        std::cerr << "Edited property \"" << property_name
                  << "\" was not found after reopening \"" << output_path << "\".\n";
        return 1;
    }

    std::cout << "Wrote \"" << output_path << "\": export " << export_index << " property \""
              << property_name << "\" updated and verified.\n";
    return 0;
}
