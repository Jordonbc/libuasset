// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/metadata_fixture.h"

using namespace allocation_test;

namespace {

struct ReadContext {
    const uasset_package_inspection* inspection = nullptr;
    std::uint32_t flags = 0U;
};

struct ReadOutputs {
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
};

struct RecordOutputs {
    uasset_dependency_record_info info{};
    uasset_string target_package{};
    uasset_string target_path{};
};

} // namespace

int main() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const std::uint32_t flags =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), flags | UASSET_INSPECTION_EXPORTS, nullptr, nullptr);
    if (inspection == nullptr) {
        std::fprintf(stderr, "failed to open inspection fixture\n");
        return 1;
    }
    const ReadContext context{inspection, flags};
    sweep_package_case<ReadOutputs>(
        "uasset_package_inspection_read_dependencies", context,
        [](const ReadContext& c, ReadOutputs& o, uasset_error* e) {
            return uasset_package_inspection_read_dependencies(c.inspection, c.flags, &o.snapshot,
                                                               &o.scope, e);
        },
        [&](const ReadOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.snapshot != nullptr);
                CHECK(o.scope.struct_size == sizeof(o.scope));
                CHECK(o.scope.requested_sources == flags);
                CHECK(o.scope.present_sources == flags);
                CHECK(o.scope.not_in_layout_sources == 0U);
            } else if (!r.escaped_exception) {
                CHECK(o.snapshot == nullptr);
            }
        },
        [](ReadOutputs& o) { uasset_dependency_snapshot_release(o.snapshot); });

    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    uasset_error error{};
    if (uasset_package_inspection_read_dependencies(inspection, flags, &snapshot, &scope, &error) !=
            UASSET_OK ||
        snapshot == nullptr) {
        std::fprintf(stderr, "failed to create snapshot\n");
        uasset_package_inspection_release(inspection);
        return 1;
    }
    sweep_package_case<OneString>(
        "uasset_dependency_snapshot_get_class", snapshot,
        [](const uasset_dependency_snapshot* s, OneString& o, uasset_error* e) {
            return uasset_dependency_snapshot_get_class(s, UASSET_DEPENDENCY_HARD, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
    sweep_package_case<RecordOutputs>(
        "uasset_dependency_snapshot_get_record", snapshot,
        [](const uasset_dependency_snapshot* s, RecordOutputs& o, uasset_error* e) {
            return uasset_dependency_snapshot_get_record(s, 0U, &o.info, &o.target_package,
                                                         &o.target_path, e);
        },
        [](const RecordOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                verify_string(o.target_package, r);
                verify_string(o.target_path, r);
            } else if (!r.escaped_exception) {
                CHECK(o.info.struct_size == 0U);
            }
        },
        [](RecordOutputs& o) {
            uasset_string_release(&o.target_package);
            uasset_string_release(&o.target_path);
        });
    uasset_dependency_snapshot_release(snapshot);
    uasset_package_inspection_release(inspection);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_dependency_inspection_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation dependency inspection check(s) failed\n", GFailures);
    return 1;
}
