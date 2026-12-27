// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::size_t kTableOffset = 8U;
constexpr std::uint32_t kNoDuplicate = UINT32_MAX;
constexpr std::uint32_t kNameHashGate = 504;
constexpr std::uint32_t kCasePreserveGate = 400;
constexpr std::uint16_t kHashA = 0x1234U;
constexpr std::uint16_t kHashB = 0x5678U;
constexpr std::uint16_t kHashC = 0x0001U;
constexpr std::uint16_t kHashD = 0xAAAAU;
constexpr std::uint16_t kHashE = 0xBBBBU;

struct NameSpec {
    const char* text;
    std::uint16_t non_case_hash;
    std::uint16_t case_hash;
};

/** Builds a package whose name table is parsed from synthetic wire bytes. */
PackageOwner make_package(std::uint32_t ue4_version, bool swapped,
                          const std::vector<NameSpec>& names) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    libuasset::BinaryWriter writer(swapped);
    for (std::size_t index = 0U; index < kTableOffset; ++index) {
        writer.write_u8(0U);
    }
    const bool has_hashes = ue4_version >= kNameHashGate;
    for (const NameSpec& name : names) {
        libuasset::FString text = libuasset::FString::from_ascii(name.text);
        CHECK(writer.write_fstring(text).has_value());
        if (has_hashes) {
            writer.write_u16(name.non_case_hash);
            writer.write_u16(name.case_hash);
        }
    }
    libuasset::PackageFileVersion versions;
    versions.ue4 = static_cast<std::int32_t>(ue4_version);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::BinaryReader reader(writer.bytes(), swapped);
    std::uint64_t end_offset = 0U;
    const libuasset::Status status = package->package.names.read(
        reader, static_cast<std::int32_t>(names.size()), static_cast<std::int32_t>(kTableOffset),
        versions, writer.bytes().size(), limits, diagnostics, end_offset);
    CHECK(status.has_value());
    CHECK(end_offset == writer.bytes().size());
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(ue4_version);
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    return package;
}

/** Verifies stored name text remains exactly accessible. */
void check_name_text(const uasset_package* package, std::uint32_t index, const char* expected) {
    uasset_string text{};
    CHECK(uasset_package_get_name(const_cast<uasset_package*>(package), index, &text, nullptr) ==
          UASSET_OK);
    CHECK(text.data != nullptr && std::strcmp(text.data, expected) == 0);
    uasset_string_release(&text);
}

/** Verifies case-insensitive comparison behavior before FileVersionUE4 400. */
void test_case_insensitive_names(std::uint32_t ue4_version, bool swapped) {
    CHECK(ue4_version < kCasePreserveGate);
    const std::vector<NameSpec> specs = {{"None", 0U, 0U}, {"Foo", 0U, 0U}, {"foo", 0U, 0U},
                                         {"FOO", 0U, 0U},  {"Bar", 0U, 0U}, {"", 0U, 0U}};
    PackageOwner package = make_package(ue4_version, swapped, specs);
    if (!package) {
        return;
    }
    uasset_name_table_diagnostics_info info{};
    CHECK(uasset_package_get_name_table_diagnostics(package.get(), &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.file_version_ue4 == static_cast<std::int32_t>(ue4_version));
    CHECK(info.comparison_mode == UASSET_NAME_TABLE_COMPARISON_CASE_INSENSITIVE);
    CHECK(info.entry_count == 6U && info.empty_entry_count == 1U && info.has_empty_entries == 1U);
    CHECK(info.duplicate_entry_count == 2U && info.duplicate_group_count == 1U &&
          info.has_duplicates == 1U);
    CHECK(info.hashes_serialized == 0U && info.hash_entry_count == 0U &&
          info.nonzero_hash_entry_count == 0U);

    uasset_name_table_entry_diagnostics_info entry{};
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 0U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.struct_size == sizeof(entry) && entry.index == 0U && entry.is_none == 1U &&
          entry.is_empty == 0U && entry.is_duplicate == 0U &&
          entry.duplicate_of_index == kNoDuplicate && entry.duplicate_group_size == 1U &&
          entry.has_hashes == 0U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 1U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.is_duplicate == 0U && entry.duplicate_of_index == kNoDuplicate &&
          entry.duplicate_group_size == 3U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 2U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.is_duplicate == 1U && entry.duplicate_of_index == 1U &&
          entry.duplicate_group_size == 3U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 3U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.is_duplicate == 1U && entry.duplicate_of_index == 1U &&
          entry.duplicate_group_size == 3U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 5U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.is_empty == 1U && entry.is_none == 0U && entry.is_duplicate == 0U &&
          entry.duplicate_group_size == 1U);
    check_name_text(package.get(), 1U, "Foo");
    check_name_text(package.get(), 2U, "foo");
    check_name_text(package.get(), 3U, "FOO");
}

