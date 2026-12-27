// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <expected>
#include <vector>

#include <rapidcheck.h>

#include "support/core/synthetic_record.h"

int main() {
    const bool passed =
        rc::check("property.synthetic_roundtrip: serialize/parse preserves payload", [] {
            const test_fixtures::SyntheticRecord record =
                *rc::gen::arbitrary<test_fixtures::SyntheticRecord>().as("record");
            const std::vector<std::uint8_t> bytes = test_fixtures::serialize(record);
            const std::expected<test_fixtures::SyntheticRecord, test_fixtures::SyntheticParseError>
                parsed = test_fixtures::parse(bytes);

            RC_ASSERT(parsed.has_value());
            RC_ASSERT(parsed->payload == record.payload);

            const std::vector<std::uint8_t> reserialized = test_fixtures::serialize(*parsed);
            RC_ASSERT(reserialized == bytes);
        });
    return passed ? 0 : 1;
}
