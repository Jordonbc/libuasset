// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdint>
#include <vector>

#include <rapidcheck.h>

#include "package/package.h"
#include "package/package_comparison.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"

namespace {

using libuasset::ComparisonProfile;
using libuasset::OpenOptions;
using libuasset::Package;
using libuasset::WriteOptions;
using libuasset::WriteResult;

struct PayloadEditModel {
    std::vector<std::uint8_t> base_payload;
    std::vector<std::uint8_t> edited_payload;
};

PayloadEditModel generate_edit() {
    PayloadEditModel model;
    model.base_payload = test_fixtures::build_f6_payload_hi();
    const bool same = *rc::gen::arbitrary<bool>().as("same payload");
    if (same) {
        model.edited_payload = model.base_payload;
    } else {
        model.edited_payload = model.base_payload;
        const std::size_t index = static_cast<std::size_t>(
            *rc::gen::inRange<std::size_t>(0U, model.edited_payload.size()).as("edit index"));
        model.edited_payload[index] = static_cast<std::uint8_t>(
            model.edited_payload[index] ^ *rc::gen::inRange(1U, 256U).as("xor mask"));
    }
    return model;
}

} // namespace

int main() {
    const bool passed = rc::check("semantic comparison distinguishes payload mutations", []() {
        const PayloadEditModel model = generate_edit();
        OpenOptions open_options;
        open_options.verify_saved_hash = false;
        const libuasset::ValueResult<libuasset::Package> base = libuasset::load_package_from_memory(
            test_fixtures::build_f6_base_package(), open_options);
        RC_ASSERT(base.has_value());
        if (!base) {
            return;
        }
        Package edited = *base;
        RC_ASSERT(edited.set_export_payload(0U, model.edited_payload, 0, 41).has_value());

        const libuasset::ValueResult<libuasset::ComparisonResult> result =
            libuasset::compare_packages(*base, edited, ComparisonProfile::content);
        RC_ASSERT(result.has_value());
        if (!result) {
            return;
        }
        const bool equal_payloads = model.base_payload == model.edited_payload;
        RC_ASSERT(result->semantic_equal == equal_payloads);
        RC_ASSERT(!result->byte_identical);
        if (!equal_payloads) {
            RC_ASSERT(!result->differences.empty());
        }

        WriteOptions write_options;
        write_options.verify_after_write = true;
        write_options.verify_saved_hash = true;
        const libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(edited, write_options);
        RC_ASSERT(written.has_value());
        if (!written) {
            return;
        }
        const libuasset::ValueResult<libuasset::Package> reopened =
            libuasset::load_package_from_memory(written->bytes, open_options);
        RC_ASSERT(reopened.has_value());
        if (reopened) {
            const libuasset::ValueResult<libuasset::ComparisonResult> roundtrip =
                libuasset::compare_packages(edited, *reopened, ComparisonProfile::content);
            RC_ASSERT(roundtrip.has_value());
            RC_ASSERT(roundtrip && roundtrip->semantic_equal);
        }
    });
    return passed ? 0 : 1;
}
