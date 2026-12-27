// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>
#include <vector>

#include <rapidcheck.h>

#include "support/core/synthetic_record.h"

int main() {
    const bool passed =
        rc::check("property.synthetic_mutations: mutated valid records are handled safely", [] {
            const test_fixtures::SyntheticRecord record =
                *rc::gen::arbitrary<test_fixtures::SyntheticRecord>().as("record");
            const int kind = *rc::gen::inRange(0, 6).as("mutation kind");
            const std::size_t position = *rc::gen::inRange<std::size_t>(0, 1024).as("position");
            const std::uint8_t value = *rc::gen::arbitrary<std::uint8_t>().as("value");
            const std::size_t length = *rc::gen::inRange<std::size_t>(0, 16).as("length");

            std::vector<std::uint8_t> bytes = test_fixtures::serialize(record);
            bytes = test_fixtures::apply_mutation(std::move(bytes), kind, position, value, length);

            const std::expected<test_fixtures::SyntheticRecord, test_fixtures::SyntheticParseError>
                parsed = test_fixtures::parse(bytes);
            if (parsed.has_value()) {
                const std::vector<std::uint8_t> reserialized = test_fixtures::serialize(*parsed);
                const std::expected<test_fixtures::SyntheticRecord,
                                    test_fixtures::SyntheticParseError>
                    reparsed = test_fixtures::parse(reserialized);
                RC_ASSERT(reparsed.has_value());
                RC_ASSERT(reparsed->payload == parsed->payload);
            }
        });
    return passed ? 0 : 1;
}
