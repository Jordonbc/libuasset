#include <libuasset/advanced/world/data_layers.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "world/world_partition_validation_internal.h"
#include <libuasset/advanced/world/level_fields.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

namespace {

using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::ActorDescriptorRecord;
using libuasset::c_api_detail::ActorDescriptorScan;
using libuasset::c_api_detail::class_ref_is_or_derives;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::package_component_from_path;
using libuasset::c_api_detail::resolve_name_text;
using libuasset::c_api_detail::scan_package_actor_descriptors;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-layer-consistency";
constexpr const char* GWorldDataLayersClass = "/Script/Engine.WorldDataLayers";
constexpr const char* GDataLayerInstanceClass = "/Script/Engine.DataLayerInstance";
constexpr const char* GActorClass = "/Script/Engine.Actor";
constexpr const char* GRuntimeCellClass = "/Script/Engine.WorldPartitionRuntimeCell";
constexpr std::uint32_t GNoIndex = std::numeric_limits<std::uint32_t>::max();

/** One owned observation entry and its resolved text. */
struct ConsistencyEntry {
    /** Public entry metadata. */
    lu_data_layer_membership_entry_info info{};
    /** Resolved name or rendered path text (may be empty). */
    std::string text;
};

} // namespace

/** Opaque read-only cross-export data-layer membership report. */
struct lu_world_data_layers_consistency_report {
    /** Fixed structured summary. */
    lu_world_data_layers_consistency_info info{};
    /** Observations in deterministic discovery order. */
    std::vector<ConsistencyEntry> entries;
};

namespace {

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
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
        return LU_REFERENCE_NULL;
    case libuasset::PackageIndexKind::local_export:
        return LU_REFERENCE_EXPORT;
    case libuasset::PackageIndexKind::imported_reference:
        return LU_REFERENCE_IMPORT;
    case libuasset::PackageIndexKind::invalid:
    default:
        return LU_REFERENCE_INVALID;
    }
}

/** Appends one entry and updates summary counts. */
void add_entry(lu_world_data_layers_consistency_report& report,
               lu_data_layer_membership_entry_info info, std::string text) {
    info.struct_size = sizeof(info);
    info.has_text = text.empty() ? 0U : 1U;
    ++report.info.entry_count;
    if (info.source_kind == LU_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE) {
        ++report.info.world_data_layers_instance_entry_count;
    } else if (info.source_kind == LU_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET) {
        ++report.info.actor_data_layer_asset_entry_count;
        report.info.has_actor_data_layer_assets = 1U;
    } else if (info.source_kind == LU_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR) {
        ++report.info.actor_descriptor_entry_count;
        report.info.has_actor_descriptor_entries = 1U;
    } else if (info.source_kind == LU_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL) {
        ++report.info.runtime_cell_entry_count;
        report.info.has_runtime_cell_entries = 1U;
    }
    if (info.unresolved_flags != 0U) {
        ++report.info.unresolved_entry_count;
    }
    if ((info.unresolved_flags & LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE) != 0U) {
        ++report.info.external_unresolved_entry_count;
    }
    ConsistencyEntry entry;
    entry.info = info;
    entry.text = std::move(text);
    report.entries.push_back(std::move(entry));
}

/** Decodes one AWorldDataLayers export into observation entries. */
lu_status collect_world_data_layers(const lu_package* package, std::uint32_t export_index,
                                    lu_world_data_layers_consistency_report& report,
                                    lu_error* error) {
    const Package& source = package->package;
    lu_world_data_layers_fields* raw_fields = nullptr;
    lu_status status =
        lu_package_decode_world_data_layers(package, export_index, &raw_fields, error);
    if (status != LU_OK) {
        return status;
    }
    const std::unique_ptr<lu_world_data_layers_fields, decltype(&lu_world_data_layers_release)>
        fields(raw_fields, &lu_world_data_layers_release);
    lu_world_data_layers_info info;
    std::memset(&info, 0, sizeof(info));
    status = lu_world_data_layers_get_info(fields.get(), &info, error);
    if (status != LU_OK) {
        return status;
    }
    for (std::uint32_t index = 0U; index < info.data_layer_instance_count; ++index) {
        std::int32_t reference = 0;
        status =
            lu_world_data_layers_get_data_layer_instance(fields.get(), index, &reference, error);
        if (status != LU_OK) {
            return status;
        }
        const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
            reference, static_cast<std::int32_t>(source.exports.entries().size()),
            static_cast<std::int32_t>(source.imports.entries().size()));
        if (!classified.valid) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "DataLayerInstances reference is outside package tables");
        }
        lu_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = LU_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE;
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
                package, lu_name_ref{target.object_name.index, target.object_name.number}, text,
                error);
            if (status != LU_OK) {
                return status;
            }
            entry.text_is_local_export_name = 1U;
            std::string target_class;
            if (resolve_class_text(source, target.class_index, target_class) &&
                libuasset::package_ascii_name_equal(target_class, GDataLayerInstanceClass)) {
                entry.local_class_matches_data_layer_instance = 1U;
            }
        } else if (classified.kind == libuasset::PackageIndexKind::imported_reference) {
            entry.unresolved_flags |= LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE;
        }
        add_entry(report, entry, std::move(text));
    }
    return LU_OK;
}

