#include <cstdint>
#include <cstdio>
#include <vector>

#include "binary_io.h"
#include "section_parse_util.h"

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
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test")
                   .has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 2);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = 0;
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 4U, 1U, "test")
                   .has_value());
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
        CHECK(!libuasset::read_bounded_collection_count(reader, count, 4U, 10U, "test")
                   .has_value());
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 0);
        libuasset::BinaryReader reader(bytes);
        std::int32_t count = -1;
        CHECK(libuasset::read_bounded_collection_count(reader, count, 16U, 10U, "test")
                  .has_value());
        CHECK(count == 0);
    }
}

} // namespace

int main() {
    test_read_bounded_collection_count();
    if (GFailures == 0) {
        std::printf("[PASS] unit.section_collection_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d section collection bounds check(s) failed\n", GFailures);
    return 1;
}
