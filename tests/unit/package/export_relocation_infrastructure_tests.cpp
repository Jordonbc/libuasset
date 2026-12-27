// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t GFirst = 0U;
constexpr std::uint32_t GSecond = 1U;
constexpr std::uint32_t GThird = 2U;
constexpr std::size_t GFileWord = sizeof(std::uint32_t);
constexpr std::array<std::uint8_t, 4> GOpaqueSecond{0x11U, 0x22U, 0x33U, 0x44U};
constexpr std::array<std::uint8_t, 4> GSmallEndianTag{0xC1U, 0x83U, 0x2AU, 0x9EU};
constexpr std::array<std::uint8_t, 4> GSwappedTag{0x9EU, 0x2AU, 0x83U, 0xC1U};
constexpr std::uint8_t GSentinel = 0xB2U;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

/** Fixture export bytes and the independently computed script end offset. */
struct FixtureExport {
    recon_bytes recon;
    std::int64_t script_end = 0;
};

struct ExpectedExport {
    Bytes bytes;
    std::int64_t script_end = 0;
};

Bytes to_bytes(const recon_bytes& recon) {
    return Bytes(recon.data, recon.data + recon.size);
}

FixtureExport make_fixture_export(const char* text, bool swapped) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    const recon_bytes whole = re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    FixtureExport result;
    result.recon = whole;
    result.script_end = static_cast<std::int64_t>(whole.script_end);
    return result;
}

Bytes disk_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_sentinel(const char* path) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.put(static_cast<char>(GSentinel));
}

void write_file_bytes(const char* path, const Bytes& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    CHECK(static_cast<bool>(file));
}

CPackage open_memory_verify(const Bytes& bytes, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
}

CPackage open_file_verify(const char* path, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_file(path, &options, &error), uasset_package_release);
}

Bytes write_memory_ok(uasset_package* package, uasset_error& error) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CBuffer holder(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr);
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << "write failed: " << error.message << '\n';
        return {};
    }
    return Bytes(data, data + size);
}

/** Build a programmatic stock-version package with ordinary proved exports. */
CPackage make_package(std::size_t export_count, bool swapped, const char* first_text,
                      const char* second_text, const char* third_text) {
    CPackage package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    FixtureExport first = make_fixture_export(first_text, swapped);
    FixtureExport second = make_fixture_export(second_text, swapped);
    std::uint8_t* later = nullptr;
    std::size_t later_size = 0U;
    if (export_count >= 2U) {
        later = second.recon.data;
        later_size = second.recon.size;
    }
    CHECK(re_add_exports(package.get(), &first.recon, later, later_size) == UASSET_OK);
    if (export_count >= 2U) {
        CHECK(uasset_package_set_export_payload(package.get(), GSecond, second.recon.data,
                                                second.recon.size, 0, second.script_end,
                                                nullptr) == UASSET_OK);
    }
    if (export_count >= 3U) {
        FixtureExport third = make_fixture_export(third_text, swapped);
        std::uint32_t name_index = 0U;
        CHECK(uasset_package_add_name(package.get(), "ThirdExport", &name_index, nullptr) ==
              UASSET_OK);
        uasset_export_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_index = -2;
        info.object_name.index = static_cast<std::int32_t>(name_index);
        info.first_export_dependency = -1;
        info.script_serialization_start_offset = 0;
        info.script_serialization_end_offset = third.script_end;
        std::uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(package.get(), &info, third.recon.data, third.recon.size,
                                        &export_index, nullptr) == UASSET_OK);
        CHECK(export_index == GThird);
    }
    return package;
}

/** Build a package whose second export is opaque unproved bytes. */
CPackage make_opaque_package(bool swapped) {
    CPackage package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    FixtureExport first = make_fixture_export("opaque sibling base", swapped);
    CHECK(re_add_exports(package.get(), &first.recon, GOpaqueSecond.data(), GOpaqueSecond.size()) ==
          UASSET_OK);
    return package;
}

Bytes payload_copy(const uasset_package* package, std::uint32_t index) {
    std::span<const std::uint8_t> payload;
    CHECK(package->package.get_export_payload(index, payload));
    return Bytes(payload.begin(), payload.end());
}

