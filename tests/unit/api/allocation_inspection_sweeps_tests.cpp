// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>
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

void sweep_inspection_open(const std::vector<std::uint8_t>& bytes) {
    auto attempt_open = [&](long failure_index, bool check_baseline, long baseline) -> SweepResult {
        uasset_package_inspection* inspection = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            inspection = uasset_package_inspection_open_memory(
                bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL),
                nullptr, &error);
            return inspection != nullptr ? UASSET_OK : error.code;
        });
        if (result.status == UASSET_OK) {
            CHECK(inspection != nullptr);
            uasset_package_inspection_release(inspection);
        } else if (!result.escaped_exception) {
            CHECK(inspection == nullptr);
            check_structured_internal(error);
        }
        if (check_baseline) {
            CHECK(live_allocations() == baseline);
        }
        return result;
    };
    /* Warm process-level lazy allocations on first error paths before measuring. */
    for (long failure_index = 0;; ++failure_index) {
        SweepResult warmup = attempt_open(failure_index, false, 0);
        if (warmup.escaped_exception || !(warmup.allocation_attempts > failure_index)) {
            break;
        }
        if (warmup.status == UASSET_OK) {
            continue;
        }
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_inspection_open_memory", [&](long failure_index) {
        return attempt_open(failure_index, true, baseline);
    });
}

void sweep_inspection_getters(const uasset_package_inspection* inspection) {
    struct SummaryOutputs {
        uasset_package_inspection_summary summary{};
    };
    sweep_package_case<SummaryOutputs>(
        "uasset_package_inspection_get_summary", inspection,
        [](const uasset_package_inspection* i, SummaryOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_summary(i, &o.summary, e);
        },
        [](const SummaryOutputs&, const SweepResult&) {}, [](SummaryOutputs&) {});

    sweep_package_case<OneString>(
        "uasset_package_inspection_get_package_name", inspection,
        [](const uasset_package_inspection* i, OneString& o, uasset_error* e) {
            return uasset_package_inspection_get_package_name(i, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_package_inspection_get_name", inspection,
        [](const uasset_package_inspection* i, OneString& o, uasset_error* e) {
            return uasset_package_inspection_get_name(i, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    struct ImportOutputs {
        uasset_import_info info{};
    };
    sweep_package_case<ImportOutputs>(
        "uasset_package_inspection_get_import", inspection,
        [](const uasset_package_inspection* i, ImportOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_import(i, 0U, &o.info, e);
        },
        [](const ImportOutputs&, const SweepResult&) {}, [](ImportOutputs&) {});

    struct ExportOutputs {
        uasset_export_info info{};
    };
    sweep_package_case<ExportOutputs>(
        "uasset_package_inspection_get_export", inspection,
        [](const uasset_package_inspection* i, ExportOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_export(i, 0U, &o.info, e);
        },
        [](const ExportOutputs&, const SweepResult&) {}, [](ExportOutputs&) {});

    struct MetadataObjectOutputs {
        uasset_string path{};
        uint32_t tag_count = 0U;
    };
    sweep_package_case<MetadataObjectOutputs>(
        "uasset_package_inspection_get_metadata_object", inspection,
        [](const uasset_package_inspection* i, MetadataObjectOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_metadata_object(i, 0U, &o.path, &o.tag_count, e);
        },
        [](const MetadataObjectOutputs& o, const SweepResult& r) { verify_string(o.path, r); },
        [](MetadataObjectOutputs& o) { uasset_string_release(&o.path); });

    sweep_package_case<TwoStrings>(
        "uasset_package_inspection_get_metadata_object_tag", inspection,
        [](const uasset_package_inspection* i, TwoStrings& o, uasset_error* e) {
            return uasset_package_inspection_get_metadata_object_tag(i, 0U, 0U, &o.first, &o.second,
                                                                     e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    sweep_package_case<TwoStrings>(
        "uasset_package_inspection_get_metadata_root", inspection,
        [](const uasset_package_inspection* i, TwoStrings& o, uasset_error* e) {
            return uasset_package_inspection_get_metadata_root(i, 0U, &o.first, &o.second, e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    struct ThumbnailOutputs {
        uasset_thumbnail_info info{};
        uasset_string first{};
        uasset_string second{};
    };
    sweep_package_case<ThumbnailOutputs>(
        "uasset_package_inspection_get_thumbnail", inspection,
        [](const uasset_package_inspection* i, ThumbnailOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_thumbnail(i, 0U, &o.info, &o.first, &o.second, e);
        },
        [](const ThumbnailOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        [](ThumbnailOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
        });

    struct WorldTileOutputs {
        uasset_world_tile_info info{};
        uasset_string first{};
        uasset_string second{};
    };
    sweep_package_case<WorldTileOutputs>(
        "uasset_package_inspection_world_tile_info", inspection,
        [](const uasset_package_inspection* i, WorldTileOutputs& o, uasset_error* e) {
            return uasset_package_inspection_world_tile_info(i, &o.info, &o.first, &o.second, e);
        },
        [](const WorldTileOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        [](WorldTileOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
        });

    struct RegistryObjectOutputs {
        uasset_string path{};
        uasset_string class_name{};
        uint32_t tag_count = 0U;
    };
    sweep_package_case<RegistryObjectOutputs>(
        "uasset_package_inspection_get_asset_registry_object", inspection,
        [](const uasset_package_inspection* i, RegistryObjectOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_asset_registry_object(
                i, 0U, &o.path, &o.class_name, &o.tag_count, e);
        },
        [](const RegistryObjectOutputs& o, const SweepResult& r) {
            verify_string(o.path, r);
            verify_string(o.class_name, r);
        },
        [](RegistryObjectOutputs& o) {
            uasset_string_release(&o.path);
            uasset_string_release(&o.class_name);
        });

    sweep_package_case<TwoStrings>(
        "uasset_package_inspection_get_asset_registry_tag", inspection,
        [](const uasset_package_inspection* i, TwoStrings& o, uasset_error* e) {
            return uasset_package_inspection_get_asset_registry_tag(i, 0U, 0U, &o.first, &o.second,
                                                                    e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    struct TrailerOutputs {
        uasset_trailer_info info{};
    };
    sweep_package_case<TrailerOutputs>(
        "uasset_package_inspection_trailer_info", inspection,
        [](const uasset_package_inspection* i, TrailerOutputs& o, uasset_error* e) {
            return uasset_package_inspection_trailer_info(i, &o.info, e);
        },
        [](const TrailerOutputs&, const SweepResult&) {}, [](TrailerOutputs&) {});
}

} // namespace

int main() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    sweep_inspection_open(bytes);
    uasset_error open_error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &open_error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        sweep_inspection_getters(inspection);
        uasset_package_inspection_release(inspection);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_inspection_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation inspection check(s) failed\n", GFailures);
    return 1;
}
