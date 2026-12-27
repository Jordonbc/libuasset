// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/soft_path.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
constexpr uasset_custom_version_key GFortniteMain{0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                  0x0deac7d6U};
constexpr int32_t GModern = 193;
constexpr int32_t GHistorical = 192;
constexpr size_t GFramePrefix = 1;
constexpr uint32_t GSoftWidth = 4;
constexpr uint32_t GDirectWidth = 22;

enum : uint32_t {
    None,
    Core,
    PackageClass,
    Class,
    Object,
    Holder,
    Tag,
    SoftType,
    OwnerPath,
    OtherPath,
    Asset,
    Renamed
};
unsigned GFailures;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Write an independent byte-order vector, not the codec under test. */
void word(std::vector<uint8_t>& out, uint32_t n, bool swapped) {
    for (size_t i = 0; i < sizeof(n); ++i)
        out.push_back(static_cast<uint8_t>(n >> ((swapped ? sizeof(n) - 1 - i : i) * 8)));
}

/** Encode both words of a stored FName. */
void name(std::vector<uint8_t>& out, uint32_t index, uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

/** Build an independent plain modern tag and surrounding unmanaged bytes. */
std::vector<uint8_t> fixture_wire(bool indexed, bool swapped, size_t& value_start) {
    std::vector<uint8_t> wire{0xaa};
    name(wire, Tag, 0, swapped);
    name(wire, SoftType, 0, swapped);
    word(wire, 0, swapped); /* no complete-type children */
    word(wire, indexed ? GSoftWidth : GDirectWidth, swapped);
    wire.push_back(0);
    value_start = wire.size();
    if (indexed) {
        word(wire, 0, swapped);
    } else {
        name(wire, OwnerPath, 1, swapped);
        name(wire, Asset, 0, swapped);
        word(wire, 2, swapped);
        wire.push_back('o');
        wire.push_back('k');
    }
    name(wire, None, 0, swapped);
    wire.push_back(0xbe);
    return wire;
}

/** Build a package with generated names, a preexisting soft-package
 * dependency and, in indexed mode, exact ordered soft object path entries. */
PackageOwner fixture(const std::vector<uint8_t>& wire, const uasset_tagged_stream_range& range,
                     bool indexed, bool swapped, int32_t version) {
    PackageOwner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p);
    if (!p)
        return p;
    if (version >= 0)
        CHECK(uasset_package_declare_custom_version(p.get(), GFortniteMain, version, nullptr) ==
              UASSET_OK);
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* const names[]{
        "None",   "/Script/CoreUObject", "Package",        "Class",       "Object", "Holder",
        "Target", "SoftObjectProperty",  "/Game/Original", "/Game/Other", "Asset",  "Renamed"};
    uint32_t idx = 0;
    for (const char* n : names)
        CHECK(uasset_package_add_name(p.get(), n, &idx, nullptr) == UASSET_OK);
    p->package.soft_package_references.references.push_back({OwnerPath, 1});
    if (indexed) {
        std::vector<libuasset::SoftObjectPath>& table = p->package.soft_object_paths.entries;
        const struct Entry {
            int32_t package_name, package_suffix, asset_name;
            const char* subpath;
        } entries[] = {{OwnerPath, 1, Asset, "ok"},
                       {OwnerPath, 1, Renamed, "Different width is allowed in the table"},
                       {OtherPath, 1, Renamed, "cross-package"},
                       {OwnerPath, 0, Renamed, "same name, different suffix"},
                       {None, 0, None, ""}};
        for (const Entry& value : entries) {
            libuasset::SoftObjectPath path;
            path.package_name = {value.package_name, value.package_suffix};
            path.asset_name = {value.asset_name, 0};
            path.sub_path.bytes = value.subpath;
            table.push_back(path);
        }
    }
    uasset_import_info i{};
    i.class_package.index = Core;
    i.class_name.index = PackageClass;
    i.object_name.index = Core;
    CHECK(uasset_package_add_import(p.get(), &i, &idx, nullptr) == UASSET_OK);
    i.class_name.index = Class;
    i.object_name.index = Object;
    i.outer_index = -1;
    CHECK(uasset_package_add_import(p.get(), &i, &idx, nullptr) == UASSET_OK);
    uasset_export_info e{};
    e.class_index = -2;
    e.object_name.index = Holder;
    e.first_export_dependency = -1;
    e.script_serialization_start_offset = static_cast<int64_t>(range.offset);
    e.script_serialization_end_offset = static_cast<int64_t>(range.offset + range.length);
    CHECK(uasset_package_add_export(p.get(), &e, wire.data(), wire.size(), &idx, nullptr) ==
          UASSET_OK);
    return p;
}