void verify_reopened_payloads(const CPackage& reopened, const Bytes& bytes, bool swapped,
                              const std::vector<ExpectedExport>& expected) {
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    const libuasset::Package& package = reopened->package;
    CHECK(package.export_count() == expected.size());
    const std::uint64_t header_size = static_cast<std::uint64_t>(package.summary.total_header_size);
    std::uint64_t cursor = header_size;
    for (std::uint32_t index = 0U; index < expected.size() && index < package.export_count();
         ++index) {
        const libuasset::ExportEntry& entry = package.exports.entries()[index];
        const ExpectedExport& want = expected[index];
        CHECK(entry.serial_offset >= 0 &&
              static_cast<std::uint64_t>(entry.serial_offset) == cursor);
        CHECK(entry.serial_size == static_cast<std::int64_t>(want.bytes.size()));
        CHECK(entry.script_serialization_start_offset == 0);
        CHECK(entry.script_serialization_end_offset == want.script_end);
        CHECK(cursor <= bytes.size() && want.bytes.size() <= bytes.size() - cursor &&
              std::ranges::equal(std::span<const std::uint8_t>(bytes).subspan(
                                     static_cast<std::size_t>(cursor), want.bytes.size()),
                                 std::span<const std::uint8_t>(want.bytes)));
        const Bytes payload = payload_copy(reopened.get(), index);
        CHECK(payload == want.bytes);
        cursor += want.bytes.size();
    }
    CHECK(cursor + GFileWord == bytes.size());
    CHECK(package.summary.bulk_data_start_offset == static_cast<std::int64_t>(cursor));
    CHECK(package.end_tag_offset == cursor);
    const std::array<std::uint8_t, 4> tag = swapped ? GSwappedTag : GSmallEndianTag;
    CHECK(bytes.size() >= tag.size() &&
          std::ranges::equal(std::span<const std::uint8_t>(bytes).last(tag.size()),
                             std::span<const std::uint8_t>(tag)));
}

/** Verify a refused write leaves both outputs empty and the destination file intact. */
void expect_refusal(uasset_package* package, const char* path, const char* context,
                    const char* expected_category = nullptr) {
    uasset_error error;
    write_sentinel(path);
    const uasset_status file_status = uasset_package_write_file(package, path, nullptr, &error);
    if (file_status != UASSET_ERROR_PRESERVATION) {
        std::cerr << context << ": file write status " << file_status << '\n';
    }
    CHECK(file_status == UASSET_ERROR_PRESERVATION);
    if (expected_category != nullptr) {
        CHECK(std::string(error.category).find(expected_category) != std::string::npos ||
              std::string(error.message).find(expected_category) != std::string::npos);
    }
    const Bytes after_file = disk_bytes(path);
    CHECK(after_file.size() == 1U && after_file.front() == GSentinel);
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status memory_status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    const CBuffer holder(data, uasset_buffer_release);
    if (memory_status != UASSET_ERROR_PRESERVATION) {
        std::cerr << context << ": memory write status " << memory_status << '\n';
    }
    CHECK(memory_status == UASSET_ERROR_PRESERVATION);
    CHECK(data == nullptr && size == 0U);
    CHECK(error.message[0] != '\0');
}

