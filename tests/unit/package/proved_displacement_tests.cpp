// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/offset_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/object_properties.h>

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
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using Handle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Edit = std::unique_ptr<uasset_tagged_value_edit, decltype(&uasset_tagged_value_edit_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t GFirst = 0, GSecond = 1, GTarget = 0, GExportCount = 2;
constexpr std::size_t GSizeField = 28, GOffsetField = 36;
constexpr std::size_t GFileWord = sizeof(std::uint32_t), GWideFileWord = sizeof(std::uint64_t);
constexpr std::array<std::uint8_t, 5> GOpaqueBytes{0x97U, 0x41U, 0x11U, 0x22U, 0x50U};
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

/** Observe raw destination bytes, not an interpreted reserialize. */
Bytes disk_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/** Independent integer decoder for the stock UE5.9 export table wire fields. */
std::uint64_t wire_u64(std::span<const std::uint8_t> wire, bool swapped) {
    std::uint64_t result = 0;
    for (std::size_t i = 0; i < GWideFileWord; ++i) {
        const std::size_t unit = swapped ? GWideFileWord - 1U - i : i;
        result |= static_cast<std::uint64_t>(wire[unit]) << (i * 8U);
    }
    return result;
}

/** Discover the table location through public metadata, decode its contents independently. */
uasset_section_info section(uasset_package* p, std::string_view name) {
    for (std::uint32_t index = 0; index < uasset_package_section_count(p); ++index) {
        uasset_string text{};
        uasset_section_info span{};
        const uasset_status status = uasset_package_get_section(p, index, &text, &span, nullptr);
        const bool matched = status == UASSET_OK && text.data != nullptr &&
                             name == std::string_view(text.data, text.length);
        uasset_string_release(&text);
        if (matched) {
            return span;
        }
    }
    CHECK(false);
    return {};
}

/** Hash-checked workflow via a real written file. */
Handle open(const char* path) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_error error{};
    Handle package(uasset_package_open_file(path, &options, &error), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        std::cerr << error.message << '\n';
    }
    return package;
}

enum class Shape { canonical, opaque, native_tail, spot, zero_gap, optional_text, bulk, older };

/** Build ordinary two-export layouts; the proof must distinguish optional/opaque cases. */
Handle fixture(const recon_bytes& first, const recon_bytes& second, bool swapped, Shape shape) {
    Handle package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    if (shape == Shape::older) {
        // UE 5.9's preceding supported object version still parses the tagged fixture,
        // but it does not have the layout qualified for this movement proof.
        package->package.summary.versions.ue5 = libuasset::ue5_version::kImportTypeHierarchies - 1;
    }
    const bool opaque = shape == Shape::opaque;
    const std::uint8_t* later = opaque ? GOpaqueBytes.data() : second.data;
    const std::size_t later_size = opaque ? GOpaqueBytes.size() : second.size;
    CHECK(re_add_exports(package.get(), &first, later, later_size) == UASSET_OK);
    if (!opaque) {
        CHECK(uasset_package_set_export_payload(package.get(), GSecond, second.data, second.size, 0,
                                                static_cast<std::int64_t>(second.script_end),
                                                nullptr) == UASSET_OK);
    }
    if (shape == Shape::spot) {
        CHECK(uasset_package_set_primary_offset_table(package.get(), 1, nullptr) == UASSET_OK);
    }
    if (shape == Shape::optional_text) {
        libuasset::GatherableTextData item;
        item.namespace_name = libuasset::FString::from_ascii("unused");
        item.source_string = libuasset::FString::from_ascii("extra header field");
        package->package.gatherable_text.present = true;
        package->package.gatherable_text.entries.push_back(item);
    }
    return package;
}