/** Open actual serialized bytes with SavedHash validation. */
PackageOwner reopen(const PackageOwner& p, std::vector<uint8_t>& serialized) {
    uint8_t* file = nullptr;
    size_t n = 0;
    uasset_error error{};
    CHECK(uasset_package_write_memory(p.get(), nullptr, &file, &n, &error) == UASSET_OK);
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    PackageOwner result(uasset_package_open_memory(file, n, &options, &error),
                        uasset_package_release);
    if (!result)
        std::fprintf(stderr, "soft path reopen: %s\n", error.message);
    CHECK(result);
    if (file)
        serialized.assign(file, file + n);
    uasset_buffer_release(file);
    return result;
}

/** Observe the complete uninterpreted payload, not only the typed value. */
void exact(const PackageOwner& p, const std::vector<uint8_t>& wire) {
    const uint8_t* before = nullptr;
    size_t n = 0;
    CHECK(uasset_package_get_export_payload(p.get(), 0, &before, &n, nullptr) == UASSET_OK &&
          before && n == wire.size() && std::equal(wire.begin(), wire.end(), before));
}

/** Compare exact bounded raw package-section bytes across actual writes. */
void equal_section(const std::vector<uint8_t>& before, int32_t before_offset,
                   const std::vector<uint8_t>& after, int32_t after_offset, size_t size) {
    if (before_offset < 0 || after_offset < 0) {
        CHECK(false);
        return;
    }
    const size_t begin_old = static_cast<size_t>(before_offset);
    const size_t begin_new = static_cast<size_t>(after_offset);
    if (begin_old > before.size() || size > before.size() - begin_old || begin_new > after.size() ||
        size > after.size() - begin_new) {
        CHECK(false);
        return;
    }
    CHECK(before_offset == after_offset &&
          std::equal(before.begin() + before_offset, before.begin() + before_offset + size,
                     after.begin() + after_offset));
}