void test_relocation_case(const Bytes& baseline_bytes, bool swapped, const char* path,
                          const std::vector<std::uint32_t>& indices,
                          const std::vector<const char*>& texts,
                          const std::vector<ExpectedExport>& expected, const char* context,
                          std::size_t baseline_header) {
    uasset_error error;
    CPackage loaded = open_memory_verify(baseline_bytes, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        std::cerr << context << ": reopen failed: " << error.message << '\n';
        return;
    }
    for (std::size_t i = 0U; i < indices.size(); ++i) {
        const FixtureExport replacement = make_fixture_export(texts[i], swapped);
        const uasset_status status = uasset_package_set_export_payload(
            loaded.get(), indices[i], replacement.recon.data, replacement.recon.size, 0,
            replacement.script_end, &error);
        CHECK(status == UASSET_OK);
    }
    const Bytes written = write_memory_ok(loaded.get(), error);
    CHECK(!written.empty());
    if (written.empty()) {
        std::cerr << context << ": write failed: " << error.message << '\n';
        return;
    }
    write_file_bytes(path, written);
    CPackage from_disk = open_file_verify(path, error);
    CHECK(from_disk != nullptr);
    verify_reopened_payloads(from_disk, written, swapped, expected);
    if (from_disk) {
        const std::size_t header_size =
            static_cast<std::size_t>(from_disk->package.summary.total_header_size);
        CHECK(header_size == baseline_header);
        // Header section bytes outside the summary and export table must be
        // preserved verbatim across a payload-only resize.
        const libuasset::SectionRange& summary_range = from_disk->package.summary_range;
        const libuasset::SectionRange& export_range = from_disk->package.export_range;
        const std::span<const std::uint8_t> before(baseline_bytes);
        const std::span<const std::uint8_t> after(written);
        if (header_size == baseline_header && summary_range.end <= export_range.offset &&
            export_range.end <= header_size) {
            const std::size_t middle_offset = static_cast<std::size_t>(summary_range.end);
            const std::size_t middle_size =
                static_cast<std::size_t>(export_range.offset - summary_range.end);
            CHECK(std::ranges::equal(before.subspan(middle_offset, middle_size),
                                     after.subspan(middle_offset, middle_size)));
            const std::size_t tail_offset = static_cast<std::size_t>(export_range.end);
            const std::size_t tail_size = header_size - tail_offset;
            CHECK(std::ranges::equal(before.subspan(tail_offset, tail_size),
                                     after.subspan(tail_offset, tail_size)));
        }
    }
    CPackage from_memory = open_memory_verify(written, error);
    verify_reopened_payloads(from_memory, written, swapped, expected);
}

void test_multi_export_relocation(bool swapped, const char* path) {
    uasset_error error;
    const char* first_text = "first export original payload";
    const char* second_text = "second export original payload";
    const char* third_text = "third export original payload";
    CPackage baseline = make_package(3U, swapped, first_text, second_text, third_text);
    const Bytes baseline_bytes = write_memory_ok(baseline.get(), error);
    CHECK(!baseline_bytes.empty());
    if (baseline_bytes.empty()) {
        return;
    }
    CPackage initial = open_memory_verify(baseline_bytes, error);
    CHECK(initial != nullptr);
    if (!initial) {
        return;
    }
    const std::size_t baseline_header =
        static_cast<std::size_t>(initial->package.summary.total_header_size);
    const ExpectedExport original_first{payload_copy(initial.get(), GFirst),
                                        make_fixture_export(first_text, swapped).script_end};
    const ExpectedExport original_second{payload_copy(initial.get(), GSecond),
                                         make_fixture_export(second_text, swapped).script_end};
    const ExpectedExport original_third{payload_copy(initial.get(), GThird),
                                        make_fixture_export(third_text, swapped).script_end};

    {
        FixtureExport new_first = make_fixture_export("first grew considerably more", swapped);
        FixtureExport new_second = make_fixture_export("second grew as well too", swapped);
        std::vector<ExpectedExport> expected;
        expected.push_back(ExpectedExport{to_bytes(new_first.recon), new_first.script_end});
        expected.push_back(ExpectedExport{to_bytes(new_second.recon), new_second.script_end});
        expected.push_back(original_third);
        std::vector<std::uint32_t> indices{GFirst, GSecond};
        std::vector<const char*> texts{"first grew considerably more", "second grew as well too"};
        test_relocation_case(baseline_bytes, swapped, path, indices, texts, expected,
                             "three-export growth", baseline_header);
    }
    {
        FixtureExport new_first = make_fixture_export("tiny", swapped);
        FixtureExport new_third =
            make_fixture_export("third export expanded after a shrink", swapped);
        std::vector<ExpectedExport> expected;
        expected.push_back(ExpectedExport{to_bytes(new_first.recon), new_first.script_end});
        expected.push_back(original_second);
        expected.push_back(ExpectedExport{to_bytes(new_third.recon), new_third.script_end});
        std::vector<std::uint32_t> indices{GFirst, GThird};
        std::vector<const char*> texts{"tiny", "third export expanded after a shrink"};
        test_relocation_case(baseline_bytes, swapped, path, indices, texts, expected,
                             "shrink first, grow third", baseline_header);
    }
    {
        FixtureExport new_third = make_fixture_export("short tail", swapped);
        std::vector<ExpectedExport> expected;
        expected.push_back(original_first);
        expected.push_back(original_second);
        expected.push_back(ExpectedExport{to_bytes(new_third.recon), new_third.script_end});
        std::vector<std::uint32_t> indices{GThird};
        std::vector<const char*> texts{"short tail"};
        test_relocation_case(baseline_bytes, swapped, path, indices, texts, expected,
                             "shrink final export", baseline_header);
    }
    {
        FixtureExport new_first = make_fixture_export("a", swapped);
        FixtureExport new_second = make_fixture_export("bb", swapped);
        std::vector<ExpectedExport> expected;
        expected.push_back(ExpectedExport{to_bytes(new_first.recon), new_first.script_end});
        expected.push_back(ExpectedExport{to_bytes(new_second.recon), new_second.script_end});
        expected.push_back(original_third);
        std::vector<std::uint32_t> indices{GFirst, GSecond};
        std::vector<const char*> texts{"a", "bb"};
        test_relocation_case(baseline_bytes, swapped, path, indices, texts, expected,
                             "double shrink", baseline_header);
    }
}

