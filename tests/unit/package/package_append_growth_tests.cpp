// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/allocation/allocation_failure_support.h"

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::size_t kAppendCount = 40U;

std::vector<std::uint8_t> make_payload(std::uint8_t seed) {
    // Small payload bytes need not be a valid object: programmatic append skips
    // the loaded-append proof.
    return std::vector<std::uint8_t>{seed, static_cast<std::uint8_t>(seed + 1U)};
}

uasset_export_info make_export_info() {
    uasset_export_info info{};
    std::memset(&info, 0, sizeof(info));
    info.class_index = 0;
    info.first_export_dependency = -1;
    return info;
}

/**
 * Verifies geometric capacity growth: repeated appends do not reserve exactly
 * size+1 on every call, so total reallocations stay logarithmic.
 */
void test_append_grows_capacity_geometrically() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::size_t reallocations = 0U;
    std::size_t previous_capacity = package->package.exports.capacity();
    for (std::size_t index = 0U; index < kAppendCount; ++index) {
        const std::vector<std::uint8_t> payload = make_payload(static_cast<std::uint8_t>(index));
        uasset_export_info info = make_export_info();
        std::uint32_t out_index = 0U;
        uasset_error error{};
        const uasset_status status = uasset_package_add_export(package.get(), &info, payload.data(),
                                                               payload.size(), &out_index, &error);
        CHECK(status == UASSET_OK);
        CHECK(out_index == static_cast<std::uint32_t>(index));
        const std::size_t capacity = package->package.exports.capacity();
        if (capacity != previous_capacity) {
            ++reallocations;
        }
        CHECK(capacity >= index + 1U);
        // Growth never shrinks capacity and never exceeds double the previous
        // capacity (except the first non-empty allocation) plus the needed fit.
        if (previous_capacity != 0U) {
            CHECK(capacity <= previous_capacity * 2U);
        }
        previous_capacity = capacity;
    }
    // log2(40) < 7; geometric growth should need far fewer than one per append.
    CHECK(reallocations <= 8U);
    CHECK(previous_capacity >= kAppendCount);
    CHECK(package->package.exports.capacity() >= kAppendCount);
    CHECK(package->package.export_payload_overrides.size() == kAppendCount);
    CHECK(package->package.depends_map.export_dependencies.size() == kAppendCount);
    CHECK(package->package.summary.export_count == static_cast<std::int32_t>(kAppendCount));
}

/**
 * Verifies a failing append under allocation injection leaves the package
 * logically unchanged (strong exception safety), including when a pre-existing
 * override slot exists at the new export index.
 */
void test_append_allocation_failure_strong_safety() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    // Seed one export and leave a pre-existing override slot.
    {
        const std::vector<std::uint8_t> payload = make_payload(0x10U);
        uasset_export_info info = make_export_info();
        std::uint32_t out_index = 0U;
        uasset_error error{};
        CHECK(uasset_package_add_export(package.get(), &info, payload.data(), payload.size(),
                                        &out_index, &error) == UASSET_OK);
        CHECK(out_index == 0U);
    }
    package->package.export_payload_overrides.resize(1U);
    package->package.export_payload_overrides[0U] = std::vector<std::uint8_t>{0xAA, 0xBB, 0xCC};
    package->package.depends_map.export_dependencies.resize(1U);
    package->package.depends_map.export_dependencies[0U] = {7};
    package->package.loaded_export_append_proofs.clear();

    const std::size_t exports_before = package->package.exports.size();
    const std::size_t overrides_before = package->package.export_payload_overrides.size();
    const std::size_t depends_before = package->package.depends_map.export_dependencies.size();
    const std::int32_t summary_count_before = package->package.summary.export_count;
    const bool modified_before = package->package.modified;
    const bool depends_present_before = package->package.depends_map.present;
    const libuasset::ExportEntry first_export_before = package->package.exports[0U];
    const std::vector<std::uint8_t> existing_override =
        *package->package.export_payload_overrides[0U];
    const std::vector<std::int32_t> existing_depends =
        package->package.depends_map.export_dependencies[0U];

    const std::vector<std::uint8_t> payload = make_payload(0x55U);
    uasset_export_info info = make_export_info();
    int successful_runs = 0;
    allocation_test::sweep_allocation_failures(
        "uasset_package_add_export strong safety", [&](long failure_index) {
            const allocation_test::SweepResult result =
                allocation_test::injected_call(failure_index, [&]() -> uasset_status {
                    std::uint32_t out_index = 0xDEADBEEFU;
                    uasset_error error{};
                    const uasset_status status = uasset_package_add_export(
                        package.get(), &info, payload.data(), payload.size(), &out_index, &error);
                    if (status == UASSET_OK) {
                        CHECK(out_index == exports_before);
                    }
                    return status;
                });
            CHECK(!result.escaped_exception);
            if (result.status == UASSET_OK) {
                ++successful_runs;
                // A successful append must be consistent.
                CHECK(package->package.exports.size() == exports_before + 1U);
                CHECK(package->package.summary.export_count ==
                      static_cast<std::int32_t>(exports_before + 1U));
                // Restore state for the next failure index sweep iteration by
                // popping the appended export (restore override slot, depends).
                package->package.exports.pop_back();
                package->package.export_payload_overrides.resize(overrides_before);
                package->package.depends_map.export_dependencies.resize(depends_before);
                package->package.summary.export_count = summary_count_before;
                package->package.modified = modified_before;
                package->package.depends_map.present = depends_present_before;
                package->package.loaded_export_append_proofs.clear();
                return result;
            }
            // Failed append must leave every logical field unchanged.
            CHECK(package->package.exports.size() == exports_before);
            CHECK(package->package.export_payload_overrides.size() == overrides_before);
            CHECK(package->package.depends_map.export_dependencies.size() == depends_before);
            CHECK(package->package.summary.export_count == summary_count_before);
            CHECK(package->package.modified == modified_before);
            CHECK(package->package.depends_map.present == depends_present_before);
            CHECK(package->package.loaded_export_append_proofs.empty());
            CHECK(package->package.exports[0U] == first_export_before);
            CHECK(package->package.export_payload_overrides[0U].has_value());
            if (package->package.export_payload_overrides[0U].has_value()) {
                CHECK(*package->package.export_payload_overrides[0U] == existing_override);
            }
            CHECK(package->package.depends_map.export_dependencies[0U] == existing_depends);
            return result;
        });
    CHECK(successful_runs > 0);
}

} // namespace

int main() {
    test_append_grows_capacity_geometrically();
    test_append_allocation_failure_strong_safety();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.package.package_append_growth\n");
        return 0;
    }
    std::fprintf(stderr, "%d package append growth check(s) failed\n", allocation_test::GFailures);
    return 1;
}
