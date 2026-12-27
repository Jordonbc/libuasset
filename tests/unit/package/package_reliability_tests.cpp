// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_validation.h"
#include "support/package/golden_packages.h"
#include "support/schema/class_import_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kLargePayloadSize = 3U * 1024U * 1024U;
constexpr std::uint32_t kLargeNameCount = 256U;
constexpr std::uint32_t kObjectClassImportNameCount = 4U;

void test_multi_megabyte_package_round_trip() {
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<std::string> names;
    names.reserve(kLargeNameCount);
    for (std::uint32_t index = 0U; index < kLargeNameCount; ++index) {
        std::string name = "LargeName_" + std::to_string(index);
        names.push_back(name);
        std::uint32_t name_index = 0U;
        CHECK(uasset_package_add_name(package, names.back().c_str(), &name_index, &error) ==
              UASSET_OK);
        CHECK(name_index == index + 1U);
    }
    std::vector<std::uint8_t> payload(kLargePayloadSize);
    for (std::size_t index = 0U; index < payload.size(); ++index) {
        payload[index] = static_cast<std::uint8_t>((index * 31U + 7U) & 0xFFU);
    }
    std::int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(package, &class_index, &error) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = class_index;
    entry.object_name.index = 5; // "Object" is not required by writer.
    entry.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &entry, payload.data(), payload.size(), &export_index,
                                    &error) == UASSET_OK);
    CHECK(export_index == 0U);

    uasset_write_options write_options{};
    uasset_write_options_init(&write_options);
    std::uint8_t* first_bytes = nullptr;
    std::size_t first_size = 0U;
    CHECK(uasset_package_write_memory(package, &write_options, &first_bytes, &first_size, &error) ==
          UASSET_OK);
    CHECK(first_bytes != nullptr && first_size > kLargePayloadSize);
    uasset_package_release(package);
    if (first_bytes == nullptr) {
        return;
    }

    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    uasset_package* reopened =
        uasset_package_open_memory(first_bytes, first_size, &open_options, &error);
    CHECK(reopened != nullptr);
    if (reopened != nullptr) {
        uasset_package_info info{};
        CHECK(uasset_package_get_info(reopened, &info, &error) == UASSET_OK);
        CHECK(info.export_count == 1U);
        CHECK(info.name_count == kLargeNameCount + 1U + kObjectClassImportNameCount);
        CHECK(info.saved_hash_verified == 1U);
        uasset_export_info export_info{};
        CHECK(uasset_package_get_export(reopened, 0U, &export_info, &error) == UASSET_OK);
        CHECK(export_info.serial_size == static_cast<std::int64_t>(kLargePayloadSize));
        CHECK(export_info.serial_offset >= static_cast<std::int64_t>(info.total_header_size));
        const std::uint8_t* borrowed = nullptr;
        std::size_t borrowed_size = 0U;
        CHECK(uasset_package_get_export_payload(reopened, 0U, &borrowed, &borrowed_size, &error) ==
              UASSET_OK);
        CHECK(borrowed != nullptr && borrowed_size == payload.size());
        if (borrowed != nullptr && borrowed_size == payload.size()) {
            CHECK(std::memcmp(borrowed, payload.data(), payload.size()) == 0);
        }
        const std::uint8_t* original = nullptr;
        std::size_t original_size = 0U;
        CHECK(uasset_package_get_original_bytes(reopened, &original, &original_size, &error) ==
              UASSET_OK);
        CHECK(original != nullptr && original_size == first_size);
        if (original != nullptr && original_size == first_size) {
            CHECK(std::memcmp(original, first_bytes, first_size) == 0);
        }

        // Deterministic serialization: rewriting the reopened package reproduces
        // the exact same bytes on this platform.
        std::uint8_t* second_bytes = nullptr;
        std::size_t second_size = 0U;
        CHECK(uasset_package_write_memory(reopened, &write_options, &second_bytes, &second_size,
                                          &error) == UASSET_OK);
        CHECK(second_bytes != nullptr && second_size == first_size);
        if (second_bytes != nullptr && second_size == first_size) {
            CHECK(std::memcmp(first_bytes, second_bytes, first_size) == 0);
        }
        uasset_buffer_release(second_bytes);
        uasset_package_release(reopened);
    }
    uasset_buffer_release(first_bytes);
}

