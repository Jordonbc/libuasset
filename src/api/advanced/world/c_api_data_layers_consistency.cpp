// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/data_layers.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/world/world_partition_validation_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_validation_scan.h"
#include <libuasset/advanced/world/level_fields.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

namespace {

using libuasset::ActorDescriptorRecord;
using libuasset::ActorDescriptorScan;
using libuasset::Package;
using libuasset::package_component_from_path;
using libuasset::scan_package_actor_descriptors;
using libuasset::ValueResult;
using libuasset::c_api_detail::class_ref_is_or_derives;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::resolve_name_text;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_world_partition_versions;

constexpr const char* GSection = "data-layer-consistency";
constexpr const char* GWorldDataLayersClass = "/Script/Engine.WorldDataLayers";
constexpr const char* GDataLayerInstanceClass = "/Script/Engine.DataLayerInstance";
constexpr const char* GActorClass = "/Script/Engine.Actor";
constexpr const char* GRuntimeCellClass = "/Script/Engine.WorldPartitionRuntimeCell";
constexpr std::uint32_t GNoIndex = std::numeric_limits<std::uint32_t>::max();

/** One owned observation entry and its resolved text. */
struct ConsistencyEntry {
    /** Public entry metadata. */
    uasset_data_layer_membership_entry_info info{};
    /** Resolved name or rendered path text (may be empty). */
    std::string text;
};

} // namespace

/** Opaque read-only cross-export data-layer membership report. */
struct uasset_world_data_layers_consistency_report {
    /** Fixed structured summary. */
    uasset_world_data_layers_consistency_info info{};
    /** Observations in deterministic discovery order. */
    std::vector<ConsistencyEntry> entries;
};

namespace {

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves one class reference to its canonical text when possible. */
bool resolve_class_text(const Package& package, std::int32_t class_ref, std::string& out) {
    const ValueResult<std::string> path = libuasset::resolve_object_path(package, class_ref, {});
    if (!path) {
        return false;
    }
    out = *path;
    return true;
}

/** Maps internal package-index classification to the public reference kind. */
std::uint32_t public_reference_kind(libuasset::PackageIndexKind kind) noexcept {
    switch (kind) {
    case libuasset::PackageIndexKind::null_reference:
        return UASSET_REFERENCE_NULL;
    case libuasset::PackageIndexKind::local_export:
        return UASSET_REFERENCE_EXPORT;
    case libuasset::PackageIndexKind::imported_reference:
        return UASSET_REFERENCE_IMPORT;
    case libuasset::PackageIndexKind::invalid:
    default:
        return UASSET_REFERENCE_INVALID;
    }
}

/** Appends one entry and updates summary counts. */
void add_entry(uasset_world_data_layers_consistency_report& report,
               uasset_data_layer_membership_entry_info info, std::string text) {
    info.struct_size = sizeof(info);
    info.has_text = text.empty() ? 0U : 1U;
    ++report.info.entry_count;
    if (info.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE) {
        ++report.info.world_data_layers_instance_entry_count;
    } else if (info.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET) {
        ++report.info.actor_data_layer_asset_entry_count;
        report.info.has_actor_data_layer_assets = 1U;
    } else if (info.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR) {
        ++report.info.actor_descriptor_entry_count;
        report.info.has_actor_descriptor_entries = 1U;
    } else if (info.source_kind == UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL) {
        ++report.info.runtime_cell_entry_count;
        report.info.has_runtime_cell_entries = 1U;
    }
    if (info.unresolved_flags != 0U) {
        ++report.info.unresolved_entry_count;
    }
    if ((info.unresolved_flags & UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE) !=
        0U) {
        ++report.info.external_unresolved_entry_count;
    }
    ConsistencyEntry entry;
    entry.info = info;
    entry.text = std::move(text);
    report.entries.push_back(std::move(entry));
}

/** Decodes one AWorldDataLayers export into observation entries. */
uasset_status collect_world_data_layers(const uasset_package* package, std::uint32_t export_index,
                                        uasset_world_data_layers_consistency_report& report,
                                        uasset_error* error) {
    const Package& source = package->package;
    uasset_world_data_layers_fields* raw_fields = nullptr;
    uasset_status status =
        uasset_package_decode_world_data_layers(package, export_index, &raw_fields, error);
    if (status != UASSET_OK) {
        return status;
    }
    const std::unique_ptr<uasset_world_data_layers_fields,
                          decltype(&uasset_world_data_layers_release)>
        fields(raw_fields, &uasset_world_data_layers_release);
    uasset_world_data_layers_info info;
    std::memset(&info, 0, sizeof(info));
    status = uasset_world_data_layers_get_info(fields.get(), &info, error);
    if (status != UASSET_OK) {
        return status;
    }
    for (std::uint32_t index = 0U; index < info.data_layer_instance_count; ++index) {
        std::int32_t reference = 0;
        status = uasset_world_data_layers_get_data_layer_instance(fields.get(), index, &reference,
                                                                  error);
        if (status != UASSET_OK) {
            return status;
        }
        const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
            reference, static_cast<std::int32_t>(source.exports.entries().size()),
            static_cast<std::int32_t>(source.imports.entries().size()));
        if (!classified.valid) {
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "DataLayerInstances reference is outside package tables");
        }
        uasset_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE;
        entry.source_export_index = export_index;
        entry.source_object_index = GNoIndex;
        entry.source_ordinal = index;
        entry.stored_package_index = classified.raw;
        entry.soft_path_table_index = -1;
        entry.reference_kind = public_reference_kind(classified.kind);
        entry.resolved_export_index = GNoIndex;
        std::string text;
        if (classified.kind == libuasset::PackageIndexKind::local_export) {
            entry.resolved_export_index = static_cast<std::uint32_t>(classified.resolved_index);
            const libuasset::ExportEntry& target =
                source.exports.entries()[static_cast<std::size_t>(classified.resolved_index)];
            status = resolve_name_text(
                package, uasset_name_ref{target.object_name.index, target.object_name.number}, text,
                error);
            if (status != UASSET_OK) {
                return status;
            }
            entry.text_is_local_export_name = 1U;
            std::string target_class;
            if (resolve_class_text(source, target.class_index, target_class) &&
                libuasset::package_ascii_name_equal(target_class, GDataLayerInstanceClass)) {
                entry.local_class_matches_data_layer_instance = 1U;
            }
        } else if (classified.kind == libuasset::PackageIndexKind::imported_reference) {
            entry.unresolved_flags |= UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE;
        }
        add_entry(report, entry, std::move(text));
    }
    return UASSET_OK;
}

