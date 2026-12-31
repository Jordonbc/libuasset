// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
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

std::size_t open_descriptor_count() {
#if defined(__linux__)
    std::size_t count = 0U;
    std::error_code error;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator("/proc/self/fd", error)) {
        (void)entry;
        ++count;
    }
    return error ? 0U : count;
#else
    return 0U;
#endif
}

void sweep_inspection_file_open(const std::string& path_text, bool mapped) {
    auto attempt_open = [&](long failure_index, bool check_baseline, long allocation_baseline,
                            std::size_t descriptor_baseline) -> SweepResult {
        uasset_package_inspection* inspection = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            inspection =
                mapped ? uasset_package_inspection_open_file_mapped(
                             path_text.c_str(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL),
                             nullptr, &error)
                       : uasset_package_inspection_open_file(
                             path_text.c_str(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL),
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
            CHECK(live_allocations() == allocation_baseline);
            CHECK(open_descriptor_count() == descriptor_baseline);
        }
        return result;
    };
    for (long failure_index = 0;; ++failure_index) {
        SweepResult warmup = attempt_open(failure_index, false, 0, 0U);
        if (warmup.escaped_exception || !(warmup.allocation_attempts > failure_index)) {
            break;
        }
    }
    const long baseline = live_allocations();
    const std::size_t descriptors = open_descriptor_count();
    sweep_allocation_failures(mapped ? "uasset_package_inspection_open_file_mapped"
                                     : "uasset_package_inspection_open_file",
                              [&](long failure_index) {
                                  return attempt_open(failure_index, true, baseline, descriptors);
                              });
}

void sweep_inspection_get_object_metadata(const uasset_package_inspection* inspection) {
    struct MetadataOutputs {
        uasset_object_metadata metadata{};
        uasset_inspection_object_resolution resolution{};
    };
    const long baseline = live_allocations();
    sweep_allocation_failures(
        "uasset_package_inspection_get_object_metadata", [&](long failure_index) {
            MetadataOutputs outputs{};
            unsigned char* raw_bytes = reinterpret_cast<unsigned char*>(&outputs);
            for (std::size_t index = 0U; index < sizeof(outputs); ++index) {
                raw_bytes[index] = 0x5AU;
            }
            const std::array<unsigned char, sizeof(MetadataOutputs)> before =
                snapshot_object_bytes(outputs);
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
                return uasset_package_inspection_get_object_metadata(
                    inspection, UASSET_OBJECT_EXPORT, 0U, "/Game/Test", &outputs.metadata,
                    &outputs.resolution, &error);
            });
            if (result.status == UASSET_OK) {
                CHECK(outputs.metadata.struct_size == sizeof(outputs.metadata));
                CHECK(outputs.resolution.struct_size == sizeof(outputs.resolution));
                uasset_string_release(&outputs.metadata.name);
                uasset_string_release(&outputs.metadata.path);
                uasset_string_release(&outputs.metadata.class_path);
                uasset_string_release(&outputs.resolution.class_name);
            } else if (!result.escaped_exception) {
                CHECK(object_bytes_equal(outputs, before));
                check_structured_internal(error);
            }
            CHECK(live_allocations() == baseline);
            return result;
        });
}

} // namespace

int main(int argc, char** argv) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const std::filesystem::path base = argc > 1 ? std::filesystem::path(argv[1])
                                                : std::filesystem::temp_directory_path() /
                                                      "libuasset_allocation_inspection_sweeps";
    const std::filesystem::path fixture_path = base.string() + ".inspection.uasset";
    {
        std::ofstream stream(fixture_path, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        CHECK(static_cast<bool>(stream));
    }
    sweep_inspection_open(bytes);
    sweep_inspection_file_open(fixture_path.string(), false);
    sweep_inspection_file_open(fixture_path.string(), true);
    std::filesystem::remove(fixture_path);
    uasset_error open_error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &open_error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        sweep_inspection_getters(inspection);
        sweep_inspection_get_object_metadata(inspection);
        uasset_package_inspection_release(inspection);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_inspection_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation inspection check(s) failed\n", GFailures);
    return 1;
}
