// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/compressed_buffer.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "format/compressed_buffer.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint8_t kMethodNone = 0U;
constexpr std::uint8_t kMethodOodle = 3U;
constexpr std::uint8_t kMethodLz4 = 4U;
constexpr std::size_t kHeaderBytes = 64U;
constexpr std::uint64_t kMaxSize = 1ULL << 48U;

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (24U - shift)) & 0xFFU));
    }
}
void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (56U - shift)) & 0xFFU));
    }
}
void set_be32(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value) {
    out[offset] = static_cast<std::uint8_t>(value >> 24U);
    out[offset + 1U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    out[offset + 2U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    out[offset + 3U] = static_cast<std::uint8_t>(value & 0xFFU);
}
void set_be64(std::vector<std::uint8_t>& out, std::size_t offset, std::uint64_t value) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        out[offset + index] = static_cast<std::uint8_t>((value >> (56U - 8U * index)) & 0xFFU);
    }
}

std::vector<std::uint8_t> build_buffer(std::uint8_t method,
                                       const std::vector<std::uint32_t>& blocks,
                                       const std::vector<std::uint8_t>& data,
                                       std::uint64_t raw_size,
                                       std::uint64_t total_size_override = 0U) {
    std::vector<std::uint8_t> out;
    append_be32(out, 0xB7756362U);
    append_be32(out, 0U);
    out.push_back(method);
    out.push_back(0U);
    out.push_back(0U);
    out.push_back(0U);
    append_be32(out, static_cast<std::uint32_t>(blocks.size()));
    append_be64(out, raw_size);
    const std::uint64_t computed_total =
        total_size_override != 0U
            ? total_size_override
            : static_cast<std::uint64_t>(kHeaderBytes + blocks.size() * 4U + data.size());
    append_be64(out, computed_total);
    for (std::uint32_t index = 0U; index < 32U; ++index) {
        out.push_back(static_cast<std::uint8_t>(index));
    }
    for (std::uint32_t size : blocks) {
        append_be32(out, size);
    }
    out.insert(out.end(), data.begin(), data.end());
    const std::size_t covered = kHeaderBytes - 8U + blocks.size() * 4U;
    const std::uint32_t crc = libuasset::compute_crc32_fcompressed(
        std::span<const std::uint8_t>(out.data() + 8U, covered));
    set_be32(out, 4U, crc);
    return out;
}

void expect_malformed(const std::vector<std::uint8_t>& bytes, const char* label) {
    std::size_t consumed = 0U;
    const libuasset::ValueResult<libuasset::CompressedBufferHeader> decoded =
        libuasset::decode_compressed_buffer(bytes, consumed);
    if (decoded.has_value()) {
        std::cerr << "expected malformed: " << label << "\n";
        ++GFailures;
        return;
    }
    CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_structure);
}

void test_valid_methods() {
    {
        const std::vector<std::uint8_t> buffer = build_buffer(kMethodNone, {}, {'a', 'b', 'c'}, 3U);
        std::vector<std::uint8_t> with_trailing = buffer;
        with_trailing.push_back(0xAAU);
        std::size_t consumed = 0U;
        const libuasset::ValueResult<libuasset::CompressedBufferHeader> decoded =
            libuasset::decode_compressed_buffer(with_trailing, consumed);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->method == kMethodNone);
            CHECK(consumed == buffer.size());
            CHECK(decoded->total_raw_size == 3U);
            CHECK(decoded->total_compressed_size == 67U);
        }
        std::size_t block_consumed = 0U;
        const libuasset::ValueResult<libuasset::CompressedBufferBlock> block =
            libuasset::decode_compressed_buffer_block(buffer, 0U, block_consumed);
        CHECK(block.has_value());
        if (block) {
            CHECK(block->offset == 64U && block->size == 3U);
            CHECK(block_consumed == buffer.size());
        }
        CHECK(!libuasset::decode_compressed_buffer_block(buffer, 1U, block_consumed).has_value());

        uasset_compressed_buffer_info info{};
        size_t public_consumed = 0U;
        CHECK(uasset_compressed_buffer_decode(buffer.data(), buffer.size(), &info, &public_consumed,
                                              nullptr) == UASSET_OK);
        CHECK(public_consumed == buffer.size() && info.method == UASSET_COMPRESSED_METHOD_NONE &&
              info.method_known == 1U && info.crc_matches == 1U);
    }
    for (const std::uint8_t method : {kMethodOodle, kMethodLz4}) {
        const std::vector<std::uint8_t> buffer = build_buffer(method, {2U, 1U}, {1U, 2U, 3U}, 5U);
        std::vector<std::uint8_t> with_trailing = buffer;
        with_trailing.push_back(0x55U);
        std::size_t consumed = 0U;
        const libuasset::ValueResult<libuasset::CompressedBufferHeader> decoded =
            libuasset::decode_compressed_buffer(with_trailing, consumed);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->method == method);
            CHECK(consumed == buffer.size());
            CHECK(decoded->block_count == 2U);
            CHECK(decoded->total_compressed_size == 75U);
        }
        std::size_t block_consumed = 0U;
        const libuasset::ValueResult<libuasset::CompressedBufferBlock> first =
            libuasset::decode_compressed_buffer_block(buffer, 0U, block_consumed);
        const libuasset::ValueResult<libuasset::CompressedBufferBlock> second =
            libuasset::decode_compressed_buffer_block(buffer, 1U, block_consumed);
        CHECK(first.has_value() && first->offset == 72U && first->size == 2U);
        CHECK(second.has_value() && second->offset == 74U && second->size == 1U);
        CHECK(!libuasset::decode_compressed_buffer_block(buffer, 2U, block_consumed).has_value());

        uasset_compressed_buffer_info info{};
        size_t public_consumed = 0U;
        CHECK(uasset_compressed_buffer_decode(buffer.data(), buffer.size(), &info, &public_consumed,
                                              nullptr) == UASSET_OK);
        CHECK(public_consumed == buffer.size() && info.method == method &&
              info.method_known == 1U && info.crc_matches == 1U && info.block_count == 2U);
    }
}

