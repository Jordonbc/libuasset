// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/trailer.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include "format/compressed_buffer.h"
#include "support/package/golden_packages.h"
#include "support/package/trailer_fixtures.h"

namespace {

using test_fixtures::trailer::attach_trailer;
using test_fixtures::trailer::build_trailer;
using test_fixtures::trailer::build_uncompressed_buffer;
using test_fixtures::trailer::make_local_entry;
using test_fixtures::trailer::TrailerEntry;

using Package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;

constexpr std::uint8_t GReferenced = 1U;
constexpr std::uint8_t GVirtualized = 2U;
constexpr std::int64_t GF6NewScriptEnd = 44;
constexpr std::size_t GF6Growth = 3U;
int GFailures = 0;

void check(bool expression, const char* name, int line) {
    if (!expression) {
        std::cerr << "FAIL line " << line << ": " << name << '\n';
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

/** Opens synthetic bytes through the public C ABI with SavedHash verification enabled. */
Package open_package(const std::uint8_t* bytes, std::size_t length) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_error error{};
    Package package(uasset_package_open_memory(bytes, length, &options, &error),
                    uasset_package_release);
    if (!package) {
        std::cerr << "Open failed: " << error.section << ": " << error.message << '\n';
    }
    CHECK(package != nullptr);
    return package;
}

/** Asserts the whole FCompressedBuffer, including its header, is copied out by the caller. */
void check_view(const uasset_package* package, std::uint32_t index,
                const std::vector<std::uint8_t>& encoded) {
    uasset_error error{};
    error.code = UASSET_ERROR_INTERNAL;
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_get_trailer_local_payload(package, index, &data, &size, &error) ==
          UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(data != nullptr);
    CHECK(size == encoded.size());
    if (data != nullptr && size == encoded.size()) {
        CHECK(std::memcmp(data, encoded.data(), size) == 0);
    }
}

/** Confirms a failed view cannot leave an old data pointer or byte count visible. */
void check_view_failure(const uasset_package* package, std::uint32_t index, uasset_status status) {
    uasset_error error{};
    const std::uint8_t sentinel = 0U;
    const std::uint8_t* data = &sentinel;
    std::size_t size = 1U;
    CHECK(uasset_package_get_trailer_local_payload(package, index, &data, &size, &error) == status);
    CHECK(error.code == status);
    CHECK(std::strcmp(error.section, "trailer-payload") == 0);
    CHECK(error.message[0] != '\0');
    CHECK(data == nullptr);
    CHECK(size == 0U);
}

/** The additional check never changes default opening or the opaque view. */
void check_header_status(const uasset_package* package, std::uint32_t index, uasset_status expected,
                         const char* explanation = nullptr) {
    uasset_error error{};
    error.code = UASSET_ERROR_INTERNAL;
    CHECK(uasset_package_validate_trailer_local_uncompressed_header(package, index, &error) ==
          expected);
    CHECK(error.code == expected);
    if (expected != UASSET_OK) {
        CHECK(std::strcmp(error.section, "trailer-payload") == 0);
        CHECK(explanation != nullptr && std::strstr(error.message, explanation) != nullptr);
    }
}

void test_optional_header_check() {
    constexpr std::size_t kMethodByte = 8U;
    constexpr std::size_t kRawSizeLastByte = 23U;
    constexpr std::size_t kCrcOffset = 4U;
    constexpr std::size_t kCrcCoveredOffset = 8U;
    const auto base = test_fixtures::build_f1_package();
    const auto valid = build_uncompressed_buffer({0x91U, 0x32U});
    const auto local = make_local_entry(0x44U, valid.size(), 2U);

    const auto reseal_crc = [](std::vector<std::uint8_t>& encoded) {
        const std::uint32_t crc =
            libuasset::compute_crc32_fcompressed(std::span<const std::uint8_t>(
                encoded.data() + kCrcCoveredOffset,
                libuasset::kCompressedBufferHeaderBytes - kCrcCoveredOffset));
        for (std::size_t index = 0U; index < 4U; ++index) {
            encoded[kCrcOffset + index] =
                static_cast<std::uint8_t>((crc >> (24U - 8U * index)) & 0xFFU);
        }
    };
    const auto expect_open_failure = [&](const std::vector<std::uint8_t>& encoded,
                                         const TrailerEntry& row, uasset_status status,
                                         const char* explanation) {
        const auto input = attach_trailer(base, build_trailer(2, {row}, encoded));
        uasset_error error{};
        const Package package(
            uasset_package_open_memory(input.data(), input.size(), nullptr, &error),
            uasset_package_release);
        CHECK(package == nullptr);
        CHECK(error.code == status);
        CHECK(std::strcmp(error.section, "trailer-payload") == 0);
        CHECK(std::strstr(error.message, explanation) != nullptr);
    };

    const auto check_case = [&](const std::vector<std::uint8_t>& encoded, const TrailerEntry& row,
                                uasset_status status, const char* explanation = nullptr) {
        const auto input = attach_trailer(base, build_trailer(2, {row}, encoded));
        const auto package = open_package(input.data(), input.size());
        if (!package) {
            return;
        }
        check_header_status(package.get(), 0U, status, explanation);
        check_view(package.get(), 0U, encoded);
        std::uint8_t* saved = nullptr;
        std::size_t saved_size = 0U;
        CHECK(uasset_package_write_memory(package.get(), nullptr, &saved, &saved_size, nullptr) ==
              UASSET_OK);
        const Buffer buffer(saved, uasset_buffer_release);
        CHECK(buffer && saved_size == input.size());
        if (buffer && saved_size == input.size()) {
            CHECK(std::memcmp(buffer.get(), input.data(), saved_size) == 0);
            const auto reopened = open_package(buffer.get(), saved_size);
            if (reopened) {
                check_header_status(reopened.get(), 0U, status, explanation);
                check_view(reopened.get(), 0U, encoded);
            }
        }
    };
    check_case(valid, local, UASSET_OK);

    auto bad_crc = valid;
    bad_crc[kCrcOffset] ^= 0x80U;
    expect_open_failure(bad_crc, local, UASSET_ERROR_MALFORMED_STRUCTURE, "CRC-32");
    auto bad_raw = valid;
    bad_raw[kRawSizeLastByte] = 3U;
    reseal_crc(bad_raw);
    expect_open_failure(bad_raw, local, UASSET_ERROR_MALFORMED_STRUCTURE, "raw + header");
    auto bad_lookup_raw = local;
    bad_lookup_raw.raw_size = 3U;
    expect_open_failure(valid, bad_lookup_raw, UASSET_ERROR_MALFORMED_STRUCTURE, "TotalRawSize");
    for (std::uint8_t method : {std::uint8_t{1}, std::uint8_t{9}}) {
        auto opaque = valid;
        opaque[kMethodByte] = method;
        reseal_crc(opaque);
        expect_open_failure(opaque, local, UASSET_ERROR_UNSUPPORTED_COMPRESSION, "method");
    }
}

/** Covers both wire versions, an empty raw payload, and a no-op write/reopen. */
void test_versioned_views() {
    constexpr std::int32_t kTrailerV1 = 1;
    constexpr std::int32_t kTrailerV2 = 2;
    for (std::int32_t version : {kTrailerV1, kTrailerV2}) {
        const std::vector<std::uint8_t> raw = version == kTrailerV1
                                                  ? std::vector<std::uint8_t>{0x61U, 0x00U, 0xF0U}
                                                  : std::vector<std::uint8_t>{};
        const std::vector<std::uint8_t> encoded = build_uncompressed_buffer(raw);
        const TrailerEntry local = make_local_entry(0x10U, encoded.size(), raw.size());
        std::vector<std::uint8_t> input = attach_trailer(test_fixtures::build_f1_package(),
                                                         build_trailer(version, {local}, encoded));
        const std::vector<std::uint8_t> original = input;
        const Package package = open_package(input.data(), input.size());
        if (!package) {
            continue;
        }
        std::fill(input.begin(), input.end(), 0xA5U);
        uasset_trailer_info info{};
        CHECK(uasset_package_get_trailer_info(package.get(), &info, nullptr) == UASSET_OK);
        CHECK(info.version == version && info.entry_count == 1U);
        uasset_trailer_entry_info entry{};
        uasset_string access_mode{};
        CHECK(uasset_package_get_trailer_entry(package.get(), 0U, &entry, &access_mode, nullptr) ==
              UASSET_OK);
        CHECK(entry.raw_size == raw.size() && entry.compressed_size == encoded.size());
        CHECK(access_mode.data != nullptr && std::strcmp(access_mode.data, "Local") == 0);
        uasset_string_release(&access_mode);
        check_view(package.get(), 0U, encoded);
        check_header_status(package.get(), 0U, UASSET_OK);

        uasset_write_options options{};
        uasset_write_options_init(&options);
        options.verify_after_write = 1U;
        options.verify_saved_hash = 1U;
        std::uint8_t* rewritten_data = nullptr;
        std::size_t rewritten_size = 0U;
        CHECK(uasset_package_write_memory(package.get(), &options, &rewritten_data, &rewritten_size,
                                          nullptr) == UASSET_OK);
        const Buffer rewritten(rewritten_data, uasset_buffer_release);
        CHECK(rewritten != nullptr && rewritten_size == original.size());
        if (rewritten && rewritten_size == original.size()) {
            CHECK(std::memcmp(rewritten.get(), original.data(), rewritten_size) == 0);
            const Package reopened = open_package(rewritten.get(), rewritten_size);
            if (reopened) {
                check_view(reopened.get(), 0U, encoded);
            }
        }
    }
}

/** Proves indexes address different local spans, never referenced/virtualized bytes. */
void test_mixed_lookup() {
    const std::vector<std::uint8_t> first = build_uncompressed_buffer({0x82U});
    const std::vector<std::uint8_t> second = build_uncompressed_buffer({0x32U, 0x76U});
    std::vector<std::uint8_t> payloads = first;
    payloads.insert(payloads.end(), second.begin(), second.end());

    const TrailerEntry local_first = make_local_entry(0x10U, first.size(), 1U);
    TrailerEntry referenced = make_local_entry(0x20U, first.size(), 1U);
    referenced.access_mode = GReferenced; // Numerical offset zero must not expose local data.
    TrailerEntry local_second = make_local_entry(0x30U, second.size(), 2U);
    local_second.offset_in_file = static_cast<std::int64_t>(first.size());
    TrailerEntry virtualized =
        make_local_entry(0x40U, std::numeric_limits<std::uint64_t>::max(), 2U);
    virtualized.offset_in_file = -1;
    virtualized.access_mode = GVirtualized;

    const std::vector<std::uint8_t> input = attach_trailer(
        test_fixtures::build_f1_package(),
        build_trailer(2, {local_first, referenced, local_second, virtualized}, payloads));
    const Package package = open_package(input.data(), input.size());
    if (!package) {
        return;
    }
    check_view(package.get(), 0U, first);
    check_view_failure(package.get(), 1U, UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_view(package.get(), 2U, second);
    check_view_failure(package.get(), 3U, UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_view_failure(package.get(), 4U, UASSET_ERROR_INVALID_ARGUMENT);
    check_header_status(package.get(), 1U, UASSET_ERROR_UNSUPPORTED_OPERATION, "no local");
    check_header_status(package.get(), 3U, UASSET_ERROR_UNSUPPORTED_OPERATION, "no local");
    check_header_status(package.get(), 4U, UASSET_ERROR_INVALID_ARGUMENT, "out of range");

    std::size_t size = 1U;
    CHECK(uasset_package_get_trailer_local_payload(package.get(), 0U, nullptr, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(size == 0U);
    const std::uint8_t* data = first.data();
    CHECK(uasset_package_get_trailer_local_payload(package.get(), 0U, &data, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr);
}

/** Covers absent/empty trailers plus rejection of a malformed local payload range. */
void test_unavailable_and_invalid() {
    check_view_failure(nullptr, 0U, UASSET_ERROR_INVALID_ARGUMENT);
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    // The bare F1 fixture exercises structure, not its placeholder SavedHash.
    const Package absent(uasset_package_open_memory(base.data(), base.size(), nullptr, nullptr),
                         uasset_package_release);
    CHECK(absent != nullptr);
    if (absent) {
        check_view_failure(absent.get(), 0U, UASSET_ERROR_INVALID_ARGUMENT);
    }
    const std::vector<std::uint8_t> empty_bytes = attach_trailer(base, build_trailer(2, {}, {}));
    const Package empty = open_package(empty_bytes.data(), empty_bytes.size());
    if (empty) {
        check_view_failure(empty.get(), 0U, UASSET_ERROR_INVALID_ARGUMENT);
    }
    const std::vector<std::uint8_t> encoded = build_uncompressed_buffer({0x72U});
    TrailerEntry invalid = make_local_entry(0x30U, encoded.size(), 1U);
    invalid.offset_in_file = static_cast<std::int64_t>(encoded.size());
    const std::vector<std::uint8_t> invalid_bytes =
        attach_trailer(base, build_trailer(2, {invalid}, encoded));
    uasset_error error{};
    const Package malformed(
        uasset_package_open_memory(invalid_bytes.data(), invalid_bytes.size(), nullptr, &error),
        uasset_package_release);
    CHECK(malformed == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::strcmp(error.section, "trailer-entry") == 0);
}

/** An unrelated export growth relocates the trailer; reopening gives the same payload. */
void test_relocated_trailer() {
    const std::vector<std::uint8_t> raw{0x10U, 0x20U};
    const std::vector<std::uint8_t> encoded = build_uncompressed_buffer(raw);
    const TrailerEntry local = make_local_entry(0x70U, encoded.size(), raw.size());
    const std::vector<std::uint8_t> trailer = build_trailer(2, {local}, encoded);
    const std::vector<std::uint8_t> original =
        attach_trailer(test_fixtures::build_f6_base_package(), trailer);
    const Package package = open_package(original.data(), original.size());
    if (!package) {
        return;
    }
    check_view(package.get(), 0U, encoded);
    uasset_trailer_info before{};
    CHECK(uasset_package_get_trailer_info(package.get(), &before, nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> new_export = test_fixtures::build_f6_payload_hello();
    CHECK(uasset_package_set_export_payload(package.get(), 0U, new_export.data(), new_export.size(),
                                            0, GF6NewScriptEnd, nullptr) == UASSET_OK);

    uasset_write_options options{};
    uasset_write_options_init(&options);
    options.verify_after_write = 1U;
    options.verify_saved_hash = 1U;
    std::uint8_t* output_data = nullptr;
    std::size_t output_size = 0U;
    CHECK(uasset_package_write_memory(package.get(), &options, &output_data, &output_size,
                                      nullptr) == UASSET_OK);
    const Buffer output(output_data, uasset_buffer_release);
    CHECK(output != nullptr && output_size == original.size() + GF6Growth);
    if (!output) {
        return;
    }
    const Package reopened = open_package(output.get(), output_size);
    if (!reopened) {
        return;
    }
    uasset_trailer_info after{};
    CHECK(uasset_package_get_trailer_info(reopened.get(), &after, nullptr) == UASSET_OK);
    CHECK(after.offset == before.offset + GF6Growth);
    CHECK(after.offset <= output_size && trailer.size() == output_size - after.offset);
    if (after.offset <= output_size && trailer.size() == output_size - after.offset) {
        CHECK(std::memcmp(output.get() + after.offset, trailer.data(), trailer.size()) == 0);
    }
    check_view(reopened.get(), 0U, encoded);
}

} // namespace

int main() {
    test_optional_header_check();
    test_versioned_views();
    test_mixed_lookup();
    test_unavailable_and_invalid();
    test_relocated_trailer();
    return GFailures == 0 ? 0 : 1;
}
