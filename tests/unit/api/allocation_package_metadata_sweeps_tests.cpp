// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/package/trailer_fixtures.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongAdditionalPackage =
    "/Game/AllocationFailure/AdditionalPackageWithLongName";
constexpr const char* kActorMetadataValue = "AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw==";
constexpr const char* kActorMetadataClass = "/Script/Engine.Actor";
constexpr const char* kActorMetadataClassName = "ActorMetaDataClass";
constexpr const char* kActorMetadataName = "ActorMetaData";
constexpr std::size_t kUnknownPackageBytes = 68U;
constexpr std::size_t kTrailerLocalRawSize = 2U;
constexpr std::uint8_t kTrailerLocalSeed = 0x10U;
constexpr std::uint32_t kTrailerVersion = 2U;

/** Parses ASCII fixture text into an FString. */
bool set_fstring(libuasset::FString& out, const char* text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed) {
        return false;
    }
    out = std::move(*parsed);
    return true;
}

/** Sweeps metadata query exports over the metadata-rich fixture. */
void test_metadata_getter_sweeps(uasset_package* package) {
    libuasset::FString additional;
    CHECK(set_fstring(additional, kLongAdditionalPackage));
    package->package.summary.additional_packages_to_cook.push_back(std::move(additional));
    const std::uint32_t additional_index = static_cast<std::uint32_t>(
        package->package.summary.additional_packages_to_cook.size() - 1U);
    sweep_package_case<OneString>(
        "uasset_package_get_additional_package", package,
        [additional_index](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_additional_package(p, additional_index, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    struct AlignmentSpanOutputs {
        uasset_alignment_span_info info{};
    };
    CHECK(uasset_package_alignment_span_count(package) > 0U);
    sweep_package_case<AlignmentSpanOutputs>(
        "uasset_package_get_alignment_span", package,
        [](uasset_package* p, AlignmentSpanOutputs& o, uasset_error* e) {
            return uasset_package_get_alignment_span(p, 0U, &o.info, e);
        },
        [](const AlignmentSpanOutputs&, const SweepResult&) {}, [](AlignmentSpanOutputs&) {});

    struct AlignmentReportOutputs {
        uasset_alignment_report_info info{};
    };
    sweep_package_case<AlignmentReportOutputs>(
        "uasset_package_get_alignment_report", package,
        [](uasset_package* p, AlignmentReportOutputs& o, uasset_error* e) {
            return uasset_package_get_alignment_report(p, &o.info, e);
        },
        [](const AlignmentReportOutputs&, const SweepResult&) {}, [](AlignmentReportOutputs&) {});

    CHECK(uasset_package_dependency_count(package, UASSET_DEPENDENCY_HARD) > 0U);
    sweep_package_case<OneString>(
        "uasset_package_get_dependency", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_dependency(p, UASSET_DEPENDENCY_HARD, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    libuasset::ExportEntry& edge_source_export = package->package.exports.entries()[0];
    edge_source_export.first_export_dependency = 0;
    edge_source_export.serialization_before_serialization_dependencies = 1;
    CHECK(uasset_package_dependency_edge_count(package) > 0U);
    struct DependencyEdgeOutputs {
        uasset_dependency_edge_info info{};
        uasset_string target{};
    };
    sweep_package_case<DependencyEdgeOutputs>(
        "uasset_package_get_dependency_edge", package,
        [](uasset_package* p, DependencyEdgeOutputs& o, uasset_error* e) {
            return uasset_package_get_dependency_edge(p, 0U, &o.info, &o.target, e);
        },
        [](const DependencyEdgeOutputs& o, const SweepResult& r) { verify_string(o.target, r); },
        [](DependencyEdgeOutputs& o) { uasset_string_release(&o.target); });

    CHECK(uasset_package_gatherable_text_count(package) > 0U);
    struct GatherableEntryOutputs {
        uasset_gatherable_text_info info{};
        uasset_string names{}; // namespace
        uasset_string source{};
    };
    sweep_package_case<GatherableEntryOutputs>(
        "uasset_package_get_gatherable_text_entry", package,
        [](uasset_package* p, GatherableEntryOutputs& o, uasset_error* e) {
            return uasset_package_get_gatherable_text_entry(p, 0U, &o.info, &o.names, &o.source, e);
        },
        [](const GatherableEntryOutputs& o, const SweepResult& r) {
            verify_string(o.names, r);
            verify_string(o.source, r);
        },
        [](GatherableEntryOutputs& o) {
            uasset_string_release(&o.names);
            uasset_string_release(&o.source);
        });

    struct GatherableContextOutputs {
        uasset_gatherable_text_context_info info{};
        uasset_string key{};
        uasset_string site{};
        uasset_string notes{};
    };
    sweep_package_case<GatherableContextOutputs>(
        "uasset_package_get_gatherable_text_context", package,
        [](uasset_package* p, GatherableContextOutputs& o, uasset_error* e) {
            return uasset_package_get_gatherable_text_context(p, 0U, 0U, &o.info, &o.key, &o.site,
                                                              &o.notes, e);
        },
        [](const GatherableContextOutputs& o, const SweepResult& r) {
            verify_string(o.key, r);
            verify_string(o.site, r);
            verify_string(o.notes, r);
        },
        [](GatherableContextOutputs& o) {
            uasset_string_release(&o.key);
            uasset_string_release(&o.site);
            uasset_string_release(&o.notes);
        });

    struct LocMetadataOutputs {
        uasset_loc_metadata_value_info info{};
        uasset_string key{};
        uasset_string text{};
    };
    sweep_package_case<LocMetadataOutputs>(
        "uasset_package_get_gatherable_text_metadata", package,
        [](uasset_package* p, LocMetadataOutputs& o, uasset_error* e) {
            return uasset_package_get_gatherable_text_metadata(
                p, 0U, 0U, UASSET_LOC_METADATA_SOURCE, nullptr, 0U, &o.info, &o.key, &o.text, e);
        },
        [](const LocMetadataOutputs& o, const SweepResult& r) {
            verify_string(o.key, r);
            verify_string(o.text, r);
        },
        [](LocMetadataOutputs& o) {
            uasset_string_release(&o.key);
            uasset_string_release(&o.text);
        });

    CHECK(uasset_package_import_type_hierarchy_count(package) > 0U);
    sweep_package_case<FourStrings>(
        "uasset_package_get_import_type_resource", package,
        [](uasset_package* p, FourStrings& o, uasset_error* e) {
            return uasset_package_get_import_type_resource(p, 0U, 0U, &o.first, &o.second, &o.third,
                                                           &o.fourth, e);
        },
        [](const FourStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
            verify_string(o.third, r);
            verify_string(o.fourth, r);
        },
        cleanup_four);

    struct NameDiagnosticsOutputs {
        uasset_name_table_diagnostics_info info{};
    };
    sweep_package_case<NameDiagnosticsOutputs>(
        "uasset_package_get_name_table_diagnostics", package,
        [](uasset_package* p, NameDiagnosticsOutputs& o, uasset_error* e) {
            return uasset_package_get_name_table_diagnostics(p, &o.info, e);
        },
        [](const NameDiagnosticsOutputs&, const SweepResult&) {}, [](NameDiagnosticsOutputs&) {});

    struct NameEntryDiagnosticsOutputs {
        uasset_name_table_entry_diagnostics_info info{};
    };
    sweep_package_case<NameEntryDiagnosticsOutputs>(
        "uasset_package_get_name_table_entry_diagnostics", package,
        [](uasset_package* p, NameEntryDiagnosticsOutputs& o, uasset_error* e) {
            return uasset_package_get_name_table_entry_diagnostics(p, 0U, &o.info, e);
        },
        [](const NameEntryDiagnosticsOutputs&, const SweepResult&) {},
        [](NameEntryDiagnosticsOutputs&) {});

    package->package.diagnostics.info("Allocation sweep diagnostic", "allocation-sweep");
    CHECK(uasset_package_diagnostic_count(package) > 0U);
    struct DiagnosticOutputs {
        uasset_severity severity = UASSET_SEVERITY_ERROR;
        uasset_string message{};
    };
    sweep_package_case<DiagnosticOutputs>(
        "uasset_package_get_diagnostic", package,
        [](uasset_package* p, DiagnosticOutputs& o, uasset_error* e) {
            return uasset_package_get_diagnostic(p, 0U, &o.severity, &o.message, e);
        },
        [](const DiagnosticOutputs& o, const SweepResult& r) { verify_string(o.message, r); },
        [](DiagnosticOutputs& o) { uasset_string_release(&o.message); });
}

/** Sweeps actor registry metadata extraction and discovery exports. */
void test_actor_metadata_sweeps(uasset_package* package) {
    libuasset::RegistryObjectEntry& object = package->package.asset_registry.objects[0];
    object.tags.clear();
    object.tags.resize(2U);
    CHECK(set_fstring(object.tags[0].key, kActorMetadataClassName));
    CHECK(set_fstring(object.tags[0].value, kActorMetadataClass));
    CHECK(set_fstring(object.tags[1].key, kActorMetadataName));
    CHECK(set_fstring(object.tags[1].value, kActorMetadataValue));
    package->package.asset_registry.present = true;

    struct MetadataOutputs {
        uasset_string class_path{};
        uasset_actor_metadata* metadata = nullptr;
    };
    sweep_package_case<MetadataOutputs>(
        "uasset_package_get_actor_registry_metadata", package,
        [](uasset_package* p, MetadataOutputs& o, uasset_error* e) {
            return uasset_package_get_actor_registry_metadata(p, 0U, &o.class_path, &o.metadata, e);
        },
        [](const MetadataOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.class_path.data != nullptr);
                CHECK(o.metadata != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.class_path.data == nullptr);
                CHECK(o.metadata == nullptr);
            }
        },
        [](MetadataOutputs& o) {
            uasset_string_release(&o.class_path);
            if (o.metadata != nullptr) {
                uasset_actor_metadata_release(o.metadata);
            }
        });

    struct FindOutputs {
        uint8_t found = 0U;
        uint32_t index = 77U;
        uasset_string class_path{};
        uasset_actor_metadata* metadata = nullptr;
    };
    sweep_package_case<FindOutputs>(
        "uasset_package_find_actor_registry_metadata", package,
        [](uasset_package* p, FindOutputs& o, uasset_error* e) {
            return uasset_package_find_actor_registry_metadata(p, &o.found, &o.index, &o.class_path,
                                                               &o.metadata, e);
        },
        [](const FindOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.found == 1U);
                CHECK(o.class_path.data != nullptr);
                CHECK(o.metadata != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.found == 0U && o.index == 77U);
                CHECK(o.class_path.data == nullptr);
                CHECK(o.metadata == nullptr);
            }
        },
        [](FindOutputs& o) {
            uasset_string_release(&o.class_path);
            if (o.metadata != nullptr) {
                uasset_actor_metadata_release(o.metadata);
            }
        });

    struct DiscoveryOutputs {
        uasset_actor_registry_discovery* discovery = nullptr;
    };
    sweep_package_case<DiscoveryOutputs>(
        "uasset_package_discover_actor_registry_metadata", package,
        [](uasset_package* p, DiscoveryOutputs& o, uasset_error* e) {
            return uasset_package_discover_actor_registry_metadata(p, &o.discovery, e);
        },
        [](const DiscoveryOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.discovery != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.discovery == nullptr);
            }
        },
        [](DiscoveryOutputs& o) {
            if (o.discovery != nullptr) {
                uasset_actor_registry_discovery_release(o.discovery);
            }
        });
}

