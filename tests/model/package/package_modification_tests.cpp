// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <span>
#include <utility>
#include <vector>

#include <rapidcheck.h>
#include <rapidcheck/state.h>

#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"

namespace {

using libuasset::ExportEntry;
using libuasset::OpenOptions;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::WriteOptions;
using libuasset::WriteResult;

struct ExportState {
    std::vector<std::uint8_t> payload;
    std::int64_t script_end = 0;
};

struct PackageState {
    std::vector<ExportState> exports;
    std::uint32_t package_flags = 0;
};

struct PackageUnderTest {
    Package package;
    std::vector<std::uint8_t> bytes;

    void verify(const PackageState& expected) const {
        RC_ASSERT(package.export_count() == expected.exports.size());
        for (std::size_t index = 0; index < expected.exports.size(); ++index) {
            std::span<const std::uint8_t> payload;
            RC_ASSERT(package.get_export_payload(static_cast<std::uint32_t>(index), payload));
            RC_ASSERT(payload.size() == expected.exports[index].payload.size());
            RC_ASSERT(std::equal(payload.begin(), payload.end(),
                                 expected.exports[index].payload.begin()));
            const ExportEntry& entry = package.exports.entries()[index];
            RC_ASSERT(entry.serial_size ==
                      static_cast<std::int64_t>(expected.exports[index].payload.size()));
            RC_ASSERT(entry.has_script_offsets);
            RC_ASSERT(entry.script_serialization_start_offset == 0);
            RC_ASSERT(entry.script_serialization_end_offset == expected.exports[index].script_end);
        }
        RC_ASSERT(package.summary.package_flags == expected.package_flags);
    }

    void serialize_reopen_verify(const PackageState& expected) {
        WriteOptions write_options;
        write_options.verify_after_write = true;
        write_options.verify_saved_hash = true;
        ValueResult<WriteResult> written = libuasset::serialize_package(package, write_options);
        RC_ASSERT(written.has_value());
        bytes = std::move(written->bytes);

        OpenOptions open_options;
        open_options.verify_saved_hash = true;
        open_options.source_name = "model-roundtrip";
        ValueResult<Package> reopened = libuasset::load_package_from_memory(bytes, open_options);
        RC_ASSERT(reopened.has_value());
        package = std::move(*reopened);
        verify(expected);
    }
};

bool initialize_package(PackageState& model, PackageUnderTest& sut) {
    sut.bytes = test_fixtures::build_f6_base_package();
    OpenOptions open_options;
    open_options.verify_saved_hash = false;
    open_options.source_name = "f6-base";
    ValueResult<Package> loaded = libuasset::load_package_from_memory(sut.bytes, open_options);
    if (!loaded) {
        return false;
    }
    sut.package = std::move(*loaded);
    if (sut.package.export_count() != 1) {
        return false;
    }
    std::span<const std::uint8_t> payload;
    if (!sut.package.get_export_payload(0, payload)) {
        return false;
    }
    ExportState export_state;
    export_state.payload.assign(payload.begin(), payload.end());
    export_state.script_end = sut.package.exports.entries()[0].script_serialization_end_offset;
    model.exports.push_back(std::move(export_state));
    model.package_flags = sut.package.summary.package_flags;
    return true;
}

std::vector<std::uint8_t> generate_payload() {
    std::vector<std::uint8_t> payload =
        *rc::gen::resize(63, rc::gen::arbitrary<std::vector<std::uint8_t>>()).as("payload");
    if (payload.size() > 63) {
        payload.resize(63);
    }
    return payload;
}

std::int64_t generate_script_end(std::size_t payload_size) {
    const bool use_end = *rc::gen::arbitrary<bool>().as("use script end");
    return use_end ? static_cast<std::int64_t>(payload_size) : 0;
}

std::uint32_t generate_flags() {
    const std::uint32_t optional_mask =
        libuasset::package_flags::kClientOptional | libuasset::package_flags::kServerSideOnly |
        libuasset::package_flags::kCompiledIn | libuasset::package_flags::kEditorOnly |
        libuasset::package_flags::kDeveloper | libuasset::package_flags::kContainsNoAsset |
        libuasset::package_flags::kNotExternallyReferenceable |
        libuasset::package_flags::kContainsMapData |
        libuasset::package_flags::kRequiresLocalizationGather |
        libuasset::package_flags::kContainsScript;
    const std::uint32_t random_bits = *rc::gen::arbitrary<std::uint32_t>().as("package flags");
    return libuasset::package_flags::kContainsMap | (random_bits & optional_mask);
}

template <class Sut> struct SetExportPayload : rc::state::Command<PackageState, Sut> {
    std::uint32_t export_index = 0;
    std::vector<std::uint8_t> payload;
    std::int64_t script_end = 0;

    SetExportPayload()
        : export_index(0), payload(generate_payload()),
          script_end(generate_script_end(payload.size())) {}

    void apply(PackageState& model) const override {
        model.exports[export_index].payload = payload;
        model.exports[export_index].script_end = script_end;
    }

    void run(const PackageState& s0, Sut& sut) const override {
        const PackageState expected = this->nextState(s0);
        const Status status = sut.package.set_export_payload(export_index, payload, 0, script_end);
        RC_ASSERT(status.has_value());
        sut.serialize_reopen_verify(expected);
    }

    void show(std::ostream& out) const override {
        out << "SetExportPayload(index=" << export_index << ", size=" << payload.size()
            << ", script_end=" << script_end << ")";
    }
};

template <class Sut> struct SetPackageFlags : rc::state::Command<PackageState, Sut> {
    std::uint32_t flags = 0;

    SetPackageFlags() : flags(generate_flags()) {}

    void apply(PackageState& model) const override {
        model.package_flags = flags;
    }

    void run(const PackageState& s0, Sut& sut) const override {
        const PackageState expected = this->nextState(s0);
        const Status status = sut.package.set_package_flags(flags);
        RC_ASSERT(status.has_value());
        sut.serialize_reopen_verify(expected);
    }

    void show(std::ostream& out) const override {
        out << "SetPackageFlags(flags=" << flags << ")";
    }
};

} // namespace

int main() {
    const bool passed = rc::check(
        "model.package_modification: export edits and flag changes persist across writes", [] {
            PackageState model;
            PackageUnderTest sut;
            RC_ASSERT(initialize_package(model, sut));
            rc::state::check(
                model, sut,
                rc::state::gen::execOneOfWithArgs<SetExportPayload<PackageUnderTest>,
                                                  SetPackageFlags<PackageUnderTest>>());
        });
    return passed ? 0 : 1;
}