/** Compare independent stock wire fields and exact body slices after hash-enabled reopen. */
void check_written(uasset_package* p, const Bytes& bytes, const recon_bytes& first,
                   const recon_bytes& second, bool swapped) {
    const uasset_section_info table = section(p, "export table");
    uasset_package_info info{};
    CHECK(uasset_package_get_info(p, &info, nullptr) == UASSET_OK);
    const std::size_t row = static_cast<std::size_t>(table.size) / GExportCount;
    CHECK(table.present && table.size % GExportCount == 0 &&
          row >= GOffsetField + 3U * GWideFileWord);
    CHECK(table.offset <= bytes.size() && table.size <= bytes.size() - table.offset);
    if (!table.present || row < GOffsetField + 3U * GWideFileWord || table.offset > bytes.size() ||
        table.size > bytes.size() - table.offset) {
        return;
    }
    const std::span<const std::uint8_t> raw(bytes);
    const std::array<const recon_bytes*, GExportCount> expected{&first, &second};
    std::uint64_t cursor = static_cast<std::uint64_t>(info.total_header_size);
    for (std::size_t index = 0; index < GExportCount; ++index) {
        const std::span<const std::uint8_t> entry = raw.subspan(table.offset + index * row, row);
        const recon_bytes& want = *expected[index];
        CHECK(wire_u64(entry.subspan(GSizeField), swapped) == want.size &&
              wire_u64(entry.subspan(GOffsetField), swapped) == cursor &&
              wire_u64(entry.subspan(row - 2U * GWideFileWord), swapped) == 0U &&
              wire_u64(entry.subspan(row - GWideFileWord), swapped) == want.script_end);
        CHECK(cursor <= bytes.size() && want.size <= bytes.size() - cursor &&
              std::ranges::equal(raw.subspan(cursor, want.size), std::span(want.data, want.size)));
        cursor += want.size;
    }
    CHECK(cursor + GFileWord == raw.size());
    CHECK(info.bulk_data_start_offset == static_cast<std::int64_t>(cursor));
}

