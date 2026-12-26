#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <type_traits>
#include <utility>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "package/package.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package";

uasset_status make_invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                             ErrorCategory::invalid_argument, message, GSection);
}

/** Snapshot and no-throw rollback for an interrupted export table append. */
struct ExportAppendCheckpoint {
    std::size_t export_count = 0U;
    std::size_t override_count = 0U;
    std::size_t depends_count = 0U;
    std::size_t proof_count = 0U;
    std::int32_t summary_export_count = 0;
    std::int32_t export_data_name_boundary = 0;
    bool depends_present = false;
    bool modified = false;
};

ExportAppendCheckpoint capture_export_append(const libuasset::Package& package) {
    ExportAppendCheckpoint checkpoint;
    checkpoint.export_count = package.exports.entries().size();
    checkpoint.override_count = package.export_payload_overrides.size();
    checkpoint.depends_count = package.depends_map.export_dependencies.size();
    checkpoint.proof_count = package.loaded_export_append_proofs.size();
    checkpoint.summary_export_count = package.summary.export_count;
    checkpoint.export_data_name_boundary = package.summary.names_referenced_from_export_data_count;
    checkpoint.depends_present = package.depends_map.present;
    checkpoint.modified = package.modified;
    return checkpoint;
}

void rollback_export_append(libuasset::Package& package,
                            const ExportAppendCheckpoint& checkpoint) noexcept {
    while (package.exports.entries().size() > checkpoint.export_count) {
        package.exports.entries().pop_back();
    }
    while (package.export_payload_overrides.size() > checkpoint.override_count) {
        package.export_payload_overrides.pop_back();
    }
    while (package.depends_map.export_dependencies.size() > checkpoint.depends_count) {
        package.depends_map.export_dependencies.pop_back();
    }
    while (package.loaded_export_append_proofs.size() > checkpoint.proof_count) {
        package.loaded_export_append_proofs.pop_back();
    }
    package.summary.export_count = checkpoint.summary_export_count;
    package.summary.names_referenced_from_export_data_count = checkpoint.export_data_name_boundary;
    package.depends_map.present = checkpoint.depends_present;
    package.modified = checkpoint.modified;
}

} // namespace

extern "C" {

uint32_t uasset_package_import_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.imports.entries().size());
}

uint32_t uasset_package_export_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.exports.entries().size());
}

uasset_status uasset_package_get_import(uasset_package* package, uint32_t import_index,
                                        uasset_import_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import table query failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_invalid(error, "Package and output info must be non-NULL");
            }
            if (import_index >= package->package.imports.entries().size()) {
                return make_invalid(error, "Import index is out of range");
            }
            const libuasset::ImportEntry& entry = package->package.imports.entries()[import_index];
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->class_package =
                uasset_name_ref{entry.class_package.index, entry.class_package.number};
            out_info->class_name = uasset_name_ref{entry.class_name.index, entry.class_name.number};
            out_info->outer_index = entry.outer_index;
            out_info->object_name = uasset_name_ref{entry.object_name.index, entry.object_name.number};
            out_info->package_name =
                uasset_name_ref{entry.package_name.index, entry.package_name.number};
            out_info->has_package_name = entry.has_package_name ? 1U : 0U;
            out_info->import_optional = entry.import_optional ? 1U : 0U;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_export(uasset_package* package, uint32_t export_index,
                                        uasset_export_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export table query failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_invalid(error, "Package and output info must be non-NULL");
            }
            if (export_index >= package->package.exports.entries().size()) {
                return make_invalid(error, "Export index is out of range");
            }
            const libuasset::ExportEntry& entry = package->package.exports.entries()[export_index];
            fill_export_info(entry, *out_info);
            return UASSET_OK;
        });
}

uasset_status uasset_package_add_import(uasset_package* package, const uasset_import_info* info,
                                        uint32_t* out_import_index, uasset_error* error) {
    return guard_c_api_operation(
        error, "package-mutations", "Unexpected import table append failure",
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_import_index == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Package, import info and output index must be non-NULL");
            }
            libuasset::ImportEntry entry;
            entry.class_package.index = info->class_package.index;
            entry.class_package.number = info->class_package.number;
            entry.class_name.index = info->class_name.index;
            entry.class_name.number = info->class_name.number;
            entry.outer_index = info->outer_index;
            entry.object_name.index = info->object_name.index;
            entry.object_name.number = info->object_name.number;
            entry.package_name.index = info->package_name.index;
            entry.package_name.number = info->package_name.number;
            entry.has_package_name = info->has_package_name != 0U;
            entry.import_optional = info->import_optional != 0U;
            std::uint32_t index = 0;
            const libuasset::Status status = package->package.add_import(entry, index);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_import_index = index;
            return UASSET_OK;
        });
}

uasset_status uasset_package_add_export(uasset_package* package, const uasset_export_info* info,
                                        const uint8_t* payload, size_t payload_size,
                                        uint32_t* out_export_index, uasset_error* error) {
    return guard_c_api_operation(
        error, "package-mutations", "Unexpected export table append failure",
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_export_index == nullptr ||
                (payload == nullptr && payload_size != 0)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Package, export info, payload and output index are invalid");
            }
            libuasset::ExportEntry entry;
            entry.class_index = info->class_index;
            entry.super_index = info->super_index;
            entry.template_index = info->template_index;
            entry.outer_index = info->outer_index;
            entry.object_name.index = info->object_name.index;
            entry.object_name.number = info->object_name.number;
            entry.object_flags = info->object_flags;
            entry.forced_export = info->forced_export != 0U;
            entry.not_for_client = info->not_for_client != 0U;
            entry.not_for_server = info->not_for_server != 0U;
            entry.is_inherited_instance = info->is_inherited_instance != 0U;
            entry.not_always_loaded_for_editor_game = info->not_always_loaded_for_editor_game != 0U;
            entry.is_asset = info->is_asset != 0U;
            entry.generate_public_hash = info->generate_public_hash != 0U;
            entry.package_flags = info->package_flags;
            entry.first_export_dependency = info->first_export_dependency;
            entry.serialization_before_serialization_dependencies =
                info->serialization_before_serialization_dependencies;
            entry.create_before_serialization_dependencies =
                info->create_before_serialization_dependencies;
            entry.serialization_before_create_dependencies =
                info->serialization_before_create_dependencies;
            entry.create_before_create_dependencies = info->create_before_create_dependencies;
            entry.has_script_offsets = package->package.summary.versions.ue5 >=
                                       libuasset::ue5_version::kScriptSerializationOffset;
            entry.script_serialization_start_offset = info->script_serialization_start_offset;
            entry.script_serialization_end_offset = info->script_serialization_end_offset;
            std::span<const std::uint8_t> bytes;
            if (payload_size != 0) {
                bytes = std::span<const std::uint8_t>(payload, payload_size);
            }
            std::uint32_t index = 0;
            const ExportAppendCheckpoint checkpoint = capture_export_append(package->package);
            libuasset::Status status;
            try {
                const libuasset::LoadedExportAppendProof proof =
                    package->package.programmatic
                        ? libuasset::LoadedExportAppendProof::none
                        : libuasset::LoadedExportAppendProof::canonical_offset_independent_uobject;
                status = package->package.add_export(entry, bytes, index, proof);
            } catch (...) {
                rollback_export_append(package->package, checkpoint);
                throw;
            }
            if (!status) {
                rollback_export_append(package->package, checkpoint);
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            *out_export_index = index;
            return UASSET_OK;
        });
}

} // extern "C"
