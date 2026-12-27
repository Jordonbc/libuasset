// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <expected>
#include <vector>

#include <rapidcheck.h>

#include "support/core/synthetic_record.h"

int main() {
    const bool passed =
        rc::check("property.synthetic_arbitrary_inputs: arbitrary bytes are handled safely", [] {
            const std::vector<std::uint8_t> bytes =
                *rc::gen::resize(128, rc::gen::arbitrary<std::vector<std::uint8_t>>()).as("bytes");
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