/** Decodes one actor export DataLayerAssets field into observation entries. */
uasset_status collect_actor_data_layers(const uasset_package* package, std::uint32_t export_index,
                                        uasset_world_data_layers_consistency_report& report,
                                        uasset_error* error) {
    uasset_actor_member_arrays* raw_arrays = nullptr;
    uasset_status status =
        uasset_package_decode_actor_member_arrays(package, export_index, &raw_arrays, error);
    if (status != UASSET_OK) {
        return status;
    }
    const std::unique_ptr<uasset_actor_member_arrays, decltype(&uasset_actor_member_arrays_release)>
        arrays(raw_arrays, &uasset_actor_member_arrays_release);
    uasset_actor_member_arrays_info info;
    std::memset(&info, 0, sizeof(info));
    status = uasset_actor_member_arrays_get_info(arrays.get(), &info, error);
    if (status != UASSET_OK) {
        return status;
    }
    const std::string current_package = package->package.summary.package_name.to_utf8();
    for (std::uint32_t index = 0U; index < info.data_layer_assets_count; ++index) {
        uasset_actor_soft_path_info path_info;
        std::memset(&path_info, 0, sizeof(path_info));
        status = uasset_actor_member_arrays_get_data_layer_asset_info(arrays.get(), index,
                                                                      &path_info, error);
        if (status != UASSET_OK) {
            return status;
        }
        OwnedUassetString path_text;
        status = uasset_actor_member_arrays_get_data_layer_asset_path(arrays.get(), index,
                                                                      path_text.out(), error);
        if (status != UASSET_OK) {
            return status;
        }
        std::string text;
        if (path_text.value().data != nullptr) {
            text.assign(path_text.value().data, path_text.value().length);
        }

        uasset_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET;
        entry.source_export_index = export_index;
        entry.source_object_index = GNoIndex;
        entry.source_ordinal = index;
        entry.soft_path_table_index = path_info.table_index;
        entry.resolved_export_index = GNoIndex;
        entry.soft_package_name = path_info.soft_package_name;
        entry.soft_asset_name = path_info.soft_asset_name;
        entry.has_soft_path_names = path_info.has_soft_path_names;
        entry.unresolved_flags =
            UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
        if (text.empty()) {
            entry.unresolved_flags |= UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_NO_LOCAL_NAME;
        } else {
            const std::string package_path = package_component_from_path(text);
            if (!libuasset::package_ascii_name_equal(package_path, current_package)) {
                entry.unresolved_flags |=
                    UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE;
            }
        }
        add_entry(report, entry, std::move(text));
    }
    return UASSET_OK;
}

