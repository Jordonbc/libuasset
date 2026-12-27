// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/validation/dependency_validation.h>
#include <libuasset/advanced/validation/semantic_validation.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/advanced/world/verse_cells.h>
#include <libuasset/advanced/world/world_ownership_validation.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package_tables.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/metadata_fixture.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongMetadataText = "AllocatorFailureLongMetadataString";
constexpr std::uint32_t kSearchableNameIndex = 17U;
constexpr std::size_t kFixtureNameNoneIndex = 0U;
constexpr std::size_t kFixtureNameGameTestIndex = 5U;
constexpr std::size_t kFixtureNameTestAssetIndex = 6U;
constexpr std::size_t kFixtureNameDepPkgIndex = 16U;
constexpr char16_t kLegacyUtf16TerminatorUnit = 0xFFFFU;
constexpr char16_t kUnpairedHighSurrogateUnit = 0xD800U;

void test_summary_getters(uasset_package* package) {
    struct SummaryOutputs {
        uasset_package_summary_metadata summary{};
    };
    sweep_package_case<SummaryOutputs>(
        "uasset_package_get_summary_metadata", package,
        [](uasset_package* p, SummaryOutputs& o, uasset_error* e) {
            return uasset_package_get_summary_metadata(p, &o.summary, e);
        },
        [](const SummaryOutputs&, const SweepResult&) {}, [](SummaryOutputs&) {});

    struct VerseOutputs {
        uasset_verse_cell_summary_info info{};
    };
    sweep_package_case<VerseOutputs>(
        "uasset_package_get_verse_cell_summary", package,
        [](uasset_package* p, VerseOutputs& o, uasset_error* e) {
            return uasset_package_get_verse_cell_summary(p, &o.info, e);
        },
        [](const VerseOutputs&, const SweepResult&) {}, [](VerseOutputs&) {});

    struct DetailsOutputs {
        uasset_package_details details{};
    };
    sweep_package_case<DetailsOutputs>(
        "uasset_package_get_details", package,
        [](uasset_package* p, DetailsOutputs& o, uasset_error* e) {
            return uasset_package_get_details(p, &o.details, e);
        },
        [](const DetailsOutputs&, const SweepResult&) {}, [](DetailsOutputs&) {});

    const libuasset::FString original_package_name = package->package.summary.package_name;
    package->package.summary.package_name = libuasset::FString::from_ascii(kLongMetadataText);
    sweep_package_case<OneString>(
        "uasset_package_get_package_name", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_package_name(p, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
    package->package.summary.package_name = original_package_name;

    const libuasset::FString original_localization_id = package->package.summary.localization_id;
    package->package.summary.localization_id = libuasset::FString::from_ascii(kLongMetadataText);
    sweep_package_case<OneString>(
        "uasset_package_get_localization_id", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_localization_id(p, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
    package->package.summary.localization_id = original_localization_id;

    sweep_package_case<OneString>(
        "uasset_package_describe_flags", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_describe_flags(p, 0xFFFFFFFFU, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    struct SectionOutputs {
        uasset_string name{};
        uasset_section_info info{};
    };
    sweep_package_case<SectionOutputs>(
        "uasset_package_get_section", package,
        [](uasset_package* p, SectionOutputs& o, uasset_error* e) {
            return uasset_package_get_section(p, 0U, &o.name, &o.info, e);
        },
        [](const SectionOutputs& o, const SweepResult& r) { verify_string(o.name, r); },
        [](SectionOutputs& o) { uasset_string_release(&o.name); });

    struct EngineOutputs {
        uasset_engine_version_info info{};
        uasset_string branch{};
    };
    sweep_package_case<EngineOutputs>(
        "uasset_package_get_engine_version", package,
        [](uasset_package* p, EngineOutputs& o, uasset_error* e) {
            return uasset_package_get_engine_version(p, UASSET_ENGINE_VERSION_SAVED, &o.info,
                                                     &o.branch, e);
        },
        [](const EngineOutputs& o, const SweepResult& r) { verify_string(o.branch, r); },
        [](EngineOutputs& o) { uasset_string_release(&o.branch); });

    struct CompatibleOutputs {
        uasset_engine_version_info left{};
        uasset_engine_version_info right{};
        uasset_string branch{};
        uint8_t equal = 0U;
    };
    sweep_package_case<CompatibleOutputs>(
        "uasset_engine_version_is_compatible", package,
        [](uasset_package* p, CompatibleOutputs& o, uasset_error* e) {
            const uasset_status status = uasset_package_get_engine_version(
                p, UASSET_ENGINE_VERSION_SAVED, &o.left, &o.branch, e);
            if (status != UASSET_OK) {
                return status;
            }
            o.right = o.left;
            return uasset_engine_version_is_compatible(&o.left, &o.right, &o.equal, e);
        },
        [](const CompatibleOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.branch.data != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.branch.data == nullptr);
            }
        },
        [](CompatibleOutputs& o) { uasset_string_release(&o.branch); });

    struct GuidOutputs {
        uasset_guid_info info{};
        uasset_string formatted{};
    };
    sweep_package_case<GuidOutputs>(
        "uasset_package_get_guid", package,
        [](uasset_package* p, GuidOutputs& o, uasset_error* e) {
            return uasset_package_get_guid(p, UASSET_GUID_PERSISTENT, &o.info, &o.formatted, e);
        },
        [](const GuidOutputs& o, const SweepResult& r) { verify_string(o.formatted, r); },
        [](GuidOutputs& o) { uasset_string_release(&o.formatted); });
}

void test_generation_and_custom_versions(uasset_package* package) {
    CHECK(uasset_package_generation_count(package) > 0U);
    struct GenerationOutputs {
        uasset_generation_info info{};
    };
    sweep_package_case<GenerationOutputs>(
        "uasset_package_get_generation", package,
        [](uasset_package* p, GenerationOutputs& o, uasset_error* e) {
            return uasset_package_get_generation(p, 0U, &o.info, e);
        },
        [](const GenerationOutputs&, const SweepResult&) {}, [](GenerationOutputs&) {});

    CHECK(uasset_package_custom_version_count(package) > 0U);
    struct CustomOutputs {
        uasset_custom_version_info info{};
        uasset_string key{};
        uasset_string friendly{};
        uasset_string registered{};
    };
    sweep_package_case<CustomOutputs>(
        "uasset_package_get_custom_version", package,
        [](uasset_package* p, CustomOutputs& o, uasset_error* e) {
            return uasset_package_get_custom_version(p, 0U, &o.info, &o.key, &o.friendly,
                                                     &o.registered, e);
        },
        [](const CustomOutputs& o, const SweepResult& r) {
            verify_string(o.key, r);
            verify_string(o.friendly, r);
            verify_string(o.registered, r);
        },
        [](CustomOutputs& o) {
            uasset_string_release(&o.key);
            uasset_string_release(&o.friendly);
            uasset_string_release(&o.registered);
        });

    uasset_error details_error{};
    uasset_package_details details{};
    CHECK(uasset_package_get_details(package, &details, &details_error) == UASSET_OK);
    CHECK(details.chunk_id_count > 0U);
    struct ChunkOutputs {
        int32_t chunk_id = 77;
    };
    sweep_package_case<ChunkOutputs>(
        "uasset_package_get_chunk_id", package,
        [](uasset_package* p, ChunkOutputs& o, uasset_error* e) {
            return uasset_package_get_chunk_id(p, 0U, &o.chunk_id, e);
        },
        [](const ChunkOutputs&, const SweepResult&) {}, [](ChunkOutputs&) {});
}

void test_metadata_section_getters(uasset_package* package) {
    struct KeyOutputs {
        uasset_soft_path_decoded key{};
    };
    sweep_package_case<KeyOutputs>(
        "uasset_package_get_metadata_object_key", package,
        [](uasset_package* p, KeyOutputs& o, uasset_error* e) {
            return uasset_package_get_metadata_object_key(p, 0U, &o.key, e);
        },
        [](const KeyOutputs&, const SweepResult&) {},
        [](KeyOutputs& o) { uasset_soft_path_decoded_release(&o.key); });

    sweep_package_case<TwoStrings>(
        "uasset_package_get_metadata_object_tag", package,
        [](uasset_package* p, TwoStrings& o, uasset_error* e) {
            return uasset_package_get_metadata_object_tag(p, 0U, 0U, &o.first, &o.second, e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    sweep_package_case<TwoStrings>(
        "uasset_package_get_metadata_root", package,
        [](uasset_package* p, TwoStrings& o, uasset_error* e) {
            return uasset_package_get_metadata_root(p, 0U, &o.first, &o.second, e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    CHECK(uasset_package_asset_registry_object_count(package) > 0U);
    sweep_package_case<TwoStrings>(
        "uasset_package_get_asset_registry_tag", package,
        [](uasset_package* p, TwoStrings& o, uasset_error* e) {
            return uasset_package_get_asset_registry_tag(p, 0U, 0U, &o.first, &o.second, e);
        },
        [](const TwoStrings& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        cleanup_two);

    CHECK(uasset_package_asset_registry_extra_dependency_count(package) > 0U);
    struct ExtraDependencyOutputs {
        uasset_name_ref name{};
        uint32_t flags = 0U;
    };
    sweep_package_case<ExtraDependencyOutputs>(
        "uasset_package_get_asset_registry_extra_dependency", package,
        [](uasset_package* p, ExtraDependencyOutputs& o, uasset_error* e) {
            return uasset_package_get_asset_registry_extra_dependency(p, 0U, &o.name, &o.flags, e);
        },
        [](const ExtraDependencyOutputs&, const SweepResult&) {}, [](ExtraDependencyOutputs&) {});

    sweep_package_case<OneString>(
        "uasset_asset_registry_describe_extra_dependency_flags", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            (void)p;
            return uasset_asset_registry_describe_extra_dependency_flags(3U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    CHECK(uasset_package_searchable_name_entry_count(package) > 0U);
    struct SearchableEntryOutputs {
        int32_t package_index = 0;
        uint32_t name_count = 0U;
    };
    sweep_package_case<SearchableEntryOutputs>(
        "uasset_package_get_searchable_name_entry", package,
        [](uasset_package* p, SearchableEntryOutputs& o, uasset_error* e) {
            return uasset_package_get_searchable_name_entry(p, 0U, &o.package_index, &o.name_count,
                                                            e);
        },
        [](const SearchableEntryOutputs&, const SweepResult&) {}, [](SearchableEntryOutputs&) {});
    const libuasset::FString original_searchable_name =
        package->package.names.entries()[kSearchableNameIndex].name;
    package->package.names.entries()[kSearchableNameIndex].name =
        libuasset::FString::from_ascii(kLongMetadataText);
    sweep_package_case<OneString>(
        "uasset_package_get_searchable_name", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_searchable_name(p, 0U, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
    package->package.names.entries()[kSearchableNameIndex].name = original_searchable_name;

    struct ThumbnailOutputs {
        uasset_thumbnail_info info{};
        uasset_string first{};
        uasset_string second{};
    };
    sweep_package_case<ThumbnailOutputs>(
        "uasset_package_get_thumbnail", package,
        [](uasset_package* p, ThumbnailOutputs& o, uasset_error* e) {
            return uasset_package_get_thumbnail(p, 0U, &o.info, &o.first, &o.second, e);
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
        "uasset_package_get_world_tile_info", package,
        [](uasset_package* p, WorldTileOutputs& o, uasset_error* e) {
            return uasset_package_get_world_tile_info(p, &o.info, &o.first, &o.second, e);
        },
        [](const WorldTileOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        [](WorldTileOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
        });

    struct TrailerInfoOutputs {
        uasset_trailer_info info{};
    };
    sweep_package_case<TrailerInfoOutputs>(
        "uasset_package_get_trailer_info", package,
        [](uasset_package* p, TrailerInfoOutputs& o, uasset_error* e) {
            return uasset_package_get_trailer_info(p, &o.info, e);
        },
        [](const TrailerInfoOutputs&, const SweepResult&) {}, [](TrailerInfoOutputs&) {});

    struct ExportMetadataOutputs {
        uasset_export_metadata info{};
        uasset_string first{};
        uasset_string second{};
    };
    sweep_package_case<ExportMetadataOutputs>(
        "uasset_package_get_export_metadata", package,
        [](uasset_package* p, ExportMetadataOutputs& o, uasset_error* e) {
            return uasset_package_get_export_metadata(p, 0U, &o.info, &o.first, &o.second, e);
        },
        [](const ExportMetadataOutputs& o, const SweepResult& r) {
            verify_string(o.first, r);
            verify_string(o.second, r);
        },
        [](ExportMetadataOutputs& o) {
            uasset_string_release(&o.first);
            uasset_string_release(&o.second);
        });

    sweep_package_case<OneString>(
        "uasset_package_get_export_path", package,
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_export_path(p, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    struct ExportPathFindOutputs {
        uint8_t found = 0U;
        uint32_t index = 0U;
    };
    sweep_package_case<ExportPathFindOutputs>(
        "uasset_package_find_export_by_path", package,
        [](uasset_package* p, ExportPathFindOutputs& o, uasset_error* e) {
            return uasset_package_find_export_by_path(p, "/Game/Test.TestAsset", &o.found, &o.index,
                                                      e);
        },
        [](const ExportPathFindOutputs&, const SweepResult&) {}, [](ExportPathFindOutputs&) {});
}

libuasset::FString make_wide_fstring(std::u16string_view text) {
    libuasset::FString value;
    value.encoding = libuasset::FString::Encoding::utf16;
    value.encoded_as_zero_length = text.empty();
    value.utf16.assign(text.begin(), text.end());
    return value;
}

void convert_fixture_names_to_wide(uasset_package* package) {
    std::vector<libuasset::NameEntry>& entries = package->package.names.entries();
    entries[kFixtureNameNoneIndex].name = make_wide_fstring(u"None");
    entries[kFixtureNameGameTestIndex].name = make_wide_fstring(u"GameTest");
    entries[kFixtureNameTestAssetIndex].name = make_wide_fstring(u"TestAsset");
    entries[kFixtureNameDepPkgIndex].name = make_wide_fstring(u"DepPkg");
}

void test_name_table_is_none_allocation_free() {
    libuasset::NameTable table;
    const auto add_entry = [&table](libuasset::FString name) {
        libuasset::NameEntry entry;
        entry.name = std::move(name);
        table.entries().push_back(std::move(entry));
    };
    const auto add_ascii = [&add_entry](const char* text) {
        add_entry(libuasset::FString::from_ascii(text));
    };
    add_ascii("None");
    add_ascii("none");
    add_ascii("NONE");
    add_ascii("NoneX");
    add_ascii("Non");
    add_entry(make_wide_fstring(u"nOnE"));
    add_entry(make_wide_fstring(u"NoNe"));
    {
        libuasset::FString terminated = make_wide_fstring(u"NoNe");
        terminated.utf16.push_back(kLegacyUtf16TerminatorUnit);
        terminated.utf16.push_back(u'X');
        add_entry(std::move(terminated));
    }
    add_entry(make_wide_fstring(u"Non\u00e9"));
    {
        libuasset::FString leading_surrogate = make_wide_fstring(u"one");
        leading_surrogate.utf16.insert(leading_surrogate.utf16.begin(), kUnpairedHighSurrogateUnit);
        add_entry(std::move(leading_surrogate));
    }
    {
        libuasset::FString trailing_surrogate = make_wide_fstring(u"None");
        trailing_surrogate.utf16.push_back(kUnpairedHighSurrogateUnit);
        add_entry(std::move(trailing_surrogate));
    }
    add_entry(make_wide_fstring(u"None"));

    struct NoneCase {
        std::int32_t index;
        std::int32_t number;
        bool expected;
    };
    const NoneCase cases[] = {
        {0, 0, true},  {1, 0, true},   {2, 0, true},  {3, 0, false},  {4, 0, false},
        {0, 1, false}, {5, 0, true},   {6, 0, true},  {7, 0, true},   {8, 0, false},
        {9, 0, false}, {10, 0, false}, {11, 0, true}, {-1, 0, false}, {99, 0, false},
    };
    const long baseline = live_allocations();
    for (const NoneCase& test_case : cases) {
        bool result = !test_case.expected;
        const SweepResult sweep = injected_call(0, [&]() -> uasset_status {
            result = table.is_none(libuasset::NameRef{test_case.index, test_case.number});
            return UASSET_OK;
        });
        CHECK(!sweep.escaped_exception);
        CHECK(sweep.status == UASSET_OK);
        CHECK(sweep.allocation_attempts == 0);
        CHECK(result == test_case.expected);
        CHECK(live_allocations() == baseline);
    }
}

void test_validation_reports(uasset_package* package) {
    convert_fixture_names_to_wide(package);
    struct LayerReportOutputs {
        uasset_validation_report* report = nullptr;
    };
    sweep_package_case<LayerReportOutputs>(
        "uasset_package_validate_layers", package,
        [](uasset_package* p, LayerReportOutputs& o, uasset_error* e) {
            return uasset_package_validate_layers(p, &o.report, e);
        },
        [](const LayerReportOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](LayerReportOutputs& o) {
            if (o.report != nullptr) {
                uasset_validation_report_release(o.report);
            }
        });

    struct OwnershipOutputs {
        uasset_world_ownership_report* report = nullptr;
    };
    sweep_package_case<OwnershipOutputs>(
        "uasset_package_validate_world_ownership", package,
        [](uasset_package* p, OwnershipOutputs& o, uasset_error* e) {
            return uasset_package_validate_world_ownership(p, &o.report, e);
        },
        [](const OwnershipOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](OwnershipOutputs& o) {
            if (o.report != nullptr) {
                uasset_world_ownership_report_release(o.report);
            }
        });

    struct SemanticReportOutputs {
        uasset_semantic_validation_report* report = nullptr;
    };
    sweep_package_case<SemanticReportOutputs>(
        "uasset_package_validate_semantic_consistency", package,
        [](uasset_package* p, SemanticReportOutputs& o, uasset_error* e) {
            return uasset_package_validate_semantic_consistency(p, &o.report, e);
        },
        [](const SemanticReportOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](SemanticReportOutputs& o) {
            if (o.report != nullptr) {
                uasset_semantic_validation_report_release(o.report);
            }
        });

    struct SoftDependencyOutputs {
        uasset_soft_dependency_report* report = nullptr;
    };
    sweep_package_case<SoftDependencyOutputs>(
        "uasset_package_validate_soft_dependencies", package,
        [](uasset_package* p, SoftDependencyOutputs& o, uasset_error* e) {
            return uasset_package_validate_soft_dependencies(p, &o.report, e);
        },
        [](const SoftDependencyOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](SoftDependencyOutputs& o) {
            if (o.report != nullptr) {
                uasset_soft_dependency_report_release(o.report);
            }
        });

    struct AlignmentOutputs {};
    sweep_package_case<AlignmentOutputs>(
        "uasset_package_validate_alignment", package,
        [](uasset_package* p, AlignmentOutputs&, uasset_error* e) {
            return uasset_package_validate_alignment(p, e);
        },
        [](const AlignmentOutputs&, const SweepResult&) {}, [](AlignmentOutputs&) {});
}

} // namespace

int main() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    test_name_table_is_none_allocation_free();
    if (package != nullptr) {
        test_summary_getters(package);
        test_generation_and_custom_versions(package);
        test_metadata_section_getters(package);
        test_validation_reports(package);
        uasset_package_release(package);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_metadata_getter_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation metadata getter check(s) failed\n", GFailures);
    return 1;
}
