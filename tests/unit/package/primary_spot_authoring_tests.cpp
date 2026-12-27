// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/offset_table.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package_writer_spot_authoring.h"

namespace {

using PackageHandle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using BufferHandle = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::int32_t kCore = 1, kPackage = 2, kClass = 3, kObject = 4, kAsset = 5;
constexpr std::array<const char*, kAsset> kNames{"/Script/CoreUObject", "Package", "Class",
                                                 "Object", "Asset"};
constexpr std::array<std::uint8_t, 5> kPayload{0x81U, 0x02U, 0x03U, 0x04U, 0xb5U};
constexpr std::array<std::uint8_t, 3> kSecondPayload{0xa6U, 0x33U, 0x8fU};
constexpr std::array<std::uint8_t, 4> kDestination{0x7fU, 0x10U, 0x08U, 0x20U};
constexpr std::size_t kEntry = 16, kSlotCount = 16, kPrimaryBytes = kEntry * (kSlotCount + 1U);
constexpr std::size_t kPackedPosition = 4, kPackedShift = 8;
constexpr std::size_t kSizeHigh = 7U, kOffsetLow = 8U, kSizeLow = 12U;
constexpr std::uint64_t kAlignmentMask = 3U;
constexpr std::uint32_t kPackedOffsetMask = 0x7fffffU, kPackedMarker = 0x80000000U;
constexpr std::uint32_t kLegacyByte = 0xf7U;
constexpr std::uint64_t kHighest40 = (std::uint64_t{1} << 40U) - 1U;

struct Expected {
    std::string_view tag;
    std::string_view section;
};
constexpr std::array<Expected, 8> kRows{{
    {"nmap", "name table"},
    {"sobj", "soft object paths"},
    {"text", "gatherable text"},
    {"imap", "import table"},
    {"emap", "export table"},
    {"dmap", "depends map"},
    {"sref", "soft package references"},
    {"uexp", ""},
}};

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

/** Independently interprets the raw low word rather than using the writer's codec. */
std::uint32_t word(std::span<const std::uint8_t> bytes, bool swapped) {
    constexpr std::size_t width = sizeof(std::uint32_t);
    constexpr std::size_t bits = 8;
    std::uint32_t result = 0;
    for (std::size_t index = 0; index < width; ++index) {
        result |= static_cast<std::uint32_t>(bytes[swapped ? width - 1U - index : index])
                  << (index * bits);
    }
    return result;
}

/** Public authoring path, with the swapped/optional-section toggles confined to tests. */
PackageHandle create(bool swapped, bool all_optional = false) {
    PackageHandle package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    std::uint32_t index = 0;
    for (const char* name : kNames) {
        CHECK(uasset_package_add_name(package.get(), name, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info entry{};
    entry.class_package.index = kCore;
    entry.class_name.index = kPackage;
    entry.object_name.index = kCore;
    CHECK(uasset_package_add_import(package.get(), &entry, &index, nullptr) == UASSET_OK);
    entry.class_name.index = kClass;
    entry.outer_index = -1;
    entry.object_name.index = kObject;
    CHECK(uasset_package_add_import(package.get(), &entry, &index, nullptr) == UASSET_OK);
    uasset_export_info object{};
    object.class_index = -2;
    object.object_name.index = kAsset;
    object.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &object, kPayload.data(), kPayload.size(),
                                    &index, nullptr) == UASSET_OK);
    if (all_optional) {
        object.object_name.index = kObject;
        CHECK(uasset_package_add_export(package.get(), &object, kSecondPayload.data(),
                                        kSecondPayload.size(), &index, nullptr) == UASSET_OK);
        libuasset::SoftObjectPath path;
        path.package_name.index = kCore;
        path.asset_name.index = kAsset;
        package->package.soft_object_paths.entries.push_back(path);
        libuasset::GatherableTextData text;
        text.namespace_name = libuasset::FString::from_ascii("spot-test");
        text.source_string = libuasset::FString::from_ascii("synthetic text");
        package->package.gatherable_text.present = true;
        package->package.gatherable_text.entries.push_back(text);
        package->package.soft_package_references.references.push_back({kCore, 0});
    }
    return package;
}

/** Writer self-verification and a separately reopened SavedHash check remain enabled. */
Bytes save(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    BufferHandle guard(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr && size > kPackedPosition + sizeof(std::uint32_t));
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << error.message << '\n';
        return {};
    }
    return {data, data + size};
}

PackageHandle reopen(const Bytes& bytes) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_error error{};
    PackageHandle p(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
    CHECK(p != nullptr);
    if (!p) {
        std::cerr << error.message << '\n';
    }
    return p;
}

uasset_section_info section(uasset_package* package, std::string_view requested) {
    for (std::uint32_t index = 0; index < uasset_package_section_count(package); ++index) {
        uasset_string label{};
        uasset_section_info info{};
        const uasset_status status =
            uasset_package_get_section(package, index, &label, &info, nullptr);
        const bool match = status == UASSET_OK && label.data != nullptr &&
                           std::string_view(label.data, label.length) == requested;
        uasset_string_release(&label);
        if (match) {
            return info;
        }
    }
    CHECK(false);
    return {};
}

/** Verify the raw packed location and every wire row against independent section ranges. */
void compare(bool swapped, bool all_optional) {
    PackageHandle package = create(swapped, all_optional);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const Bytes without = save(package.get());
    PackageHandle without_spot = reopen(without);
    if (!without_spot) {
        return;
    }
    CHECK(uasset_package_offset_table_row_count(without_spot.get()) == 0);
    CHECK(uasset_package_set_primary_offset_table(without_spot.get(), 1, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(save(without_spot.get()) == without);
    CHECK(uasset_package_set_primary_offset_table(package.get(), 2, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(save(package.get()) == without);
    CHECK(uasset_package_set_primary_offset_table(package.get(), 1, nullptr) == UASSET_OK);
    const Bytes wire = save(package.get());
    if (wire.empty()) {
        return;
    }
    CHECK(wire != without);
    CHECK(save(package.get()) == wire);
    PackageHandle loaded = reopen(wire);
    if (!loaded) {
        return;
    }
    const std::span<const std::uint8_t> raw = std::span(wire);
    const uasset_section_info summary = section(loaded.get(), "summary");
    const uasset_section_info table = section(loaded.get(), "offset table");
    const std::uint64_t aligned = (summary.end_offset + kAlignmentMask) & ~kAlignmentMask;
    const std::uint32_t packed = word(raw.subspan(kPackedPosition), swapped);
    CHECK(table.present != 0U &&
          packed == (kPackedMarker | (aligned << kPackedShift) | kLegacyByte));
    CHECK((packed >> kPackedShift & kPackedOffsetMask) == aligned);
    CHECK(table.offset == aligned && table.size == kPrimaryBytes);
    if (table.offset > raw.size() || kPrimaryBytes > raw.size() - table.offset) {
        CHECK(false);
        return;
    }
    CHECK(std::ranges::all_of(raw.subspan(summary.end_offset, aligned - summary.end_offset),
                              [](std::uint8_t byte) { return byte == 0; }));
    const std::span<const std::uint8_t> spot = raw.subspan(table.offset, kPrimaryBytes);
    constexpr std::array<std::uint8_t, 12> header{'S', 'P', 'O', 'T', 1, kEntry, 0, 0, 0, 0, 0, 0};
    CHECK(std::ranges::equal(spot.first(header.size()), header));
    CHECK(word(spot.subspan(header.size()), swapped) == kPrimaryBytes);
    uasset_package_details summary_details{};
    CHECK(uasset_package_get_details(loaded.get(), &summary_details, nullptr) == UASSET_OK);
    CHECK(summary_details.packed_offset_table_offset == aligned);
    std::uint32_t actual = 0;
    for (const Expected& expected : kRows) {
        std::uint64_t offset = 0, size = 0;
        if (expected.section.empty()) {
            uasset_export_info object{};
            CHECK(uasset_package_get_export(loaded.get(), 0, &object, nullptr) == UASSET_OK);
            offset = static_cast<std::uint64_t>(object.serial_offset);
            size = static_cast<std::uint64_t>(object.serial_size);
            CHECK(size == kPayload.size());
            CHECK(offset <= raw.size() && size <= raw.size() - offset &&
                  std::ranges::equal(raw.subspan(offset, size), kPayload));
            if (all_optional) {
                uasset_export_info second{};
                CHECK(uasset_package_get_export(loaded.get(), 1, &second, nullptr) == UASSET_OK);
                CHECK(second.serial_offset == static_cast<std::int64_t>(offset + size));
                CHECK(second.serial_size == static_cast<std::int64_t>(kSecondPayload.size()));
                if (offset + size <= raw.size() &&
                    kSecondPayload.size() <= raw.size() - (offset + size)) {
                    CHECK(std::ranges::equal(raw.subspan(offset + size, kSecondPayload.size()),
                                             kSecondPayload));
                } else {
                    CHECK(false);
                }
                size += kSecondPayload.size();
            }
        } else {
            const uasset_section_info span = section(loaded.get(), expected.section);
            if (span.present == 0U || span.size == 0U) {
                CHECK(!all_optional);
                continue;
            }
            offset = span.offset;
            size = span.size;
        }
        const std::span<const std::uint8_t> row =
            spot.subspan((static_cast<std::size_t>(actual) + 1U) * kEntry, kEntry);
        CHECK(std::ranges::equal(row.first(expected.tag.size()), expected.tag));
        constexpr std::size_t kReservedAndHigh = 4U;
        CHECK(std::ranges::all_of(row.subspan(expected.tag.size(), kReservedAndHigh),
                                  [](std::uint8_t byte) { return byte == 0; }));
        CHECK(word(row.subspan(kOffsetLow), swapped) == offset &&
              word(row.subspan(kSizeLow), swapped) == size);
        uasset_offset_table_row_info info{};
        CHECK(uasset_package_get_offset_table_row(loaded.get(), actual, &info, nullptr) ==
              UASSET_OK);
        CHECK(std::ranges::equal(info.fourcc, expected.tag) && info.reserved_field == 0 &&
              info.offset == offset && info.size == size);
        ++actual;
    }
    CHECK(uasset_package_offset_table_row_count(loaded.get()) == actual);
    CHECK(uasset_package_offset_table_nested_offset_count(loaded.get()) == 1);
    CHECK(std::ranges::all_of(spot.subspan((static_cast<std::size_t>(actual) + 1U) * kEntry),
                              [](std::uint8_t byte) { return byte == 0; }));
    CHECK(uasset_package_set_primary_offset_table(loaded.get(), 1, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_primary_offset_table(loaded.get(), 0, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(save(loaded.get()) == wire);
    CHECK(uasset_package_set_primary_offset_table(package.get(), 0, nullptr) == UASSET_OK);
    CHECK(save(package.get()) == without);
}

Bytes read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

/** Public enablement fails early; the writer also rejects invalid state without output. */
void check_refusals(const char* path) {
    CHECK(uasset_package_set_primary_offset_table(nullptr, 1, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    PackageHandle fresh = create(false);
    CHECK(fresh != nullptr);
    if (!fresh) {
        return;
    }
    libuasset::PackageSummary& summary = fresh->package.summary;
    summary.versions.ue5 = libuasset::kCurrentUE5Version - 1;
    CHECK(uasset_package_set_primary_offset_table(fresh.get(), 1, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    summary.versions.ue5 = libuasset::kCurrentUE5Version;
    summary.package_flags = libuasset::package_flags::kCooked;
    CHECK(uasset_package_set_primary_offset_table(fresh.get(), 1, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    summary.package_flags = libuasset::package_flags::kUnversionedProperties;
    CHECK(uasset_package_set_primary_offset_table(fresh.get(), 1, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
    summary.package_flags = 0;
    CHECK(uasset_package_set_primary_offset_table(fresh.get(), 1, nullptr) == UASSET_OK);
    summary.versions.ue5 = libuasset::kCurrentUE5Version - 1;
    uasset_write_options options{};
    uasset_write_options_init(&options);
    options.verify_after_write = 0;
    uasset_error error{};
    std::uint8_t sentinel = 1;
    std::uint8_t* untouched = &sentinel;
    std::size_t size = kDestination.size();
    CHECK(uasset_package_write_memory(fresh.get(), &options, &untouched, &size, &error) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(untouched == &sentinel && size == kDestination.size());
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(kDestination.data()), kDestination.size());
    }
    CHECK(uasset_package_write_file(fresh.get(), path, &options, &error) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(std::ranges::equal(read(path), kDestination));
}

/** Exercise packed boundary and 40-bit split without materializing giant test buffers. */
void check_widths() {
    PackageHandle fresh = create(false);
    CHECK(fresh != nullptr);
    if (!fresh) {
        return;
    }
    CHECK(uasset_package_set_primary_offset_table(fresh.get(), 1, nullptr) == UASSET_OK);
    constexpr std::uint64_t last_aligned = 0x7ffffcU;
    libuasset::PackageSummary summary = fresh->package.summary;
    const libuasset::ValueResult<std::uint64_t> upper =
        libuasset::plan_primary_spot(fresh->package, summary, last_aligned);
    CHECK(upper && *upper == last_aligned + kPrimaryBytes);
    CHECK(summary.legacy_unpacked.offset_table_offset == last_aligned);
    summary = fresh->package.summary;
    CHECK(!libuasset::plan_primary_spot(fresh->package, summary, last_aligned + 1U));
    CHECK(summary.legacy_unpacked.offset_table_offset == 0);

    constexpr std::size_t table_at = 16U;
    constexpr std::size_t header_size = kPrimaryBytes + table_at;
    const libuasset::ValueResult<std::uint64_t> prefix =
        libuasset::plan_primary_spot(fresh->package, summary, table_at - 1U);
    CHECK(prefix && *prefix == header_size);
    libuasset::HeaderOffsets offsets;
    offsets.total_header_size = header_size;
    const libuasset::HeaderBlobs blobs;
    std::array<std::uint8_t, header_size> binary{};
    CHECK(libuasset::emit_primary_spot(summary, offsets, blobs, header_size + kHighest40, false,
                                       binary));
    const std::uint8_t size_high = binary[table_at + kEntry + kSizeHigh];
    CHECK(size_high == 0xffU &&
          word(std::span(binary).subspan(table_at + kEntry + kSizeLow), false) == 0xffffffffU);
    const std::array<std::uint8_t, header_size> before = binary;
    CHECK(!libuasset::emit_primary_spot(summary, offsets, blobs, header_size + kHighest40 + 1U,
                                        false, binary));
    CHECK(binary == before);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    compare(false, false);
    compare(false, true);
    compare(true, false);
    compare(true, true);
    check_refusals(argv[1]);
    check_widths();
    std::error_code error;
    std::filesystem::remove(argv[1], error);
    return GFailures != 0;
}