void test_64_bit_export_ranges_and_field_round_trip() {
    // 4 GiB+ serial offset/size validation without allocating multi-GB memory.
    constexpr std::uint64_t kFourGiB = 0x100000000ULL;
    libuasset::Package package;
    package.summary.total_header_size = 64;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    package.summary.versions.licensee = 0;
    package.end_tag_offset = kFourGiB + 16U;
    libuasset::ExportEntry export_entry;
    export_entry.class_index = 0;
    export_entry.serial_offset = static_cast<std::int64_t>(kFourGiB);
    export_entry.serial_size = 16;
    export_entry.first_export_dependency = -1;
    package.exports.entries().push_back(export_entry);
    const std::uint64_t file_size = kFourGiB + 20U;
    CHECK(libuasset::validate_export_ranges(package, file_size).has_value());

    // Overflowing 64-bit offset+size must fail closed.
    libuasset::Package overflow = package;
    overflow.exports.entries()[0].serial_offset = std::numeric_limits<std::int64_t>::max() - 4;
    overflow.exports.entries()[0].serial_size = 16;
    overflow.end_tag_offset =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() - 4);
    CHECK(!libuasset::validate_export_ranges(overflow, file_size).has_value());

    libuasset::Package huge_size = package;
    huge_size.exports.entries()[0].serial_size = std::numeric_limits<std::int64_t>::max();
    CHECK(!libuasset::validate_export_ranges(huge_size, file_size).has_value());

    libuasset::Package negative = package;
    negative.exports.entries()[0].serial_offset = -1;
    CHECK(!libuasset::validate_export_ranges(negative, file_size).has_value());

    // 64-bit export fields round-trip through the binary table codec.
    libuasset::NameTable names;
    libuasset::NameEntry name_entry;
    name_entry.name = libuasset::FString::from_ascii("Asset");
    names.entries().push_back(std::move(name_entry));
    libuasset::ExportTable table;
    libuasset::ExportEntry wide;
    wide.class_index = 0;
    wide.object_name = libuasset::NameRef{0, 0};
    wide.serial_offset = 0x100000020LL;
    wide.serial_size = 0x100000000LL;
    wide.first_export_dependency = -1;
    wide.has_script_offsets = true;
    table.entries().push_back(wide);
    libuasset::BinaryWriter writer;
    for (int index = 0; index < 8; ++index) {
        writer.write_u8(0U);
    }
    CHECK(table.write(writer, package.summary.versions).has_value());
    libuasset::BinaryReader reader(writer.bytes());
    libuasset::ExportTable parsed;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    std::uint64_t end_offset = 0U;
    CHECK(parsed
              .read(reader, 1, 8, package.summary.versions, names, writer.bytes().size(), limits,
                    diagnostics, end_offset)
              .has_value());
    if (parsed.size() == 1U) {
        CHECK(parsed.entries()[0].serial_offset == 0x100000020LL);
        CHECK(parsed.entries()[0].serial_size == 0x100000000LL);
    }
}

void test_borrowed_views_and_mutation_isolation() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> owned(bytes);
    const std::uint8_t* allocation = owned.data();
    const libuasset::ValueResult<libuasset::Package> retained =
        libuasset::load_package_from_storage(libuasset::ByteStorage(std::move(owned)), {});
    CHECK(retained && retained->original_bytes.data() == allocation);
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    CHECK(uasset_package_get_original_bytes(package, &original, &original_size, &error) ==
          UASSET_OK);
    CHECK(original != nullptr && original_size == bytes.size());
    CHECK(original != bytes.data());
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload, &payload_size, &error) ==
          UASSET_OK);
    CHECK(payload != nullptr && payload_size > 0U);
    if (original != nullptr && payload != nullptr) {
        CHECK(payload >= original && payload < original + original_size);
        // Repeated borrowed calls return the same address.
        const std::uint8_t* payload_again = nullptr;
        std::size_t payload_again_size = 0U;
        CHECK(uasset_package_get_export_payload(package, 0U, &payload_again, &payload_again_size,
                                                &error) == UASSET_OK);
        CHECK(payload_again == payload && payload_again_size == payload_size);
    }
    const std::uint8_t replacement[] = {0xAA, 0xBB, 0xCC, 0xDD};
    CHECK(uasset_package_set_export_payload(package, 0U, replacement, sizeof(replacement), 0, 0,
                                            &error) == UASSET_OK);
    const std::uint8_t* original_after = nullptr;
    std::size_t original_after_size = 0U;
    CHECK(uasset_package_get_original_bytes(package, &original_after, &original_after_size,
                                            &error) == UASSET_OK);
    CHECK(original_after == original && original_after_size == original_size);
    const std::uint8_t* replaced = nullptr;
    std::size_t replaced_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &replaced, &replaced_size, &error) ==
          UASSET_OK);
    CHECK(replaced != nullptr && replaced_size == sizeof(replacement));
    if (replaced != nullptr && replaced_size == sizeof(replacement)) {
        CHECK(std::memcmp(replaced, replacement, sizeof(replacement)) == 0);
    }
    uasset_package_release(package);
}

} // namespace

int main() {
    test_multi_megabyte_package_round_trip();
    test_64_bit_export_ranges_and_field_round_trip();
    test_borrowed_views_and_mutation_isolation();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_reliability\n");
        return 0;
    }
    std::fprintf(stderr, "%d package reliability check(s) failed\n", GFailures);
    return 1;
}
