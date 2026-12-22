#include <libuasset/libuasset_object_properties.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <span>

#include "c_api_internal.h"
#include "support/tagged_reconstruction_fixture.h"

namespace {

using Handle = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Buffer = std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)>;
using Edit = std::unique_ptr<lu_tagged_value_edit, decltype(&lu_tagged_value_edit_release)>;

constexpr std::uint32_t GExport = 0;
constexpr std::uint32_t GOrdinal = 0;
constexpr int GSwapped = 1;
int GFailures = 0;

void check(bool result, const char* expression, int line) {
    if (!result) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

/** Select the opposite byte order solely in the controlled fixture; all edits use the C API. */
Handle fixture(const recon_bytes& body) {
    Handle package(lu_package_create(nullptr), lu_package_release);
    if (package) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
        CHECK(re_add_exports(package.get(), &body, nullptr, 0) == LU_OK);
    }
    return package;
}

/** Match all rewritten bytes after independently hash-validating a consumer reopen. */
Handle write_open(lu_package* package, const recon_bytes& expected) {
    std::uint8_t* raw = nullptr;
    std::size_t length = 0;
    lu_error error{};
    const lu_status write = lu_package_write_memory(package, nullptr, &raw, &length, &error);
    const Buffer buffer(raw, lu_buffer_release);
    CHECK(write == LU_OK && buffer != nullptr);
    lu_open_options options{};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    Handle reopened(lu_package_open_memory(raw, length, &options, &error), lu_package_release);
    CHECK(reopened != nullptr);
    if (reopened) {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        CHECK(lu_package_get_export_payload(reopened.get(), GExport, &data, &size, nullptr) == LU_OK);
        CHECK(data != nullptr && size == expected.size &&
              std::ranges::equal(std::span(data, size), std::span(expected.data, expected.size)));
        lu_export_info entry{};
        CHECK(lu_package_get_export(reopened.get(), GExport, &entry, nullptr) == LU_OK);
        CHECK(entry.script_serialization_end_offset == static_cast<std::int64_t>(expected.script_end));
    }
    return reopened;
}

} // namespace

int main() {
    const recon_bytes original = re_nested_value("swapped old", GSwapped);
    const recon_bytes grown = re_nested_value("a much longer swapped string", GSwapped);
    const recon_bytes shrunk = re_nested_value("z", GSwapped);
    const recon_bytes initial = re_export(&original, GSwapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes bigger = re_export(&grown, GSwapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes smaller = re_export(&shrunk, GSwapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const Handle source = fixture(initial);
    CHECK(source != nullptr);
    if (!source) {
        return 1;
    }
    Handle package = write_open(source.get(), initial);
    if (!package) {
        return 1;
    }
    lu_tagged_value_edit* raw = nullptr;
    CHECK(lu_package_prepare_tagged_value_edit(package.get(), GExport, GOrdinal, &raw, nullptr) ==
          LU_OK);
    Edit edit(raw, lu_tagged_value_edit_release);
    const recon_bytes wrong_endian = re_nested_value("invalid for this endian", 0);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), wrong_endian.data,
                                             wrong_endian.size, nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(write_open(package.get(), initial) != nullptr);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), grown.data, grown.size,
                                             nullptr) == LU_OK);
    package = write_open(package.get(), bigger);
    if (!package) {
        return 1;
    }
    raw = nullptr;
    CHECK(lu_package_prepare_tagged_value_edit(package.get(), GExport, GOrdinal, &raw, nullptr) ==
          LU_OK);
    edit.reset(raw);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), shrunk.data, shrunk.size,
                                             nullptr) == LU_OK);
    CHECK(write_open(package.get(), smaller) != nullptr);
    return GFailures != 0;
}