/** Run accepted and rejected indexed/direct changes in both byte orders. */
void exercise(bool indexed, bool swapped, int32_t version) {
    size_t at = 0;
    std::vector<uint8_t> wire = fixture_wire(indexed, swapped, at);
    const uasset_tagged_stream_range range{GFramePrefix, wire.size() - 2, 0, 0};
    const PackageOwner author = fixture(wire, range, indexed, swapped, version);
    if (!author)
        return;
    std::vector<uint8_t> before;
    const PackageOwner p = reopen(author, before);
    if (!p)
        return;
    const uint8_t replacement[]{0xc2, 0xa9};
    if (version != GModern) {
        CHECK(uasset_package_set_soft_path_property_inline(
                  p.get(), &range, 0, {Renamed, 2}, replacement, sizeof(replacement), nullptr) ==
              UASSET_ERROR_UNSUPPORTED_VERSION);
        exact(p, wire);
        return;
    }

    std::vector<uint8_t> expected;
    std::vector<std::string> before_table;
    if (indexed) {
        const uint32_t count = uasset_package_soft_object_path_count(p.get());
        CHECK(count == 5);
        for (uint32_t i = 0; i < count; ++i) {
            uasset_string display{};
            CHECK(uasset_package_get_soft_object_path(p.get(), i, &display, nullptr) == UASSET_OK);
            before_table.emplace_back(display.data ? display.data : "", display.length);
            uasset_string_release(&display);
        }
        CHECK(uasset_package_set_soft_path_property_inline(
                  p.get(), &range, 0, {Renamed, 2}, replacement, sizeof(replacement), nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        for (const int32_t rejected : {2, 3, 4})
            CHECK(uasset_package_set_soft_path_property_index(
                      p.get(), &range, 0, rejected, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        for (const int32_t rejected : {-1, 5})
            CHECK(uasset_package_set_soft_path_property_index(
                      p.get(), &range, 0, rejected, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        exact(p, wire);
        CHECK(uasset_package_set_soft_path_property_index(p.get(), &range, 0, 1, nullptr) ==
              UASSET_OK);
        word(expected, 1, swapped);
    } else {
        CHECK(uasset_package_set_soft_path_property_index(p.get(), &range, 0, 0, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(uasset_package_set_soft_path_property_inline(p.get(), &range, 0, {Renamed, 2},
                                                           nullptr, 0, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        exact(p, wire);
        CHECK(uasset_package_set_soft_path_property_inline(p.get(), &range, 0, {Renamed, 2},
                                                           replacement, sizeof(replacement),
                                                           nullptr) == UASSET_OK);
        name(expected, OwnerPath, 1, swapped);
        name(expected, Renamed, 2, swapped);
        word(expected, sizeof(replacement), swapped);
        expected.insert(expected.end(), std::begin(replacement), std::end(replacement));
    }
    std::copy(expected.begin(), expected.end(), wire.begin() + static_cast<ptrdiff_t>(at));
    std::vector<uint8_t> after;
    const PackageOwner result = reopen(p, after);
    if (!result)
        return;
    exact(result, wire);
    uasset_soft_path_value view{};
    CHECK(uasset_package_get_soft_path_property(result.get(), &range, 0, &view, nullptr) ==
          UASSET_OK);
    CHECK(view.table_index == (indexed ? 1 : -1) && view.package_name.index == OwnerPath &&
          view.package_name.number == 1 && view.asset_name.index == Renamed &&
          view.asset_name.number == (indexed ? 0 : 2));
    uasset_string_release(&view.sub_path);
    CHECK(uasset_package_soft_object_path_count(result.get()) == before_table.size());
    const std::vector<libuasset::SoftObjectPath>& old_paths = p->package.soft_object_paths.entries;
    const std::vector<libuasset::SoftObjectPath>& new_paths =
        result->package.soft_object_paths.entries;
    CHECK(old_paths.size() == new_paths.size());
    for (size_t i = 0; i < std::min(old_paths.size(), new_paths.size()); ++i) {
        CHECK(old_paths[i].variant == new_paths[i].variant &&
              old_paths[i].package_name == new_paths[i].package_name &&
              old_paths[i].asset_name == new_paths[i].asset_name &&
              old_paths[i].sub_path == new_paths[i].sub_path);
    }
    for (uint32_t i = 0; i < before_table.size(); ++i) {
        uasset_string display{};
        CHECK(uasset_package_get_soft_object_path(result.get(), i, &display, nullptr) ==
                  UASSET_OK &&
              display.data && before_table[i] == std::string(display.data, display.length));
        uasset_string_release(&display);
    }
    uasset_name_ref dependency{};
    CHECK(uasset_package_soft_package_reference_count(result.get()) == 1);
    CHECK(uasset_package_get_soft_package_reference(result.get(), 0, &dependency, nullptr) ==
              UASSET_OK &&
          dependency.index == OwnerPath && dependency.number == 1);
    const libuasset::PackageSummary& before_summary = p->package.summary;
    const libuasset::PackageSummary& after_summary = result->package.summary;
    equal_section(before, before_summary.soft_package_references_offset, after,
                  after_summary.soft_package_references_offset, 8);
    if (indexed) {
        size_t table_size = 0;
        for (const libuasset::SoftObjectPath& path : old_paths)
            table_size += 20 + path.sub_path.bytes.size(); // Exact modern direct wire size.
        equal_section(before, before_summary.soft_object_paths_offset, after,
                      after_summary.soft_object_paths_offset, table_size);
    }
}
} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        exercise(true, swapped, GModern);
        exercise(false, swapped, GModern);
        exercise(false, swapped, GHistorical);
    }
    return GFailures != 0;
}