/** Decodes one actor export DataLayerAssets field into observation entries. */
lu_status collect_actor_data_layers(const lu_package* package, std::uint32_t export_index,
                                    lu_world_data_layers_consistency_report& report,
                                    lu_error* error) {
    lu_actor_member_arrays* raw_arrays = nullptr;
    lu_status status =
        lu_package_decode_actor_member_arrays(package, export_index, &raw_arrays, error);
    if (status != LU_OK) {
        return status;
    }
    const std::unique_ptr<lu_actor_member_arrays, decltype(&lu_actor_member_arrays_release)> arrays(
        raw_arrays, &lu_actor_member_arrays_release);
    lu_actor_member_arrays_info info;
    std::memset(&info, 0, sizeof(info));
    status = lu_actor_member_arrays_get_info(arrays.get(), &info, error);
    if (status != LU_OK) {
        return status;
    }
    const std::string current_package = package->package.summary.package_name.to_utf8();
    for (std::uint32_t index = 0U; index < info.data_layer_assets_count; ++index) {
        lu_actor_soft_path_info path_info;
        std::memset(&path_info, 0, sizeof(path_info));
        status = lu_actor_member_arrays_get_data_layer_asset_info(arrays.get(), index, &path_info,
                                                                  error);
        if (status != LU_OK) {
            return status;
        }
        OwnedLuString path_text;
        status = lu_actor_member_arrays_get_data_layer_asset_path(arrays.get(), index,
                                                                  path_text.out(), error);
        if (status != LU_OK) {
            return status;
        }
        std::string text;
        if (path_text.value().data != nullptr) {
            text.assign(path_text.value().data, path_text.value().length);
        }

        lu_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = LU_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET;
        entry.source_export_index = export_index;
        entry.source_object_index = GNoIndex;
        entry.source_ordinal = index;
        entry.soft_path_table_index = path_info.table_index;
        entry.resolved_export_index = GNoIndex;
        entry.soft_package_name = path_info.soft_package_name;
        entry.soft_asset_name = path_info.soft_asset_name;
        entry.has_soft_path_names = path_info.has_soft_path_names;
        entry.unresolved_flags = LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
        if (text.empty()) {
            entry.unresolved_flags |= LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_NO_LOCAL_NAME;
        } else {
            const std::string package_path = package_component_from_path(text);
            if (!libuasset::package_ascii_name_equal(package_path, current_package)) {
                entry.unresolved_flags |= LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE;
            }
        }
        add_entry(report, entry, std::move(text));
    }
    return LU_OK;
}

/** Decodes one runtime cell export DataLayers field into observation entries. */
lu_status collect_runtime_cell(const lu_package* package, std::uint32_t export_index,
                               const lu_world_partition_versions* versions,
                               lu_world_data_layers_consistency_report& report, lu_error* error) {
    std::uint8_t has_fmb = 0U;
    std::int32_t fmb_version = 0;
    if (versions != nullptr && versions->has_fortnite_main != 0U) {
        has_fmb = 1U;
        fmb_version = versions->fortnite_main;
    }
    lu_wp_runtime_cell* raw_cell = nullptr;
    lu_status status = lu_package_decode_world_partition_runtime_cell(
        package, export_index, has_fmb, fmb_version, &raw_cell, error);
    if (status != LU_OK) {
        return status;
    }
    const std::unique_ptr<lu_wp_runtime_cell, decltype(&lu_wp_runtime_cell_release)> cell(
        raw_cell, &lu_wp_runtime_cell_release);
    const std::uint32_t count = lu_wp_runtime_cell_data_layer_count(cell.get());
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_name_ref name{};
        status = lu_wp_runtime_cell_get_data_layer(cell.get(), index, &name, error);
        if (status != LU_OK) {
            return status;
        }
        std::string text;
        status = resolve_name_text(package, name, text, error);
        if (status != LU_OK) {
            return status;
        }
        lu_data_layer_membership_entry_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.source_kind = LU_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL;
        entry.source_export_index = export_index;
        entry.source_object_index = GNoIndex;
        entry.source_ordinal = index;
        entry.soft_path_table_index = -1;
        entry.resolved_export_index = GNoIndex;
        entry.stored_name = name;
        entry.unresolved_flags = LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
        add_entry(report, entry, std::move(text));
    }
    return LU_OK;
}