/** Decodes one runtime cell export DataLayers field into observation entries. */
uasset_status collect_runtime_cell(const uasset_package* package, std::uint32_t export_index,
                                   const uasset_world_partition_versions* versions,
                                   uasset_world_data_layers_consistency_report& report,
                                   uasset_error* error) {
    std::uint8_t has_fmb = 0U;
    std::int32_t fmb_version = 0;
    if (versions != nullptr && versions->has_fortnite_main != 0U) {
        has_fmb = 1U;
        fmb_version = versions->fortnite_main;
    }
    uasset_wp_runtime_cell* raw_cell = nullptr;
    uasset_status status = uasset_package_decode_world_partition_runtime_cell(
        package, export_index, has_fmb, fmb_version, &raw_cell, error);
    if (status != UASSET_OK) {
        return status;
    }
    const std::unique_ptr<uasset_wp_runtime_cell, decltype(&uasset_wp_runtime_cell_release)> cell(
        raw_cell, &uasset_wp_runtime_cell_release);
    const std::uint32_t count = uasset_wp_runtime_cell_data_layer_count(cell.get());
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_name_ref name{};
        status = uasset_wp_runtime_cell_get_data_layer(cell.get(), index, &name, error);
        if (status != UASSET_OK) {
            return status;
        }
        std::string text;
        status = resolve_name_text(package, name, text, error);
        if (status != UASSET_OK) {
            return status;
        }
        uasset_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL;
        entry.source_export_index = export_index;
        entry.source_object_index = GNoIndex;
        entry.source_ordinal = index;
        entry.soft_path_table_index = -1;
        entry.resolved_export_index = GNoIndex;
        entry.stored_name = name;
        entry.unresolved_flags =
            UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
        add_entry(report, entry, std::move(text));
    }
    return UASSET_OK;
}

