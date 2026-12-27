// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/base64.h"
#include "core/cityhash64.h"
#include "core/md5.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::vector<std::uint8_t> hex_bytes(std::string_view hex) {
    std::vector<std::uint8_t> out;
    out.reserve(hex.size() / 2U);
    for (std::size_t index = 0U; index + 1U < hex.size(); index += 2U) {
        const auto nibble = [](char value) -> unsigned {
            if (value >= '0' && value <= '9') {
                return static_cast<unsigned>(value - '0');
            }
            if (value >= 'a' && value <= 'f') {
                return static_cast<unsigned>(value - 'a' + 10);
            }
            return 0U;
        };
        out.push_back(
            static_cast<std::uint8_t>((nibble(hex[index]) << 4U) | nibble(hex[index + 1U])));
    }
    return out;
}

void test_md5_rfc1321() {
    struct Vector {
        std::string_view input;
        std::string_view digest;
    };
    static constexpr Vector kRfc1321Vectors[] = {
        {"", "d41d8cd98f00b204e9800998ecf8427e"},
        {"a", "0cc175b9c0f1b6a831c399e269772661"},
        {"abc", "900150983cd24fb0d6963f7d28e17f72"},
        {"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
        {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
        {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
         "d174ab98d277d9f5a5611c2c9f419d9f"},
        {"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
         "57edf4a22be3c955ac49da2e2107b67a"},
    };
    for (const Vector& vector : kRfc1321Vectors) {
        const std::span<const std::uint8_t> input(
            reinterpret_cast<const std::uint8_t*>(vector.input.data()), vector.input.size());
        const std::array<std::uint8_t, 16> digest = libuasset::md5_digest(input);
        const std::vector<std::uint8_t> expected = hex_bytes(vector.digest);
        CHECK(digest.size() == expected.size());
        CHECK(std::memcmp(digest.data(), expected.data(), digest.size()) == 0);
    }
}

std::vector<std::uint8_t> cityhash_test_data(std::size_t size) {
    constexpr std::uint64_t k0 = 0xc3a5c85c97cb3127ULL;
    std::uint64_t a = 9U;
    std::uint64_t b = 777U;
    std::vector<std::uint8_t> data(size);
    for (std::size_t index = 0U; index < size; ++index) {
        a += b;
        b += a;
        a = (a ^ (a >> 41U)) * k0;
        b = (b ^ (b >> 41U)) * k0 + index;
        const std::uint64_t word = b >> 37U;
        std::uint8_t byte = 0U;
        std::memcpy(&byte, &word, 1U);
        data[index] = byte;
    }
    return data;
}

void test_cityhash_v11_vectors() {
    // Known-answer vectors from the official Google CityHash v1.1 test suite
    // (src/city-test.cc, MIT): deterministic pseudorandom data at offset i*i,
    // length i. The 16-byte case distinguishes v1.1 from v1.0.3 output.
    struct Vector {
        std::size_t offset;
        std::size_t length;
        std::uint64_t hash64;
        std::uint64_t with_seed;
        std::uint64_t with_seeds;
    };
    static constexpr std::uint64_t kSeed0 = 1234567U;
    static constexpr std::uint64_t kSeed1 = 0xc3a5c85c97cb3127ULL;
    static constexpr Vector kVectors[] = {
        {0U, 0U, 0x9ae16a3b2f90404fULL, 0x75106db890237a4aULL, 0x3feac5f636039766ULL},
        {1U, 1U, 0x541150e87f415e96ULL, 0x1aef0d24b3148a1aULL, 0xbacc300e1e82345aULL},
        {4U, 2U, 0x0f3786a4b25827c1ULL, 0x34ee1a2bf767bd1cULL, 0x2f15ca2ebfb631f2ULL},
        {256U, 16U, 0x03ead5f21d344056ULL, 0xfb6420393cfb05c3ULL, 0x407932394cbbd303ULL},
        {1089U, 33U, 0xc5dc19b876d37a80ULL, 0x15ffcff666cfd710ULL, 0xe8c30c72003103e2ULL},
    };
    const std::vector<std::uint8_t> data = cityhash_test_data(1200U);
    for (const Vector& vector : kVectors) {
        const std::span<const std::uint8_t> input(data.data() + vector.offset, vector.length);
        CHECK(libuasset::cityhash64(input) == vector.hash64);
        CHECK(libuasset::cityhash64_with_seed(input, kSeed0) == vector.with_seed);
        CHECK(libuasset::cityhash64_with_seeds(input, kSeed0, kSeed1) == vector.with_seeds);
    }
    // Empty input protects the non-null pointer handling in the wrapper.
    CHECK(libuasset::cityhash64({}) == 0x9ae16a3b2f90404fULL);
    // The guid-sized wrapper must agree with the general span API.
    std::array<std::uint8_t, 16> guid{};
    for (std::size_t index = 0U; index < guid.size(); ++index) {
        guid[index] = static_cast<std::uint8_t>(index);
    }
    CHECK(libuasset::cityhash64_16(guid) ==
          libuasset::cityhash64(std::span<const std::uint8_t>(guid.data(), guid.size())));
}

void test_base64_rfc4648() {
    struct Vector {
        std::string_view binary;
        std::string_view encoded;
    };
    static constexpr Vector kVectors[] = {
        {"", ""},
        {"f", "Zg=="},
        {"fo", "Zm8="},
        {"foo", "Zm9v"},
        {"foob", "Zm9vYg=="},
        {"fooba", "Zm9vYmE="},
        {"foobar", "Zm9vYmFy"},
    };
    for (const Vector& vector : kVectors) {
        const std::span<const std::uint8_t> input(
            reinterpret_cast<const std::uint8_t*>(vector.binary.data()), vector.binary.size());
        CHECK(libuasset::encode_base64(input) == vector.encoded);
        const libuasset::ValueResult<std::string> decoded =
            libuasset::decode_base64(vector.encoded);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->size() == vector.binary.size());
            CHECK(std::string(decoded->data(), decoded->size()) == vector.binary);
        }
    }
    std::vector<std::uint8_t> all_bytes(256U);
    for (std::size_t index = 0U; index < all_bytes.size(); ++index) {
        all_bytes[index] = static_cast<std::uint8_t>(index);
    }
    const std::string encoded = libuasset::encode_base64(all_bytes);
    const libuasset::ValueResult<std::string> roundtrip = libuasset::decode_base64(encoded);
    CHECK(roundtrip.has_value());
    if (roundtrip) {
        CHECK(roundtrip->size() == all_bytes.size());
        CHECK(std::memcmp(roundtrip->data(), all_bytes.data(), all_bytes.size()) == 0);
    }
    CHECK(!libuasset::decode_base64("Zg").has_value());
    CHECK(!libuasset::decode_base64("Zg=").has_value());
    CHECK(!libuasset::decode_base64("Zm9!").has_value());
    CHECK(!libuasset::decode_base64("Zm9v YmFy").has_value());
    CHECK(!libuasset::decode_base64("Zm9v\nymFy").has_value());
    CHECK(!libuasset::decode_base64("Z===").has_value());
    CHECK(!libuasset::decode_base64("====").has_value());
}

} // namespace

int main() {
    test_md5_rfc1321();
    test_cityhash_v11_vectors();
    test_base64_rfc4648();
    if (GFailures != 0) {
        std::cerr << GFailures << " failure(s)\n";
        return 1;
    }
    return 0;
}
