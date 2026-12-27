// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iostream>
#include <memory>
#include <span>
#include <utility>

#include "api/common/c_api_internal.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using Handle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Edit = std::unique_ptr<uasset_tagged_value_edit, decltype(&uasset_tagged_value_edit_release)>;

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
    Handle package(uasset_package_create(nullptr), uasset_package_release);
    if (package) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
        CHECK(re_add_exports(package.get(), &body, nullptr, 0) == UASSET_OK);
    }
    return package;
}

/** Match all rewritten bytes after independently hash-validating a consumer reopen. */
Handle write_open(uasset_package* package, const recon_bytes& expected) {
    std::uint8_t* raw = nullptr;
    std::size_t length = 0;
    uasset_error error{};
    const uasset_status write =
        uasset_package_write_memory(package, nullptr, &raw, &length, &error);
    const Buffer buffer(raw, uasset_buffer_release);
    CHECK(write == UASSET_OK && buffer != nullptr);
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    Handle reopened(uasset_package_open_memory(raw, length, &options, &error),
                    uasset_package_release);
    CHECK(reopened != nullptr);
    if (reopened) {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        CHECK(uasset_package_get_export_payload(reopened.get(), GExport, &data, &size, nullptr) ==
              UASSET_OK);
        CHECK(data != nullptr && size == expected.size &&
              std::ranges::equal(std::span(data, size), std::span(expected.data, expected.size)));
        uasset_export_info entry{};
        CHECK(uasset_package_get_export(reopened.get(), GExport, &entry, nullptr) == UASSET_OK);
        CHECK(entry.script_serialization_end_offset ==
              static_cast<std::int64_t>(expected.script_end));
    }
    return reopened;
}

/** Guarantee address reuse independently of the allocation strategy in the public C test. */
void recycled_address(uasset_package* package, const recon_bytes& before,
                      const recon_bytes& changed) {
    Handle first = write_open(package, before);
    Handle second = write_open(package, before);
    if (!first || !second) {
        return;
    }
    alignas(uasset_package) std::array<std::byte, sizeof(uasset_package)> storage{};
    uasset_package* cell = std::construct_at(reinterpret_cast<uasset_package*>(storage.data()));
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(cell);
    cell->package = std::move(first->package);
    uasset_tagged_value_edit* old_raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(cell, GExport, GOrdinal, &old_raw, nullptr) ==
          UASSET_OK);
    const Edit old_edit(old_raw, uasset_tagged_value_edit_release);
    std::destroy_at(cell);

    cell = std::construct_at(reinterpret_cast<uasset_package*>(storage.data()));
    CHECK(reinterpret_cast<std::uintptr_t>(cell) == address);
    cell->package = std::move(second->package);
    uasset_tagged_value_edit* current_raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(cell, GExport, GOrdinal, &current_raw,
                                                   nullptr) == UASSET_OK);
    const Edit current(current_raw, uasset_tagged_value_edit_release);
    CHECK(uasset_package_apply_tagged_value_edit(cell, old_edit.get(), changed.data, changed.size,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_open(cell, before) != nullptr);
    std::destroy_at(cell);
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
    uasset_tagged_value_edit* raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(package.get(), GExport, GOrdinal, &raw,
                                                   nullptr) == UASSET_OK);
    Edit edit(raw, uasset_tagged_value_edit_release);
    const recon_bytes wrong_endian = re_nested_value("invalid for this endian", 0);
    CHECK(uasset_package_apply_tagged_value_edit(package.get(), edit.get(), wrong_endian.data,
                                                 wrong_endian.size,
                                                 nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(write_open(package.get(), initial) != nullptr);
    CHECK(uasset_package_apply_tagged_value_edit(package.get(), edit.get(), grown.data, grown.size,
                                                 nullptr) == UASSET_OK);
    package = write_open(package.get(), bigger);
    if (!package) {
        return 1;
    }
    raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(package.get(), GExport, GOrdinal, &raw,
                                                   nullptr) == UASSET_OK);
    edit.reset(raw);
    CHECK(uasset_package_apply_tagged_value_edit(package.get(), edit.get(), shrunk.data,
                                                 shrunk.size, nullptr) == UASSET_OK);
    CHECK(write_open(package.get(), smaller) != nullptr);
    recycled_address(source.get(), initial, grown);
    return GFailures != 0;
}