/** Decodes package-local actor metadata descriptor DataLayers entries. */
uasset_status collect_actor_descriptors(const uasset_package* package,
                                        const uasset_world_partition_versions* versions,
                                        uasset_world_data_layers_consistency_report& report,
                                        uasset_error* error) {
    ActorDescriptorScan scan;
    libuasset::WorldPartitionVersions private_versions;
    const libuasset::WorldPartitionVersions* effective = nullptr;
    if (versions != nullptr) {
        private_versions = translate_world_partition_versions(*versions);
        effective = &private_versions;
    }
    const libuasset::Status scanned =
        scan_package_actor_descriptors(package->package, effective, true, scan);
    if (!scanned) {
        return set_error(error, scanned.error());
    }
    uasset_status status = UASSET_OK;
    report.info.actor_registry_match_count = scan.match_count;
    report.info.descriptor_skipped_count = scan.skipped_count;
    for (const ActorDescriptorRecord& record : scan.decoded) {
        ++report.info.descriptor_decoded_count;
        for (std::uint32_t index = 0U; index < record.data_layers.size(); ++index) {
            const uasset_name_ref name{record.data_layers[index].index,
                                       record.data_layers[index].number};
            std::string text;
            status = resolve_name_text(package, name, text, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_data_layer_membership_entry_info entry;
            std::memset(&entry, 0, sizeof(entry));
            entry.source_kind = UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR;
            entry.source_export_index = GNoIndex;
            entry.source_object_index = record.object_index;
            entry.source_ordinal = index;
            entry.soft_path_table_index = -1;
            entry.resolved_export_index = GNoIndex;
            entry.stored_name = name;
            entry.unresolved_flags =
                UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
            add_entry(report, entry, std::move(text));
        }
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_validate_data_layer_membership_consistency(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_world_data_layers_consistency_report** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and report output are required");
            }
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Versions struct_size is too small");
            }
            const Package& source = package->package;
            std::unique_ptr<uasset_world_data_layers_consistency_report> report =
                std::make_unique<uasset_world_data_layers_consistency_report>();
            report->info.struct_size = sizeof(report->info);
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            report->info.export_count = static_cast<std::uint32_t>(exports.size());
            std::vector<std::uint32_t> world_data_layers_exports;
            std::vector<std::uint32_t> actor_exports;
            std::vector<std::uint32_t> runtime_cell_exports;
            for (std::uint32_t export_index = 0U;
                 export_index < static_cast<std::uint32_t>(exports.size()); ++export_index) {
                const libuasset::ExportEntry& entry = exports[export_index];
                std::string class_path;
                if (!resolve_class_text(source, entry.class_index, class_path)) {
                    continue;
                }
                if (libuasset::package_ascii_name_equal(class_path, GWorldDataLayersClass)) {
                    ++report->info.world_data_layers_export_count;
                    world_data_layers_exports.push_back(export_index);
                    continue;
                }
                if (libuasset::package_ascii_name_equal(class_path, GDataLayerInstanceClass)) {
                    ++report->info.data_layer_instance_export_count;
                    continue;
                }
                if (libuasset::package_ascii_name_equal(class_path, GRuntimeCellClass)) {
                    ++report->info.runtime_cell_export_count;
                    runtime_cell_exports.push_back(export_index);
                    continue;
                }
                if (class_ref_is_or_derives(package, nullptr, entry.class_index, GActorClass)) {
                    ++report->info.actor_export_count;
                    actor_exports.push_back(export_index);
                }
            }
            report->info.has_world_data_layers_export =
                report->info.world_data_layers_export_count != 0U ? 1U : 0U;
            report->info.has_data_layer_instance_export =
                report->info.data_layer_instance_export_count != 0U ? 1U : 0U;
            report->info.correlation_rules_specified = 0U;

            uasset_status status = UASSET_OK;
            for (const std::uint32_t export_index : world_data_layers_exports) {
                status = collect_world_data_layers(package, export_index, *report, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            for (const std::uint32_t export_index : actor_exports) {
                status = collect_actor_data_layers(package, export_index, *report, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            for (const std::uint32_t export_index : runtime_cell_exports) {
                status = collect_runtime_cell(package, export_index, versions, *report, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            status = collect_actor_descriptors(package, versions, *report, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected data-layer membership consistency failure");
}

uasset_status uasset_world_data_layers_consistency_report_get_info(
    const uasset_world_data_layers_consistency_report* report,
    uasset_world_data_layers_consistency_info* out_info, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Report and output are required");
            }
            *out_info = report->info;
            out_info->struct_size = sizeof(*out_info);
            return UASSET_OK;
        },
        GSection, "Unexpected data-layer consistency info read failure");
}

std::uint32_t uasset_world_data_layers_consistency_report_entry_count(
    const uasset_world_data_layers_consistency_report* report) {
    return report == nullptr ? 0U : static_cast<std::uint32_t>(report->entries.size());
}

uasset_status uasset_world_data_layers_consistency_report_get_entry(
    const uasset_world_data_layers_consistency_report* report, std::uint32_t index,
    uasset_data_layer_membership_entry_info* out_info, uasset_string* out_text,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || out_text == nullptr ||
                index >= report->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report, index and outputs are required");
            }
            const ConsistencyEntry& entry = report->entries[index];
            OwnedUassetString local_text;
            const uasset_status text_status =
                make_uasset_string(entry.text, local_text.out(), error);
            if (text_status != UASSET_OK) {
                return text_status;
            }
            *out_info = entry.info;
            out_info->struct_size = sizeof(*out_info);
            *out_text = local_text.release();
            return UASSET_OK;
        },
        GSection, "Unexpected data-layer consistency entry read failure");
}

void uasset_world_data_layers_consistency_report_release(
    uasset_world_data_layers_consistency_report* report) {
    delete report;
}
