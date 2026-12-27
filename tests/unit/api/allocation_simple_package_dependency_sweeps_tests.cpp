// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"

using namespace allocation_test;

namespace {

struct DependencySnapshotOutputs {
    uasset_dependency_snapshot* snapshot = nullptr;
};

uasset_dependency_snapshot* read_snapshot(const uasset_package* package) {
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_error error{};
    if (uasset_package_read_dependencies(package, &snapshot, &error) != UASSET_OK) {
        return nullptr;
    }
    return snapshot;
}

void sweep_dependency_read(const uasset_package* package) {
    sweep_package_case<DependencySnapshotOutputs>(
        "uasset_package_read_dependencies", package,
        [](const uasset_package* p, DependencySnapshotOutputs& o, uasset_error* e) {
            return uasset_package_read_dependencies(p, &o.snapshot, e);
        },
        [](const DependencySnapshotOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.snapshot != nullptr);
                CHECK(uasset_dependency_snapshot_count(o.snapshot,
                                                       UASSET_DEPENDENCY_CATEGORY_HARD) > 0U);
            } else if (!r.escaped_exception) {
                CHECK(o.snapshot == nullptr);
            }
        },
        [](DependencySnapshotOutputs& o) { uasset_dependency_snapshot_release(o.snapshot); });
}

void sweep_dependency_accessors(const uasset_package* package) {
    CHECK(uasset_dependency_snapshot_count(nullptr, UASSET_DEPENDENCY_CATEGORY_HARD) == 0U);
    uasset_dependency_snapshot* snapshot = read_snapshot(package);
    CHECK(snapshot != nullptr);
    if (snapshot == nullptr) {
        return;
    }
    check_zero_allocations("uasset_dependency_snapshot_count", [&]() -> uasset_status {
        (void)uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD);
        return UASSET_OK;
    });
    check_zero_allocations("uasset_dependency_snapshot_release", [&]() -> uasset_status {
        uasset_dependency_snapshot_release(nullptr);
        return UASSET_OK;
    });
    const std::uint32_t hard_count =
        uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD);
    CHECK(hard_count > 0U);
    if (hard_count == 0U) {
        uasset_dependency_snapshot_release(snapshot);
        return;
    }
    sweep_package_case<OneString>(
        "uasset_dependency_snapshot_get", snapshot,
        [](const uasset_dependency_snapshot* s, OneString& o, uasset_error* e) {
            return uasset_dependency_snapshot_get(s, UASSET_DEPENDENCY_CATEGORY_HARD, 0U, &o.value,
                                                  e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
    uasset_dependency_snapshot_release(snapshot);
}

} // namespace

int main() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* warmup =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
    uasset_package_release(warmup);
    const long baseline = live_allocations();
    long open_attempts = 0;
    uasset_package* package = nullptr;
    begin_injection(kFailureDisabled);
    try {
        package = uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
        open_attempts = GAllocationAttempts.load(std::memory_order_relaxed);
    } catch (...) {
        end_injection();
        return 1;
    }
    end_injection();
    CHECK(open_attempts >= 1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return 1;
    }
    sweep_dependency_read(package);
    sweep_dependency_accessors(package);
    uasset_package_release(package);
    CHECK(live_allocations() == baseline);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_simple_package_dependency_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d simple package dependency allocation sweep check(s) failed\n",
                 GFailures);
    return 1;
}
