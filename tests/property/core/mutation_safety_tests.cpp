// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include <rapidcheck.h>

#include "core/parse_limits.h"
#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"

namespace {

using libuasset::OpenOptions;
using libuasset::Package;
using libuasset::ParseLimits;
using libuasset::ValueResult;
using libuasset::WriteOptions;
using libuasset::WriteResult;

ParseLimits reduced_limits() {
    ParseLimits limits;
    limits.max_string_characters = 64;
    limits.max_name_characters = 32;
    limits.max_type_tree_nodes = 32;
    limits.max_nesting_depth = 8;
    limits.max_container_elements = 64;
    limits.max_section_entries = 64;
    limits.max_metadata_entries = 16;
    return limits;
}

std::vector<std::uint8_t> apply_mutation(std::vector<std::uint8_t> bytes, int kind,
                                         std::size_t position, std::uint8_t value,
                                         std::size_t length) {
    switch (kind) {
    case 0: { // Flip a bit.
        if (bytes.empty()) {
            bytes.push_back(value);
        } else {
            const std::size_t index = position % bytes.size();
            bytes[index] = static_cast<std::uint8_t>(bytes[index] ^ (1U << (value % 8U)));
        }
        break;
    }
    case 1: { // Replace a byte.
        if (bytes.empty()) {
            bytes.push_back(value);
        } else {
            bytes[position % bytes.size()] = value;
        }
        break;
    }
    case 2: { // Insert a byte.
        const std::size_t index = position % (bytes.size() + 1);
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(index), value);
        break;
    }
    case 3: { // Erase a byte.
        if (!bytes.empty()) {
            bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(position % bytes.size()));
        }
        break;
    }
    case 4: { // Truncate.
        const std::size_t new_size = position % (bytes.size() + 1);
        bytes.resize(new_size);
        break;
    }
    default: { // Append bounded garbage bytes.
        const std::size_t count = (length % 8) + 1;
        for (std::size_t index = 0; index < count; ++index) {
            bytes.push_back(static_cast<std::uint8_t>(value + index));
        }
        break;
    }
    }
    return bytes;
}

void verify_mutated_roundtrip(const Package& loaded) {
    WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.verify_saved_hash = true;
    ValueResult<WriteResult> written = libuasset::serialize_package(loaded, write_options);
    if (!written) {
        RC_ASSERT(!written.error().message.empty());
        return;
    }

    OpenOptions reopen_options;
    reopen_options.verify_saved_hash = true;
    reopen_options.limits = reduced_limits();
    reopen_options.source_name = "reserialized-mutated";
    ValueResult<Package> reopened =
        libuasset::load_package_from_memory(written->bytes, reopen_options);
    RC_ASSERT(reopened.has_value());
    RC_ASSERT(reopened->name_count() == loaded.name_count());
    RC_ASSERT(reopened->import_count() == loaded.import_count());
    RC_ASSERT(reopened->export_count() == loaded.export_count());
    // Writers clear transient flag bits per Specification 03 section 6, so
    // compare the effective (non-transient) flags across the round-trip.
    RC_ASSERT(reopened->summary.effective_package_flags() ==
              loaded.summary.effective_package_flags());

    for (std::size_t index = 0; index < loaded.export_count(); ++index) {
        std::span<const std::uint8_t> before_payload;
        std::span<const std::uint8_t> after_payload;
        const bool before_ok =
            loaded.get_export_payload(static_cast<std::uint32_t>(index), before_payload);
        const bool after_ok =
            reopened->get_export_payload(static_cast<std::uint32_t>(index), after_payload);
        RC_ASSERT(before_ok == after_ok);
        if (before_ok && after_ok) {
            RC_ASSERT(before_payload.size() == after_payload.size());
            RC_ASSERT(
                std::equal(before_payload.begin(), before_payload.end(), after_payload.begin()));
        }
    }
}

} // namespace

int main() {
    const bool passed = rc::check(
        "property.package_mutations: mutated and random bytes never crash the loader", [] {
            const bool use_f6 = *rc::gen::arbitrary<bool>().as("use f6 base");
            std::vector<std::uint8_t> bytes =
                use_f6 ? test_fixtures::build_f6_base_package() : test_fixtures::build_f1_package();
            const int kind = *rc::gen::inRange(0, 6).as("mutation kind");
            const std::size_t position =
                *rc::gen::inRange<std::size_t>(0, 2048).as("mutation position");
            const std::uint8_t value = *rc::gen::arbitrary<std::uint8_t>().as("mutation value");
            const std::size_t length = *rc::gen::inRange<std::size_t>(0, 16).as("mutation length");
            bytes = apply_mutation(std::move(bytes), kind, position, value, length);

            OpenOptions open_options;
            open_options.verify_saved_hash = *rc::gen::arbitrary<bool>().as("verify saved hash");
            open_options.limits = reduced_limits();
            open_options.source_name = "mutated-golden";
            ValueResult<Package> loaded = libuasset::load_package_from_memory(bytes, open_options);
            if (loaded) {
                RC_ASSERT(loaded->loaded_from_source);
                verify_mutated_roundtrip(*loaded);
            }

            std::vector<std::uint8_t> random_bytes =
                *rc::gen::resize(512, rc::gen::arbitrary<std::vector<std::uint8_t>>())
                     .as("random bytes");
            if (random_bytes.size() > 512) {
                random_bytes.resize(512);
            }
            OpenOptions random_options;
            random_options.verify_saved_hash =
                *rc::gen::arbitrary<bool>().as("random verify saved hash");
            random_options.limits = reduced_limits();
            random_options.source_name = "random-bytes";
            ValueResult<Package> random_package =
                libuasset::load_package_from_memory(random_bytes, random_options);
            if (random_package) {
                RC_ASSERT(random_package->loaded_from_source);
                RC_ASSERT(random_package->original_bytes.size() == random_bytes.size());
            }
        });
    return passed ? 0 : 1;
}