/** Decodes package-local actor metadata descriptor DataLayers entries. */
lu_status collect_actor_descriptors(const lu_package* package,
                                    const lu_world_partition_versions* versions,
                                    lu_world_data_layers_consistency_report& report,
                                    lu_error* error) {
    ActorDescriptorScan scan;
    lu_status status = scan_package_actor_descriptors(package, versions, true, scan, error);
    if (status != LU_OK) {
        return status;
    }
    report.info.actor_registry_match_count = scan.match_count;
    report.info.descriptor_skipped_count = scan.skipped_count;
    for (const ActorDescriptorRecord& record : scan.decoded) {
        ++report.info.descriptor_decoded_count;
        for (std::uint32_t index = 0U; index < record.data_layers.size(); ++index) {
            const lu_name_ref name = record.data_layers[index];
            std::string text;
            status = resolve_name_text(package, name, text, error);
            if (status != LU_OK) {
                return status;
            }
            lu_data_layer_membership_entry_info entry;
            std::memset(&entry, 0, sizeof(entry));
            entry.source_kind = LU_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR;
            entry.source_export_index = GNoIndex;
            entry.source_object_index = record.match_info.object_index;
            entry.source_ordinal = index;
            entry.soft_path_table_index = -1;
            entry.resolved_export_index = GNoIndex;
            entry.stored_name = name;
            entry.unresolved_flags =
                LU_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED;
            add_entry(report, entry, std::move(text));
        }
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_validate_data_layer_membership_consistency(
    const lu_package* package, const lu_world_partition_versions* versions,
    lu_world_data_layers_consistency_report** out_report, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package and report output are required");
            }
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(lu_world_partition_versions)) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Versions struct_size is too small");
            }
            const Package& source = package->package;
            std::unique_ptr<lu_world_data_layers_consistency_report> report =
                std::make_unique<lu_world_data_layers_consistency_report>();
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

            lu_status status = LU_OK;
            for (const std::uint32_t export_index : world_data_layers_exports) {
                status = collect_world_data_layers(package, export_index, *report, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            for (const std::uint32_t export_index : actor_exports) {
                status = collect_actor_data_layers(package, export_index, *report, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            for (const std::uint32_t export_index : runtime_cell_exports) {
                status = collect_runtime_cell(package, export_index, versions, *report, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            status = collect_actor_descriptors(package, versions, *report, error);
            if (status != LU_OK) {
                return status;
            }
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected data-layer membership consistency failure");
}

lu_status lu_world_data_layers_consistency_report_get_info(
    const lu_world_data_layers_consistency_report* report,
    lu_world_data_layers_consistency_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Report and output are required");
            }
            *out_info = report->info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected data-layer consistency info read failure");
}

std::uint32_t lu_world_data_layers_consistency_report_entry_count(
    const lu_world_data_layers_consistency_report* report) {
    return report == nullptr ? 0U : static_cast<std::uint32_t>(report->entries.size());
}

lu_status lu_world_data_layers_consistency_report_get_entry(
    const lu_world_data_layers_consistency_report* report, std::uint32_t index,
    lu_data_layer_membership_entry_info* out_info, lu_string* out_text, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || out_text == nullptr ||
                index >= report->entries.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report, index and outputs are required");
            }
            const ConsistencyEntry& entry = report->entries[index];
            OwnedLuString local_text;
            const lu_status text_status = make_lu_string(entry.text, local_text.out(), error);
            if (text_status != LU_OK) {
                return text_status;
            }
            *out_info = entry.info;
            out_info->struct_size = sizeof(*out_info);
            *out_text = local_text.release();
            return LU_OK;
        },
        GSection, "Unexpected data-layer consistency entry read failure");
}

void lu_world_data_layers_consistency_report_release(
    lu_world_data_layers_consistency_report* report) {
    delete report;
}
