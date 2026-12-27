// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>

#include "format/binary_types.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kGuidWordA = 0x11223344U;
constexpr std::uint32_t kGuidWordB = 0x55667788U;
constexpr std::uint32_t kGuidWordC = 0x99AABBCCU;
constexpr std::uint32_t kGuidWordD = 0xDDEEFF00U;

void test_guid_to_string() {
    libuasset::Guid guid;
    guid.a = kGuidWordA;
    guid.b = kGuidWordB;
    guid.c = kGuidWordC;
    guid.d = kGuidWordD;

    CHECK(guid.to_string() == "11223344-5566-7788-99AA-BBCCDDEEFF00");

    libuasset::Guid zero;
    CHECK(zero.to_string() == "00000000-0000-0000-0000-000000000000");
}

} // namespace

int main() {
    test_guid_to_string();
    return GFailures == 0 ? 0 : 1;
}