/** Sweeps inspection string extraction exports over the parsed snapshot. */
void test_inspection_string_sweeps(const uasset_package_inspection* inspection) {
    CHECK(uasset_package_inspection_soft_object_path_count(inspection) > 0U);
    struct SoftObjectPathOutputs {
        uasset_inspection_soft_object_path_info info{};
        uasset_string first{};
        uasset_string second{};
        uasset_string third{};
    };
    sweep_package_case<SoftObjectPathOutputs>(
        "uasset_package_inspection_get_soft_object_path", inspection,
        [](const uasset_package_inspection* p, SoftObjectPathOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_soft_object_path(p, 0U, &o.info, &o.first,
                                                                  &o.second, &o.third, e);
        },
        [](const SoftObjectPathOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
            verify_string(o.third, r);
        },
        [](SoftObjectPathOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
            uasset_string_release(&o.third);
        });

    CHECK(uasset_package_inspection_searchable_name_entry_count(inspection) > 0U);
    sweep_package_case<OneString>(
        "uasset_package_inspection_get_searchable_name", inspection,
        [](const uasset_package_inspection* p, OneString& o, uasset_error* e) {
            return uasset_package_inspection_get_searchable_name(p, 0U, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    CHECK(uasset_package_inspection_import_type_hierarchy_count(inspection) > 0U);
    struct TypeResourceOutputs {
        uasset_inspection_import_type_resource_info info{};
        uasset_string first{};
        uasset_string second{};
        uasset_string third{};
        uasset_string fourth{};
    };
    sweep_package_case<TypeResourceOutputs>(
        "uasset_package_inspection_get_import_type_resource", inspection,
        [](const uasset_package_inspection* p, TypeResourceOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_import_type_resource(
                p, 0U, 0U, &o.info, &o.first, &o.second, &o.third, &o.fourth, e);
        },
        [](const TypeResourceOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
            verify_string(o.third, r);
            verify_string(o.fourth, r);
        },
        [](TypeResourceOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
            uasset_string_release(&o.third);
            uasset_string_release(&o.fourth);
        });

    CHECK(uasset_package_inspection_gatherable_text_count(inspection) > 0U);
    struct GatherableOutputs {
        uasset_gatherable_text_info info{};
        uasset_string first{};
        uasset_string second{};
    };
    sweep_package_case<GatherableOutputs>(
        "uasset_package_inspection_get_gatherable_text", inspection,
        [](const uasset_package_inspection* p, GatherableOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_gatherable_text(p, 0U, &o.info, &o.first,
                                                                 &o.second, e);
        },
        [](const GatherableOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        [](GatherableOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
        });

    struct GatherContextOutputs {
        uasset_gatherable_text_context_info info{};
        uasset_string first{};
        uasset_string second{};
        uasset_string third{};
    };
    sweep_package_case<GatherContextOutputs>(
        "uasset_package_inspection_get_gatherable_text_context", inspection,
        [](const uasset_package_inspection* p, GatherContextOutputs& o, uasset_error* e) {
            return uasset_package_inspection_get_gatherable_text_context(
                p, 0U, 0U, &o.info, &o.first, &o.second, &o.third, e);
        },
        [](const GatherContextOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
            verify_string(o.third, r);
        },
        [](GatherContextOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
            uasset_string_release(&o.third);
        });
}

/** Sweeps layered validation report construction exports. */
void test_validation_report_sweeps(uasset_package* package) {
    struct ReportOutputs {
        uasset_validation_report* report = nullptr;
    };
    sweep_package_case<ReportOutputs>(
        "uasset_package_validate_layers_with_value", package,
        [](uasset_package* p, ReportOutputs& o, uasset_error* e) {
            return uasset_package_validate_layers_with_value(p, nullptr, &o.report, e);
        },
        [](const ReportOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ReportOutputs& o) {
            if (o.report != nullptr) {
                uasset_validation_report_release(o.report);
            }
        });

    sweep_package_case<ReportOutputs>(
        "uasset_package_validate_layers_with_options", package,
        [](uasset_package* p, ReportOutputs& o, uasset_error* e) {
            return uasset_package_validate_layers_with_options(p, nullptr, nullptr, &o.report, e);
        },
        [](const ReportOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ReportOutputs& o) {
            if (o.report != nullptr) {
                uasset_validation_report_release(o.report);
            }
        });
}

/** Sweeps unknown-range extraction over an internally constructed package. */
void test_unknown_range_sweep() {
    libuasset::Package package;
    package.loaded_from_source = true;
    std::vector<std::uint8_t> bytes(kUnknownPackageBytes, 0U);
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::uint8_t>(index + 1U);
    }
    package.original_bytes = libuasset::ByteStorage(std::move(bytes));
    package.summary.total_header_size = 40;
    package.summary_range = libuasset::SectionRange{0U, 8U, true};
    package.name_range = libuasset::SectionRange{16U, 24U, true};
    package.end_tag_offset = 56U;
    libuasset::ExportEntry entry;
    entry.serial_offset = 32;
    entry.serial_size = 8;
    package.exports.entries().push_back(entry);
    package.original_export_offsets = {32};
    package.original_export_sizes = {8};
    uasset_package handle{};
    handle.package = std::move(package);

    struct RangeOutputs {
        uasset_unknown_range_info info{};
    };
    sweep_package_case<RangeOutputs>(
        "uasset_package_get_unknown_range", &handle,
        [](uasset_package* p, RangeOutputs& o, uasset_error* e) {
            return uasset_package_get_unknown_range(p, 2U, &o.info, e);
        },
        [](const RangeOutputs&, const SweepResult&) {}, [](RangeOutputs&) {});
}

/** Sweeps custom-version declaration with leak and state checks. */
void test_declare_custom_version_sweep() {
    const long baseline = live_allocations();
    const uasset_custom_version_key key{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
    sweep_allocation_failures("uasset_package_declare_custom_version", [&](long failure_index) {
        uasset_error setup_error{};
        uasset_package* package = uasset_package_create(&setup_error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        const uint32_t before = uasset_package_custom_version_count(package);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_declare_custom_version(package, key, 273, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(uasset_package_custom_version_count(package) == before + 1U);
        } else if (!result.escaped_exception) {
            CHECK(uasset_package_custom_version_count(package) == before);
            check_structured_internal(error);
        }
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}

/** Sweeps package open variants that accept limits or mapped files. */
void test_open_variant_sweeps(const std::vector<std::uint8_t>& bytes, const char* input_path) {
    std::ofstream input(input_path, std::ios::binary | std::ios::trunc);
    input.write(reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    CHECK(static_cast<bool>(input));
    input.close();
    uasset_parse_limits limits{};
    uasset_parse_limits_init(&limits);
    const long baseline = live_allocations();
    sweep_package_pointer("uasset_package_open_memory_with_limits", baseline,
                          [&](uasset_error* error) {
                              return uasset_package_open_memory_with_limits(
                                  bytes.data(), bytes.size(), nullptr, &limits, error);
                          });
    sweep_package_pointer(
        "uasset_package_open_file_with_limits", baseline, [&](uasset_error* error) {
            return uasset_package_open_file_with_limits(input_path, nullptr, &limits, error);
        });
    sweep_package_pointer("uasset_package_open_file_mapped", baseline, [&](uasset_error* error) {
        return uasset_package_open_file_mapped(input_path, nullptr, error);
    });
    std::remove(input_path);
}

/** Sweeps trailer payload validation and trailer-entry extraction exports. */
void test_trailer_sweeps(const std::vector<std::uint8_t>& bytes) {
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct TrailerCounts {
        uint32_t entry_count = 0U;
        uint32_t local_count = 0U;
        uint32_t referenced_count = 0U;
        uint32_t virtualized_count = 0U;
    };
    sweep_package_case<TrailerCounts>(
        "uasset_package_validate_trailer_payloads", package,
        [](uasset_package* p, TrailerCounts& o, uasset_error* e) {
            return uasset_package_validate_trailer_payloads(
                p, &o.entry_count, &o.local_count, &o.referenced_count, &o.virtualized_count, e);
        },
        [](const TrailerCounts& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.entry_count == 1U && o.local_count == 1U);
            }
        },
        [](TrailerCounts&) {});
    struct PackageTrailerEntryOutputs {
        uasset_trailer_entry_info info{};
        uasset_string access_mode{};
    };
    sweep_package_case<PackageTrailerEntryOutputs>(
        "uasset_package_get_trailer_entry", package,
        [](uasset_package* p, PackageTrailerEntryOutputs& o, uasset_error* e) {
            return uasset_package_get_trailer_entry(p, 0U, &o.info, &o.access_mode, e);
        },
        [](const PackageTrailerEntryOutputs& o, const SweepResult& r) {
            verify_string(o.access_mode, r);
        },
        [](PackageTrailerEntryOutputs& o) { uasset_string_release(&o.access_mode); });
    uasset_package_release(package);

    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &open_error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        CHECK(uasset_package_inspection_trailer_entry_count(inspection) > 0U);
        struct TrailerEntryOutputs {
            uasset_trailer_entry_info info{};
            uasset_string mode{};
        };
        sweep_package_case<TrailerEntryOutputs>(
            "uasset_package_inspection_get_trailer_entry", inspection,
            [](const uasset_package_inspection* p, TrailerEntryOutputs& o, uasset_error* e) {
                return uasset_package_inspection_get_trailer_entry(p, 0U, &o.info, &o.mode, e);
            },
            [](const TrailerEntryOutputs& o, const SweepResult& r) { verify_string(o.mode, r); },
            [](TrailerEntryOutputs& o) { uasset_string_release(&o.mode); });
        uasset_package_inspection_release(inspection);
    }
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "allocation_package_metadata_sweeps.out";
    const std::string input_path = std::string(output_path) + ".input";
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(metadata.data(), metadata.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        test_metadata_getter_sweeps(package);
        test_actor_metadata_sweeps(package);
        test_validation_report_sweeps(package);
        uasset_package_release(package);
    }
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        metadata.data(), metadata.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL),
        nullptr, &open_error);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        test_inspection_string_sweeps(inspection);
        uasset_package_inspection_release(inspection);
    }
    test_unknown_range_sweep();
    test_declare_custom_version_sweep();
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    test_open_variant_sweeps(f1, input_path.c_str());
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const test_fixtures::trailer::TrailerEntry trailer_entry =
        test_fixtures::trailer::make_local_entry(kTrailerLocalSeed,
                                                 static_cast<std::uint64_t>(buffer.size()),
                                                 static_cast<std::uint64_t>(kTrailerLocalRawSize));
    const std::vector<std::uint8_t> trailer_package = test_fixtures::trailer::attach_trailer(
        test_fixtures::build_f1_package(),
        test_fixtures::trailer::build_trailer(kTrailerVersion, {trailer_entry}, buffer));
    test_trailer_sweeps(trailer_package);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_metadata_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation package metadata check(s) failed\n", GFailures);
    return 1;
}