void test_multi_export_refusals(bool swapped, const char* path) {
    uasset_error error;
    CPackage baseline = make_package(3U, swapped, "one base", "two base", "three base");
    const Bytes baseline_bytes = write_memory_ok(baseline.get(), error);
    CHECK(!baseline_bytes.empty());
    if (!baseline_bytes.empty()) {
        CPackage loaded = open_memory_verify(baseline_bytes, error);
        CHECK(loaded != nullptr);
        if (loaded) {
            FixtureExport good = make_fixture_export("first size growth", swapped);
            const Bytes opaque{0x01U, 0x02U, 0x03U, 0x04U};
            CHECK(uasset_package_set_export_payload(loaded.get(), GFirst, good.recon.data,
                                                    good.recon.size, 0, good.script_end,
                                                    &error) == UASSET_OK);
            CHECK(uasset_package_set_export_payload(loaded.get(), GSecond, opaque.data(),
                                                    opaque.size(), 0, 4, &error) == UASSET_OK);
            expect_refusal(loaded.get(), path, "unproved replacement among resized exports",
                           "offset-independence");
        }
    }
    CPackage opaque = make_opaque_package(swapped);
    const Bytes opaque_bytes = write_memory_ok(opaque.get(), error);
    CHECK(!opaque_bytes.empty());
    if (!opaque_bytes.empty()) {
        CPackage loaded = open_memory_verify(opaque_bytes, error);
        CHECK(loaded != nullptr);
        if (loaded) {
            FixtureExport growth = make_fixture_export("growth moves opaque sibling", swapped);
            CHECK(uasset_package_set_export_payload(loaded.get(), GFirst, growth.recon.data,
                                                    growth.recon.size, 0, growth.script_end,
                                                    &error) == UASSET_OK);
            expect_refusal(loaded.get(), path, "relocation of unmodified opaque export",
                           "offset-independent");
        }
    }
    // Explicit caller opt-in still permits opaque relocation at documented risk.
    if (!opaque_bytes.empty()) {
        CPackage loaded = open_memory_verify(opaque_bytes, error);
        if (loaded) {
            FixtureExport growth = make_fixture_export("growth moves opaque sibling", swapped);
            CHECK(uasset_package_set_export_payload(loaded.get(), GFirst, growth.recon.data,
                                                    growth.recon.size, 0, growth.script_end,
                                                    &error) == UASSET_OK);
            uasset_write_options options;
            uasset_write_options_init(&options);
            options.verify_after_write = 0;
            options.allow_opaque_export_relocation = 1;
            std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            const uasset_status optin_status =
                uasset_package_write_memory(loaded.get(), &options, &data, &size, &error);
            if (optin_status != UASSET_OK) {
                std::cerr << "opt-in write failed: " << error.message << '\n';
            }
            CHECK(optin_status == UASSET_OK);
            const CBuffer holder(data, uasset_buffer_release);
            CHECK(data != nullptr && size > 0U);
            if (data != nullptr) {
                const Bytes bytes(data, data + size);
                CPackage reopened = open_memory_verify(bytes, error);
                CHECK(reopened != nullptr);
                if (reopened) {
                    const Bytes second = payload_copy(reopened.get(), GSecond);
                    CHECK(second == Bytes(GOpaqueSecond.begin(), GOpaqueSecond.end()));
                }
            }
        }
    }
}

