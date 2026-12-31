// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <string>
#include <vector>

#include "format/binary_io.h"
#include "support/allocation/allocation_failure_support.h"

namespace {

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU));
    }
}

void check_malformed(bool had_value, const libuasset::Error& error) {
    CHECK(!had_value);
    CHECK(error.category == libuasset::ErrorCategory::malformed_structure);
    CHECK(error.message.find("Truncated input") != std::string::npos);
}

void test_truncated_fstring() {
    for (const std::size_t body : {2U, 0U}) {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1 << 20);
        for (std::size_t index = 0U; index < body; ++index) {
            bytes.push_back('A');
        }
        libuasset::BinaryReader reader(bytes);
        libuasset::ParseLimits limits;
        const libuasset::ValueResult<libuasset::FString> parsed = reader.read_fstring(limits);
        if (parsed) {
            CHECK(false);
        } else {
            check_malformed(false, parsed.error());
        }
        const auto run = [&](long failure_index) {
            return allocation_test::injected_call(failure_index, [&]() -> uasset_status {
                libuasset::BinaryReader allocation_reader(bytes);
                libuasset::ValueResult<libuasset::FString> value =
                    allocation_reader.read_fstring(limits);
                if (value) {
                    return UASSET_ERROR_INTERNAL;
                }
                check_malformed(false, value.error());
                return UASSET_OK;
            });
        };
        const allocation_test::SweepResult baseline = run(-1);
        CHECK(baseline.status == UASSET_OK);
        const allocation_test::SweepResult no_extra = run(baseline.allocation_attempts);
        CHECK(!no_extra.escaped_exception);
        CHECK(no_extra.status == UASSET_OK);
        CHECK(no_extra.allocation_attempts == baseline.allocation_attempts);
    }
}

void test_truncated_compact_string() {
    for (const std::size_t body : {2U, 0U}) {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1 << 20);
        for (std::size_t index = 0U; index < body; ++index) {
            bytes.push_back('A');
        }
        libuasset::BinaryReader reader(bytes);
        libuasset::ParseLimits limits;
        const libuasset::ValueResult<std::string> parsed = reader.read_compact_bytes(limits);
        if (parsed) {
            CHECK(false);
        } else {
            check_malformed(false, parsed.error());
        }
        const auto run = [&](long failure_index) {
            return allocation_test::injected_call(failure_index, [&]() -> uasset_status {
                libuasset::BinaryReader allocation_reader(bytes);
                libuasset::ValueResult<std::string> value =
                    allocation_reader.read_compact_bytes(limits);
                if (value) {
                    return UASSET_ERROR_INTERNAL;
                }
                check_malformed(false, value.error());
                return UASSET_OK;
            });
        };
        const allocation_test::SweepResult baseline = run(-1);
        CHECK(baseline.status == UASSET_OK);
        const allocation_test::SweepResult no_extra = run(baseline.allocation_attempts);
        CHECK(!no_extra.escaped_exception);
        CHECK(no_extra.status == UASSET_OK);
        CHECK(no_extra.allocation_attempts == baseline.allocation_attempts);
    }
}

} // namespace

int main() {
    test_truncated_fstring();
    test_truncated_compact_string();
    if (allocation_test::GFailures == 0) {
        return 0;
    }
    return 1;
}