/** Grow one original payload and independently observe the byte-identical later payload move. */
void growth(const char* path, bool swapped) {
    const recon_bytes original = re_nested_value("first", swapped);
    const recon_bytes larger = re_nested_value("significantly larger first export", swapped);
    const recon_bytes other = re_nested_value("preserve every later byte", swapped);
    const recon_bytes first = re_export(&original, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes second = re_export(&other, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes expected = re_export(&larger, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const Handle authored = fixture(first, second, swapped, Shape::canonical);
    if (!authored) {
        return;
    }
    CHECK(uasset_package_write_file(authored.get(), path, nullptr, nullptr) == UASSET_OK);
    Handle package = open(path);
    if (!package) {
        return;
    }
    const Bytes before = disk_bytes(path);
    check_written(package.get(), before, first, second, swapped);
    uasset_tagged_value_edit* raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(package.get(), GFirst, GTarget, &raw, nullptr) ==
          UASSET_OK);
    const Edit edit(raw, uasset_tagged_value_edit_release);
    uasset_error error{};
    const uasset_status changed = uasset_package_apply_tagged_value_edit(
        package.get(), edit.get(), larger.data, larger.size, &error);
    CHECK(changed == UASSET_OK);
    if (changed != UASSET_OK) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(uasset_package_write_file(package.get(), path, nullptr, &error) == UASSET_OK);
    package = open(path);
    if (package) {
        const Bytes after = disk_bytes(path);
        check_written(package.get(), after, expected, second, swapped);
        CHECK(after.size() == before.size() + expected.size - first.size);
        CHECK(std::ranges::equal(std::span(before).last(GFileWord),
                                 std::span(after).last(GFileWord)));
        const uasset_section_info sum = section(package.get(), "summary");
        const uasset_section_info table = section(package.get(), "export table");
        uasset_package_info info{};
        CHECK(uasset_package_get_info(package.get(), &info, nullptr) == UASSET_OK);
        const std::size_t head = static_cast<std::size_t>(info.total_header_size);
        if (head <= before.size() && head <= after.size() && sum.end_offset <= table.offset &&
            table.end_offset <= head) {
            const std::span<const std::uint8_t> old(before), written(after);
            CHECK(
                std::ranges::equal(old.subspan(sum.end_offset, table.offset - sum.end_offset),
                                   written.subspan(sum.end_offset, table.offset - sum.end_offset)));
            CHECK(std::ranges::equal(old.subspan(table.end_offset, head - table.end_offset),
                                     written.subspan(table.end_offset, head - table.end_offset)));
        } else {
            CHECK(false);
        }
    }
}

/** A known zero gap is still not an owned relocation region for this scope. */
void create_zero_gap(uasset_package* package, bool swapped) {
    const recon_bytes small_value = re_nested_value("x", swapped);
    const recon_bytes small = re_export(&small_value, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(uasset_package_set_export_payload(package, GFirst, small.data, small.size, 0,
                                            static_cast<std::int64_t>(small.script_end),
                                            nullptr) == UASSET_OK);
}

/** Unsupported shapes retain both the live representation and raw destination bytes. */
void refuse(const char* path, Shape shape) {
    const recon_bytes a = re_nested_value("initial first export", 0);
    const recon_bytes b = re_nested_value("later export", 0);
    const recon_bytes first = re_export(&a, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes second =
        re_export(&b, 0, 0, RE_INT, RE_FLAG_STANDARD, shape == Shape::native_tail);
    const recon_bytes bigger =
        re_nested_value("much larger old export must now move sibling bytes", 0);
    const Handle authored = fixture(first, second, false, shape);
    if (!authored) {
        return;
    }
    CHECK(uasset_package_write_file(authored.get(), path, nullptr, nullptr) == UASSET_OK);
    Handle package = open(path);
    if (!package) {
        return;
    }
    if (shape == Shape::zero_gap) {
        create_zero_gap(package.get(), false);
        CHECK(uasset_package_write_file(package.get(), path, nullptr, nullptr) == UASSET_OK);
        package = open(path);
        if (!package) {
            return;
        }
    }
    if (shape == Shape::bulk) {
        Bytes with_tail = disk_bytes(path);
        if (with_tail.size() < GFileWord) {
            CHECK(false);
            return;
        }
        with_tail.insert(with_tail.end() - static_cast<std::ptrdiff_t>(GFileWord), 0x67U);
        package.reset(
            uasset_package_open_memory(with_tail.data(), with_tail.size(), nullptr, nullptr));
        CHECK(package != nullptr);
        if (!package) {
            return;
        }
        CHECK(uasset_package_write_file(package.get(), path, nullptr, nullptr) == UASSET_OK);
        package = open(path);
        if (!package) {
            return;
        }
    }
    const Bytes baseline = disk_bytes(path);
    uasset_tagged_value_edit* raw = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(package.get(), GFirst, GTarget, &raw, nullptr) ==
          UASSET_OK);
    const Edit edit(raw, uasset_tagged_value_edit_release);
    CHECK(edit != nullptr);
    CHECK(uasset_package_apply_tagged_value_edit(package.get(), edit.get(), bigger.data,
                                                 bigger.size,
                                                 nullptr) == UASSET_ERROR_PRESERVATION);
    CHECK(disk_bytes(path) == baseline);
    std::uint8_t* bytes = nullptr;
    std::size_t length = 0;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &bytes, &length, nullptr) ==
          UASSET_OK);
    CHECK(bytes != nullptr && length == baseline.size() &&
          std::ranges::equal(std::span(bytes, length), baseline));
    uasset_buffer_release(bytes);

    // The raw ABI intentionally stages a complete replacement without automatic
    // writer preflight. A failing write still must not touch the existing file.
    const recon_bytes staged = re_export(&bigger, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(uasset_package_set_export_payload(package.get(), GFirst, staged.data, staged.size, 0,
                                            static_cast<std::int64_t>(staged.script_end),
                                            nullptr) == UASSET_OK);
    CHECK(uasset_package_write_file(package.get(), path, nullptr, nullptr) ==
          UASSET_ERROR_PRESERVATION);
    CHECK(disk_bytes(path) == baseline);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    growth(argv[1], false);
    growth(argv[1], true);
    for (const Shape invalid : {Shape::opaque, Shape::native_tail, Shape::zero_gap,
                                Shape::optional_text, Shape::bulk, Shape::older}) {
        refuse(argv[1], invalid);
    }
    std::error_code ignored;
    std::filesystem::remove(argv[1], ignored);
    return GFailures != 0;
}