void test_loaded_name_append(bool swapped, const char* path) {
    uasset_error error;
    const char* first_text = "name append first export";
    const char* second_text = "name append second export";
    CPackage baseline = make_package(2U, swapped, first_text, second_text, "");
    const Bytes baseline_bytes = write_memory_ok(baseline.get(), error);
    CHECK(!baseline_bytes.empty());
    if (baseline_bytes.empty()) {
        return;
    }
    CPackage loaded = open_memory_verify(baseline_bytes, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::size_t old_count = loaded->package.name_count();
    const std::size_t old_header =
        static_cast<std::size_t>(loaded->package.summary.total_header_size);
    std::vector<std::string> old_names;
    for (std::size_t index = 0U; index < old_count; ++index) {
        old_names.push_back(loaded->package.names.entries()[index].name.to_utf8());
    }
    const ExpectedExport first_original{payload_copy(loaded.get(), GFirst),
                                        make_fixture_export(first_text, swapped).script_end};
    const ExpectedExport second_original{payload_copy(loaded.get(), GSecond),
                                         make_fixture_export(second_text, swapped).script_end};

    std::uint32_t added = 0U;
    CHECK(uasset_package_add_name(loaded.get(), "AppendedHeaderName", &added, &error) == UASSET_OK);
    CHECK(added == old_count);
    std::uint32_t duplicate = 0xFFFFFFFFU;
    CHECK(uasset_package_add_name(loaded.get(), "None", &duplicate, &error) == UASSET_OK);
    CHECK(duplicate == 0U);
    CHECK(loaded->package.name_count() == old_count + 1U);
    std::uint32_t added_second = 0U;
    CHECK(uasset_package_add_name(loaded.get(), "SecondAppendedName", &added_second, &error) ==
          UASSET_OK);
    CHECK(added_second == old_count + 1U);
    CHECK(loaded->package.name_count() == old_count + 2U);

    const Bytes written = write_memory_ok(loaded.get(), error);
    CHECK(!written.empty());
    if (written.empty()) {
        std::cerr << "name append write failed: " << error.message << '\n';
        return;
    }
    write_file_bytes(path, written);
    CPackage reopened = open_file_verify(path, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(reopened->package.name_count() == old_count + 2U);
    for (std::size_t index = 0U; index < old_names.size(); ++index) {
        CHECK(reopened->package.names.entries()[index].name.to_utf8() == old_names[index]);
    }
    CHECK(reopened->package.names.entries()[old_count].name.to_utf8() == "AppendedHeaderName");
    CHECK(reopened->package.names.entries()[old_count + 1U].name.to_utf8() == "SecondAppendedName");
    CHECK(static_cast<std::size_t>(reopened->package.summary.total_header_size) > old_header);
    const std::vector<ExpectedExport> expected{first_original, second_original};
    verify_reopened_payloads(reopened, written, swapped, expected);
}

void test_name_append_opaque_refusal(bool swapped, const char* path) {
    uasset_error error;
    CPackage opaque = make_opaque_package(swapped);
    const Bytes baseline_bytes = write_memory_ok(opaque.get(), error);
    CHECK(!baseline_bytes.empty());
    if (baseline_bytes.empty()) {
        return;
    }
    CPackage loaded = open_memory_verify(baseline_bytes, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_name(loaded.get(), "OpaqueHeaderName", &added, &error) == UASSET_OK);
    expect_refusal(loaded.get(), path, "name append with opaque export", "offset-independence");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    const char* path = argv[1];
    test_multi_export_relocation(false, path);
    test_multi_export_relocation(true, path);
    test_multi_export_refusals(false, path);
    test_multi_export_refusals(true, path);
    test_loaded_name_append(false, path);
    test_loaded_name_append(true, path);
    test_name_append_opaque_refusal(false, path);
    test_name_append_opaque_refusal(true, path);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return GFailures == 0 ? 0 : 1;
}