void test_header_and_size_rejections() {
    const std::vector<std::uint8_t> none = build_buffer(kMethodNone, {}, {'a', 'b', 'c'}, 3U);
    expect_malformed(std::vector<std::uint8_t>(none.begin(), none.begin() + 63U),
                     "header shorter than 64 bytes");
    {
        std::vector<std::uint8_t> bad_magic = none;
        bad_magic[0] ^= 0xFFU;
        expect_malformed(bad_magic, "bad magic");
    }
    {
        std::vector<std::uint8_t> bad_crc = none;
        bad_crc[20] ^= 1U;
        expect_malformed(bad_crc, "header CRC mismatch");
    }
    {
        std::vector<std::uint8_t> unknown = none;
        unknown[8] = 1U;
        std::size_t consumed = 0U;
        const libuasset::ValueResult<libuasset::CompressedBufferHeader> decoded =
            libuasset::decode_compressed_buffer(unknown, consumed);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == libuasset::ErrorCategory::unsupported_compression);
        }
    }
    {
        std::vector<std::uint8_t> too_small = none;
        set_be64(too_small, 24U, 63U);
        expect_malformed(too_small, "TotalCompressedSize below 64");
    }
    {
        std::vector<std::uint8_t> too_large = none;
        set_be64(too_large, 24U, kMaxSize + 1U);
        expect_malformed(too_large, "TotalCompressedSize above 2^48");
    }
    {
        std::vector<std::uint8_t> exceeds_input = none;
        set_be64(exceeds_input, 24U, none.size() + 1U);
        expect_malformed(exceeds_input, "TotalCompressedSize exceeds input");
    }
    {
        std::vector<std::uint8_t> raw_mismatch = none;
        set_be64(raw_mismatch, 16U, 4U);
        const std::size_t covered = kHeaderBytes - 8U;
        const std::uint32_t crc = libuasset::compute_crc32_fcompressed(
            std::span<const std::uint8_t>(raw_mismatch.data() + 8U, covered));
        set_be32(raw_mismatch, 4U, crc);
        expect_malformed(raw_mismatch, "method None raw+64 mismatch");
    }
}

void test_compressed_metadata_rejections() {
    for (const std::uint8_t method : {kMethodOodle, kMethodLz4}) {
        const std::vector<std::uint8_t> valid = build_buffer(method, {2U, 1U}, {1U, 2U, 3U}, 5U);
        {
            std::vector<std::uint8_t> bad_crc = valid;
            bad_crc[4] ^= 0xFFU;
            expect_malformed(bad_crc, "compressed CRC mismatch");
        }
        {
            std::vector<std::uint8_t> table_crc = valid;
            table_crc[kHeaderBytes] ^= 0x01U;
            expect_malformed(table_crc, "block table mutation breaks CRC or block sum");
        }
        {
            std::vector<std::uint8_t> sum_mismatch =
                build_buffer(method, {2U, 2U}, {1U, 2U, 3U}, 5U);
            expect_malformed(sum_mismatch, "block sizes do not cover data");
        }
        {
            std::vector<std::uint8_t> huge_count = valid;
            set_be32(huge_count, 12U, 0xFFFFFFFFU);
            const std::size_t covered = kHeaderBytes - 8U;
            const std::uint32_t crc = libuasset::compute_crc32_fcompressed(
                std::span<const std::uint8_t>(huge_count.data() + 8U, covered));
            set_be32(huge_count, 4U, crc);
            expect_malformed(huge_count, "block table count exceeds payload region");
        }
        {
            std::vector<std::uint8_t> zero_blocks = build_buffer(method, {}, {1U, 2U}, 5U);
            expect_malformed(zero_blocks, "zero blocks with payload bytes");
        }
        {
            std::vector<std::uint8_t> truncated = valid;
            truncated.resize(valid.size() - 1U);
            expect_malformed(truncated, "compressed payload truncated");
        }
    }
}

} // namespace

int main() {
    test_valid_methods();
    test_header_and_size_rejections();
    test_compressed_metadata_rejections();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer_compressed_buffer\n";
        return 0;
    }
    std::cerr << GFailures << " compressed buffer validation check(s) failed\n";
    return 1;
}
