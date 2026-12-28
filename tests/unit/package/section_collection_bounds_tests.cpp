// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

#include "format/binary_io.h"
#include "format/section_parse_util.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (std::uint32_t index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((raw >> (8U * index)) & 0xFFU));
    }
}

void test_read_bounded_collection_count() {
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = -1;
        CHECK(libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test").has_value());
        CHECK(count == 2);
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 4U, 0U); // Only enough for one 4-byte element.
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        const libuasset::Status status =
            libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test");
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        CHECK(
            !libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test").has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 4U, 1U, "test").has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 0x7FFFFFFF);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 8U, 0x7FFFFFFFU, "test")
                   .has_value());
    }
    {
        const std::vector<std::uint8_t> bytes = {0x01, 0x02}; // Truncated count.
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        CHECK(
            !libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test").has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 0);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = -1;
        CHECK(
            libuasset::read_bounded_collection_count(reader, count, 16U, 10U, "test").has_value());
        CHECK(count == 0);
    }
}

void test_read_bounded_collection_count_array_wording() {
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        const libuasset::Status status = libuasset::read_bounded_collection_count(
            reader, count, 4U, 10U, "test", libuasset::CollectionCountWording::array);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().message == "Negative array count in test");
        }
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        const libuasset::Status status = libuasset::read_bounded_collection_count(
            reader, count, 4U, 1U, "test", libuasset::CollectionCountWording::array);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().message == "Array count exceeds configured limit in test");
        }
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 4U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        const libuasset::Status status = libuasset::read_bounded_collection_count(
            reader, count, 4U, 10U, "test", libuasset::CollectionCountWording::array);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().message == "Array elements exceed remaining input in test");
        }
    }
}

void test_read_bounded_collection_count_preserves_output() {
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 123;
        CHECK(
            !libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test").has_value());
        CHECK(count == 123);
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 123;
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 4U, 1U, "test").has_value());
        CHECK(count == 123);
    }
    {
        const std::vector<std::uint8_t> bytes = {0x01, 0x02};
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 123;
        CHECK(
            !libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test").has_value());
        CHECK(count == 123);
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 123;
        CHECK(libuasset::read_bounded_collection_count(
                  reader, count, 4U, std::numeric_limits<std::size_t>::max(), "test")
                  .has_value());
        CHECK(count == 1);
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 123;
        const libuasset::Status status = libuasset::read_bounded_collection_count(
            reader, count, std::numeric_limits<std::uint64_t>::max(), 10U, "test");
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
        CHECK(count == 123);
    }
}

void test_read_bit_array_bounds_and_transaction() {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        libuasset::BitArray array;
        array.num_bits = 7;
        array.words = {0x55U, 0xAAU};
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1);
        libuasset::BinaryReader reader(bytes);
        CHECK(
            !libuasset::read_bit_array(reader, array, -1, "test", limits, diagnostics).has_value());
        CHECK(array.num_bits == 7 && array.words.size() == 2U && array.words[0] == 0x55U &&
              array.words[1] == 0xAAU);
    }
    {
        libuasset::BitArray array;
        array.num_bits = 7;
        array.words = {0x55U};
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 64);
        bytes.insert(bytes.end(), 4U, 0U);
        libuasset::BinaryReader reader(bytes);
        CHECK(
            !libuasset::read_bit_array(reader, array, -1, "test", limits, diagnostics).has_value());
        CHECK(array.num_bits == 7 && array.words.size() == 1U && array.words[0] == 0x55U);
    }
    {
        libuasset::BitArray array;
        array.num_bits = 7;
        array.words = {0x55U};
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 32);
        bytes.insert(bytes.end(), 4U, 0U);
        libuasset::BinaryReader reader(bytes);
        CHECK(
            !libuasset::read_bit_array(reader, array, 64, "test", limits, diagnostics).has_value());
        CHECK(array.num_bits == 7 && array.words.size() == 1U && array.words[0] == 0x55U);
    }
    {
        libuasset::BitArray array;
        array.num_bits = 7;
        array.words = {0x55U};
        libuasset::ParseLimits small;
        small.max_container_elements = 1U;
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 64);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        CHECK(
            !libuasset::read_bit_array(reader, array, -1, "test", small, diagnostics).has_value());
        CHECK(array.num_bits == 7 && array.words.size() == 1U && array.words[0] == 0x55U);
    }
    {
        libuasset::BitArray array;
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 33);
        append_i32(bytes, -1);
        append_i32(bytes, 1);
        libuasset::BinaryReader reader(bytes);
        CHECK(
            libuasset::read_bit_array(reader, array, -1, "test", limits, diagnostics).has_value());
        CHECK(array.num_bits == 33 && array.words.size() == 2U && array.words[0] == 0xFFFFFFFFU &&
              array.words[1] == 1U);
    }
}

} // namespace

int main() {
    test_read_bounded_collection_count();
    test_read_bounded_collection_count_array_wording();
    test_read_bounded_collection_count_preserves_output();
    test_read_bit_array_bounds_and_transaction();
    if (GFailures == 0) {
        std::printf("[PASS] unit.section_collection_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d section collection bounds check(s) failed\n", GFailures);
    return 1;
}
