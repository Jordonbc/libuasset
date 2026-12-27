// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "package/package.h"
#include "package/package_validation.h"
#include "package/package_writer.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kSavedHashOffset = 24U;
constexpr std::size_t kSavedHashSize = 20U;
constexpr std::size_t kPreloadCountFromSummaryEnd = 24U;
constexpr std::size_t kPreloadOffsetFromSummaryEnd = 20U;
constexpr unsigned kBitsPerByte = 8U;
constexpr unsigned kInt32Bits = 32U;
constexpr unsigned kInt32Bytes = kInt32Bits / kBitsPerByte;
constexpr std::uint32_t kByteMask = 0xFFU;

struct IgnoredPreloadOffsetCase {
    std::int32_t count;
    std::int32_t offset;
};

void store_i32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value,
               bool swapped) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (unsigned int index = 0U; index < kInt32Bytes; ++index) {
        const unsigned int shift =
            swapped ? (kInt32Bits - kBitsPerByte * (index + 1U)) : kBitsPerByte * index;
        bytes[offset + index] = static_cast<std::uint8_t>((raw >> shift) & kByteMask);
    }
}

void zero_saved_hash(std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < kSavedHashOffset + kSavedHashSize) {
        return;
    }
    for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = 0U;
    }
}

libuasset::ValueResult<std::vector<std::uint8_t>> build_synthetic_package(bool swapped) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    if (!created) {
        return std::unexpected(created.error());
    }
    libuasset::Package& package = *created;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    std::uint32_t core_name = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_name = 0U;
    std::uint32_t object_name = 0U;
    std::uint32_t asset_name = 0U;
    libuasset::Status status = package.add_name("/Script/CoreUObject", core_name);
    if (status) {
        status = package.add_name("Package", package_name);
    }
    if (status) {
        status = package.add_name("Class", class_name);
    }
    if (status) {
        status = package.add_name("Object", object_name);
    }
    if (status) {
        status = package.add_name("RoundTripAsset", asset_name);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    std::uint32_t import_index = 0U;
    status = package.add_import(package_import, import_index);
    if (!status) {
        return std::unexpected(status.error());
    }
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    object_import.outer_index = -1;
    status = package.add_import(object_import, import_index);
    if (!status) {
        return std::unexpected(status.error());
    }
    libuasset::ExportEntry entry;
    entry.class_index = -static_cast<std::int32_t>(import_index + 1U);
    entry.object_name.index = static_cast<std::int32_t>(asset_name);
    entry.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    status = package.add_export(entry, {}, export_index);
    if (!status) {
        return std::unexpected(status.error());
    }
    libuasset::WriteOptions options;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    if (!written) {
        return std::unexpected(written.error());
    }
    return std::move(written->bytes);
}

void test_ignored_preload_offset_roundtrip(bool swapped,
                                           const IgnoredPreloadOffsetCase& test_case) {
    libuasset::ValueResult<std::vector<std::uint8_t>> seed = build_synthetic_package(swapped);
    CHECK(seed.has_value());
    if (!seed) {
        return;
    }
    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(*seed, open_options);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK(parsed->byte_swapped == swapped);
    CHECK(parsed->summary.preload_dependency_count == -1);
    const std::size_t summary_end = static_cast<std::size_t>(parsed->summary.summary_end_offset);
    CHECK(summary_end > kPreloadCountFromSummaryEnd);

    std::vector<std::uint8_t> original = *seed;
    store_i32(original, summary_end - kPreloadCountFromSummaryEnd, test_case.count, swapped);
    store_i32(original, summary_end - kPreloadOffsetFromSummaryEnd, test_case.offset, swapped);
    zero_saved_hash(original);

    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(original, libuasset::OpenOptions{});
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->byte_swapped == swapped);
    CHECK(loaded->summary.preload_dependency_count == test_case.count);
    CHECK(loaded->summary.preload_dependency_offset == test_case.offset);
    CHECK(loaded->preload_dependencies.empty());

    libuasset::WriteOptions write_options;
    libuasset::ValueResult<libuasset::WriteResult> rewritten =
        libuasset::serialize_package(*loaded, write_options);
    CHECK(rewritten.has_value());
    if (!rewritten) {
        return;
    }
    CHECK(rewritten->bytes.size() == original.size());
    if (rewritten->bytes.size() == original.size()) {
        std::vector<std::uint8_t> comparable = rewritten->bytes;
        zero_saved_hash(comparable);
        CHECK(comparable == original);
    }

    libuasset::OpenOptions verify_options;
    verify_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::Package> reopened =
        libuasset::load_package_from_memory(rewritten->bytes, verify_options);
    CHECK(reopened.has_value());
    if (reopened) {
        CHECK(reopened->byte_swapped == swapped);
        CHECK(reopened->summary.preload_dependency_count == test_case.count);
        CHECK(reopened->summary.preload_dependency_offset == test_case.offset);
        CHECK(reopened->preload_dependencies.empty());
        libuasset::ValueResult<libuasset::WriteResult> rewritten_again =
            libuasset::serialize_package(*reopened, write_options);
        CHECK(rewritten_again.has_value());
        if (rewritten_again) {
            CHECK(rewritten_again->bytes == rewritten->bytes);
            CHECK(rewritten_again->byte_identical_to_source);
        }
    }
}

} // namespace

int main() {
    static const std::array<IgnoredPreloadOffsetCase, 8> cases = {{
        {-1, -1},
        {-1, INT32_MIN},
        {-1, INT32_MAX},
        {-1, 8},
        {0, -1},
        {0, INT32_MIN},
        {0, INT32_MAX},
        {0, 8},
    }};
    for (const IgnoredPreloadOffsetCase& test_case : cases) {
        test_ignored_preload_offset_roundtrip(false, test_case);
        test_ignored_preload_offset_roundtrip(true, test_case);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.preload_dependency_roundtrip\n");
        return 0;
    }
    std::fprintf(stderr, "%d preload dependency round-trip check(s) failed\n", GFailures);
    return 1;
}