/** Verifies exact case-sensitive comparison from FileVersionUE4 400. */
void test_case_sensitive_names(std::uint32_t ue4_version, bool swapped) {
    CHECK(ue4_version >= kCasePreserveGate && ue4_version < kNameHashGate);
    const std::vector<NameSpec> specs = {
        {"None", 0U, 0U}, {"Foo", 0U, 0U}, {"foo", 0U, 0U}, {"FOO", 0U, 0U}};
    PackageOwner package = make_package(ue4_version, swapped, specs);
    if (!package) {
        return;
    }
    uasset_name_table_diagnostics_info info{};
    CHECK(uasset_package_get_name_table_diagnostics(package.get(), &info, nullptr) == UASSET_OK);
    CHECK(info.comparison_mode == UASSET_NAME_TABLE_COMPARISON_CASE_SENSITIVE);
    CHECK(info.hashes_serialized == 0U && info.hash_entry_count == 0U);
    CHECK(info.entry_count == 4U && info.duplicate_entry_count == 0U &&
          info.duplicate_group_count == 0U && info.has_duplicates == 0U);
    uasset_name_table_entry_diagnostics_info entry{};
    for (std::uint32_t index = 0U; index < info.entry_count; ++index) {
        CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), index, &entry,
                                                              nullptr) == UASSET_OK);
        CHECK(entry.is_duplicate == 0U && entry.duplicate_of_index == kNoDuplicate &&
              entry.duplicate_group_size == 1U);
    }
    check_name_text(package.get(), 1U, "Foo");
    check_name_text(package.get(), 2U, "foo");
    check_name_text(package.get(), 3U, "FOO");
}

/** Verifies stored hash words and duplicate grouping from FileVersionUE4 504. */
void test_hash_entries(std::uint32_t ue4_version, bool swapped) {
    CHECK(ue4_version >= kNameHashGate);
    const std::vector<NameSpec> specs = {{"None", 0U, 0U},
                                         {"Foo", kHashA, kHashB},
                                         {"Foo", kHashA, kHashB},
                                         {"", kHashC, 0U},
                                         {"None", kHashD, kHashE}};
    PackageOwner package = make_package(ue4_version, swapped, specs);
    if (!package) {
        return;
    }
    uasset_name_table_diagnostics_info info{};
    CHECK(uasset_package_get_name_table_diagnostics(package.get(), &info, nullptr) == UASSET_OK);
    CHECK(info.comparison_mode == UASSET_NAME_TABLE_COMPARISON_CASE_SENSITIVE);
    CHECK(info.hashes_serialized == 1U && info.entry_count == 5U);
    CHECK(info.empty_entry_count == 1U && info.has_empty_entries == 1U);
    CHECK(info.duplicate_entry_count == 2U && info.duplicate_group_count == 2U &&
          info.has_duplicates == 1U);
    CHECK(info.hash_entry_count == 5U && info.nonzero_hash_entry_count == 4U);

    uasset_name_table_entry_diagnostics_info entry{};
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 0U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.has_hashes == 1U && entry.non_case_preserving_hash == 0U &&
          entry.case_preserving_hash == 0U && entry.is_none == 1U && entry.is_duplicate == 0U &&
          entry.duplicate_group_size == 2U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 1U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.non_case_preserving_hash == kHashA && entry.case_preserving_hash == kHashB &&
          entry.is_duplicate == 0U && entry.duplicate_of_index == kNoDuplicate &&
          entry.duplicate_group_size == 2U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 2U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.non_case_preserving_hash == kHashA && entry.case_preserving_hash == kHashB &&
          entry.is_duplicate == 1U && entry.duplicate_of_index == 1U &&
          entry.duplicate_group_size == 2U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 3U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.is_empty == 1U && entry.is_none == 0U && entry.non_case_preserving_hash == kHashC &&
          entry.case_preserving_hash == 0U);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 4U, &entry, nullptr) ==
          UASSET_OK);
    CHECK(entry.non_case_preserving_hash == kHashD && entry.case_preserving_hash == kHashE &&
          entry.is_none == 1U && entry.is_duplicate == 1U && entry.duplicate_of_index == 0U &&
          entry.duplicate_group_size == 2U);
    check_name_text(package.get(), 1U, "Foo");
    check_name_text(package.get(), 2U, "Foo");

    uasset_name_table_entry_diagnostics_info untouched{};
    untouched.struct_size = sizeof(untouched);
    untouched.index = 99U;
    uasset_name_table_entry_diagnostics_info unchanged = untouched;
    CHECK(uasset_package_get_name_table_entry_diagnostics(
              package.get(), 99U, &untouched, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&untouched, &unchanged, sizeof(untouched)) == 0);
    uasset_name_table_diagnostics_info output{};
    CHECK(uasset_package_get_name_table_diagnostics(nullptr, &output, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_name_table_diagnostics(package.get(), nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    const bool swapped_modes[2] = {false, true};
    for (std::size_t index = 0U; index < 2U; ++index) {
        test_case_insensitive_names(kCasePreserveGate - 1U, swapped_modes[index]);
        test_case_sensitive_names(kCasePreserveGate, swapped_modes[index]);
        test_hash_entries(kNameHashGate, swapped_modes[index]);
    }
    return GFailures == 0 ? 0 : 1;
}
