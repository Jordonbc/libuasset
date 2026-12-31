// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/section_inspection.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <utility>

#include "api/advanced/package/c_api_section_inspection_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
#include "api/common/c_api_parse_limits_internal.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "package/package_section_inspection.h"
#include "package/package_source.h"
#include "package/package_util.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::SectionInspectionSnapshot;
using libuasset::c_api_detail::fill_export_info;
using libuasset::c_api_detail::fill_import_info;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::parse_public_parse_limits;
using libuasset::c_api_detail::path_from_utf8;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::status_from_category;
using namespace libuasset::inspection_api;

/** Source label used for opened in-memory inputs. */
constexpr const char* GMemorySource = "<memory>";

/** Opens one file-backed inspection with shared validation and cleanup. */
uasset_package_inspection* open_file_inspection(const char* path_utf8, uint32_t section_flags,
                                                const uasset_parse_limits* limits,
                                                uasset_error* error, bool mapped) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    uasset_package_inspection* result = nullptr;
    const uasset_status status = guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            libuasset::ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
            if (!path) {
                set_error(error, path.error());
                return status_from_category(path.error().category);
            }
            ParseLimits parsed_limits;
            if (!parse_public_parse_limits(limits, parsed_limits)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "uasset_parse_limits is malformed or out of range", kInspectionSection);
            }
            const libuasset::Status classification = libuasset::classify_package_path(*path);
            if (!classification) {
                set_error(error, libuasset::add_source_context(classification.error(), path_utf8));
                return status_from_category(classification.error().category);
            }
            const libuasset::Status siblings = libuasset::check_split_segments(*path);
            if (!siblings) {
                set_error(error, libuasset::add_source_context(siblings.error(), path_utf8));
                return status_from_category(siblings.error().category);
            }
            libuasset::ValueResult<std::shared_ptr<libuasset::ByteSource>> source =
                mapped ? libuasset::open_mapped_file_source(*path)
                       : libuasset::open_positioned_file_source(*path);
            if (!source) {
                set_error(error, libuasset::add_source_context(source.error(), path_utf8));
                return status_from_category(source.error().category);
            }
            libuasset::ValueResult<SectionInspectionSnapshot> snapshot =
                libuasset::inspect_package_sections_source(*source, section_flags, parsed_limits);
            if (!snapshot) {
                set_error(error, libuasset::add_source_context(snapshot.error(), path_utf8));
                return status_from_category(snapshot.error().category);
            }
            std::unique_ptr<uasset_package_inspection> handle =
                std::make_unique<uasset_package_inspection>();
            handle->snapshot = std::move(*snapshot);
            result = handle.release();
            return UASSET_OK;
        },
        "Unexpected selective inspection failure", "Failed to allocate selective inspection",
        false);
    return status == UASSET_OK ? result : nullptr;
}

} // namespace

extern "C" {

uasset_package_inspection* uasset_package_inspection_open_memory(const uint8_t* data, size_t size,
                                                                 uint32_t section_flags,
                                                                 const uasset_parse_limits* limits,
                                                                 uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    uasset_package_inspection* result = nullptr;
    const uasset_status status = guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr && size != 0U) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Memory buffer is NULL with nonzero size", kInspectionSection);
            }
            ParseLimits parsed_limits;
            if (!parse_public_parse_limits(limits, parsed_limits)) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "uasset_parse_limits is malformed or out of range", kInspectionSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::ValueResult<SectionInspectionSnapshot> snapshot =
                libuasset::inspect_package_sections(bytes, section_flags, parsed_limits);
            if (!snapshot) {
                set_error(error, libuasset::add_source_context(snapshot.error(), GMemorySource));
                return status_from_category(snapshot.error().category);
            }
            std::unique_ptr<uasset_package_inspection> handle =
                std::make_unique<uasset_package_inspection>();
            handle->snapshot = std::move(*snapshot);
            result = handle.release();
            return UASSET_OK;
        },
        "Unexpected selective inspection failure", "Failed to allocate selective inspection",
        // Preserve the original routing of length_error through the unexpected failure message.
        false);
    return status == UASSET_OK ? result : nullptr;
}

uasset_package_inspection* uasset_package_inspection_open_file(const char* path_utf8,
                                                               uint32_t section_flags,
                                                               const uasset_parse_limits* limits,
                                                               uasset_error* error) {
    return open_file_inspection(path_utf8, section_flags, limits, error, false);
}

uasset_package_inspection*
uasset_package_inspection_open_file_mapped(const char* path_utf8, uint32_t section_flags,
                                           const uasset_parse_limits* limits, uasset_error* error) {
    return open_file_inspection(path_utf8, section_flags, limits, error, true);
}

void uasset_package_inspection_release(uasset_package_inspection* inspection) {
    delete inspection;
}

uasset_status uasset_package_inspection_get_summary(const uasset_package_inspection* inspection,
                                                    uasset_package_inspection_summary* out_summary,
                                                    uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            if (inspection == nullptr || out_summary == nullptr) {
                return invalid_get_argument(error,
                                            "Inspection and output summary must be non-NULL");
            }
            const SectionInspectionSnapshot& snapshot = inspection->snapshot;
            const libuasset::PackageSummary& summary = snapshot.summary;
            std::memset(out_summary, 0, sizeof(*out_summary));
            out_summary->struct_size = static_cast<std::uint32_t>(sizeof(*out_summary));
            out_summary->requested_sections = snapshot.requested_sections;
            out_summary->loaded_sections = snapshot.loaded_sections;
            out_summary->file_size = snapshot.file_size;
            out_summary->summary_end_offset = summary.summary_end_offset;
            out_summary->package_flags = summary.package_flags;
            out_summary->effective_package_flags = summary.effective_package_flags();
            out_summary->legacy_file_version = summary.versions.legacy_file_version;
            out_summary->legacy_ue3_version = summary.versions.legacy_ue3_version;
            out_summary->file_version_ue4 = summary.versions.ue4;
            out_summary->file_version_ue5 = summary.versions.ue5;
            out_summary->file_version_licensee = summary.versions.licensee;
            out_summary->custom_version_count =
                static_cast<std::uint32_t>(summary.custom_versions.size());
            out_summary->name_count = static_cast<std::uint32_t>(summary.name_count);
            out_summary->import_count = static_cast<std::uint32_t>(summary.import_count);
            out_summary->export_count = static_cast<std::uint32_t>(summary.export_count);
            out_summary->soft_package_reference_count =
                static_cast<std::uint32_t>(summary.soft_package_references_count);
            out_summary->soft_object_path_count =
                static_cast<std::uint32_t>(summary.soft_object_paths_count);
            out_summary->import_type_hierarchy_count =
                static_cast<std::uint32_t>(summary.import_type_hierarchies_count);
            out_summary->gatherable_text_count =
                static_cast<std::uint32_t>(summary.gatherable_text_data_count);
            out_summary->preload_dependency_count = summary.preload_dependency_count;
            out_summary->total_header_size = summary.total_header_size;
            out_summary->bulk_data_start_offset = summary.bulk_data_start_offset;
            out_summary->payload_toc_offset = summary.payload_toc_offset;
            out_summary->data_resource_offset = summary.data_resource_offset;
            out_summary->has_saved_hash = summary.has_saved_hash ? 1U : 0U;
            out_summary->has_depends_map = summary.depends_offset != 0 ? 1U : 0U;
            out_summary->has_package_metadata = summary.metadata_offset != 0 ? 1U : 0U;
            out_summary->has_thumbnail_table = summary.thumbnail_table_offset != 0 ? 1U : 0U;
            out_summary->has_asset_registry_data =
                summary.asset_registry_data_offset != 0 ? 1U : 0U;
            out_summary->has_world_tile_info = summary.world_tile_info_data_offset != 0 ? 1U : 0U;
            out_summary->has_offset_table =
                summary.legacy_unpacked.offset_table_offset > 0 ? 1U : 0U;
            out_summary->has_trailer = summary.payload_toc_offset > 0 ? 1U : 0U;
            out_summary->byte_swapped = summary.byte_swapped ? 1U : 0U;
            std::memcpy(out_summary->saved_hash, summary.saved_hash.data(),
                        sizeof(out_summary->saved_hash));
            out_summary->diagnostic_count = snapshot.diagnostic_count;
            return UASSET_OK;
        },
        "Unexpected selective summary read failure");
}

uasset_status
uasset_package_inspection_get_package_name(const uasset_package_inspection* inspection,
                                           uasset_string* out_name, uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (inspection == nullptr || out_name == nullptr) {
        return invalid_get_argument(error, "Inspection and output string must be non-NULL");
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string name = inspection->snapshot.summary.package_name.to_utf8();
            return inspection_strings({{&name, out_name}}, error,
                                      "Failed to allocate package name");
        },
        "Unexpected package name failure");
}

uint32_t uasset_package_inspection_name_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_NAMES)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.names.size());
}

uasset_status uasset_package_inspection_get_name(const uasset_package_inspection* inspection,
                                                 uint32_t name_index, uasset_string* out_name,
                                                 uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_NAMES, "Name table", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_name == nullptr) {
        return invalid_get_argument(error, "Inspection and output string must be non-NULL");
    }
    if (name_index >= inspection->snapshot.names.size()) {
        return invalid_get_argument(error, "Name index is out of range");
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string name = inspection->snapshot.names[name_index].name.to_utf8();
            return inspection_strings({{&name, out_name}}, error, "Failed to allocate name entry");
        },
        "Unexpected name entry failure");
}

uint32_t uasset_package_inspection_import_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_IMPORTS)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.imports.size());
}

uasset_status uasset_package_inspection_get_import(const uasset_package_inspection* inspection,
                                                   uint32_t import_index,
                                                   uasset_import_info* out_info,
                                                   uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_IMPORTS, "Import table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            if (import_index >= inspection->snapshot.imports.size()) {
                return invalid_get_argument(error, "Import index is out of range");
            }
            fill_import_info(inspection->snapshot.imports[import_index], *out_info);
            return UASSET_OK;
        },
        "Unexpected import table read failure");
}

uint32_t uasset_package_inspection_export_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_EXPORTS)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.exports.size());
}

uasset_status uasset_package_inspection_get_export(const uasset_package_inspection* inspection,
                                                   uint32_t export_index,
                                                   uasset_export_info* out_info,
                                                   uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_EXPORTS, "Export table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_info == nullptr) {
                return invalid_get_argument(error, "Inspection and output info must be non-NULL");
            }
            if (export_index >= inspection->snapshot.exports.size()) {
                return invalid_get_argument(error, "Export index is out of range");
            }
            fill_export_info(inspection->snapshot.exports[export_index], *out_info);
            return UASSET_OK;
        },
        "Unexpected export table read failure");
}

uint32_t
uasset_package_inspection_depends_export_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_DEPENDS)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.depends_export_dependencies.size());
}

uint32_t uasset_package_inspection_depends_count(const uasset_package_inspection* inspection,
                                                 uint32_t export_index, uasset_error* error) {
    const uasset_status ready =
        section_ready(inspection, UASSET_INSPECTION_DEPENDS, "Depends map", error);
    if (ready != UASSET_OK) {
        return 0U;
    }
    if (export_index >= inspection->snapshot.depends_export_dependencies.size()) {
        invalid_get_argument(error, "Export dependency index is out of range");
        return 0U;
    }
    return static_cast<std::uint32_t>(
        inspection->snapshot.depends_export_dependencies[export_index].size());
}

uasset_status uasset_package_inspection_get_depends(const uasset_package_inspection* inspection,
                                                    uint32_t export_index,
                                                    uint32_t dependency_index,
                                                    int32_t* out_package_index,
                                                    uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_DEPENDS, "Depends map", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_package_index == nullptr) {
                return invalid_get_argument(error,
                                            "Inspection and output pointer must be non-NULL");
            }
            if (export_index >= inspection->snapshot.depends_export_dependencies.size()) {
                return invalid_get_argument(error, "Export dependency index is out of range");
            }
            const std::vector<std::int32_t>& dependencies =
                inspection->snapshot.depends_export_dependencies[export_index];
            if (dependency_index >= dependencies.size()) {
                return invalid_get_argument(error, "Dependency index is out of range");
            }
            *out_package_index = dependencies[dependency_index];
            return UASSET_OK;
        },
        "Unexpected depends map read failure");
}

uint32_t
uasset_package_inspection_preload_dependency_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_PRELOAD_DEPENDENCIES)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.preload_dependencies.size());
}

uasset_status
uasset_package_inspection_get_preload_dependency(const uasset_package_inspection* inspection,
                                                 uint32_t dependency_index,
                                                 int32_t* out_package_index, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_PRELOAD_DEPENDENCIES,
                              "Preload dependency table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_package_index == nullptr) {
                return invalid_get_argument(error,
                                            "Inspection and output pointer must be non-NULL");
            }
            if (dependency_index >= inspection->snapshot.preload_dependencies.size()) {
                return invalid_get_argument(error, "Preload dependency index is out of range");
            }
            *out_package_index = inspection->snapshot.preload_dependencies[dependency_index];
            return UASSET_OK;
        },
        "Unexpected preload dependency read failure");
}

uint32_t uasset_package_inspection_soft_package_reference_count(
    const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES)) {
        return 0U;
    }
    return static_cast<std::uint32_t>(inspection->snapshot.soft_package_references.size());
}

uasset_status uasset_package_inspection_get_soft_package_reference(
    const uasset_package_inspection* inspection, uint32_t reference_index,
    uasset_name_ref* out_name, uasset_error* error) {
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status ready =
                section_ready(inspection, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
                              "Soft package reference table", error);
            if (ready != UASSET_OK) {
                return ready;
            }
            if (out_name == nullptr) {
                return invalid_get_argument(error, "Inspection and output name must be non-NULL");
            }
            if (reference_index >= inspection->snapshot.soft_package_references.size()) {
                return invalid_get_argument(error, "Soft package reference index is out of range");
            }
            const libuasset::NameRef& reference =
                inspection->snapshot.soft_package_references[reference_index];
            *out_name = uasset_name_ref{reference.index, reference.number};
            return UASSET_OK;
        },
        "Unexpected soft package reference read failure");
}

uint32_t
uasset_package_inspection_soft_object_path_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_SOFT_OBJECT_PATHS)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.soft_object_paths.size());
}

uasset_status uasset_package_inspection_get_soft_object_path(
    const uasset_package_inspection* inspection, uint32_t path_index,
    uasset_inspection_soft_object_path_info* out_info, uasset_string* out_sub_path,
    uasset_string* out_legacy_sub_path, uasset_string* out_legacy_full_path, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_SOFT_OBJECT_PATHS,
                                              "Soft object path table", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_sub_path == nullptr || out_legacy_sub_path == nullptr ||
        out_legacy_full_path == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and all soft object path outputs must be non-NULL");
    }
    if (path_index >= inspection->snapshot.soft_object_paths.size()) {
        return invalid_get_argument(error, "Soft object path index is out of range");
    }
    const libuasset::SoftObjectPath& path = inspection->snapshot.soft_object_paths[path_index];
    uasset_inspection_soft_object_path_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    switch (path.variant) {
    case libuasset::SoftObjectPath::Variant::modern_direct:
        info.variant = static_cast<uint32_t>(UASSET_INSPECTION_SOFT_PATH_MODERN_DIRECT);
        break;
    case libuasset::SoftObjectPath::Variant::legacy_fname_fstring:
        info.variant = static_cast<uint32_t>(UASSET_INSPECTION_SOFT_PATH_LEGACY_FNAME_FSTRING);
        break;
    case libuasset::SoftObjectPath::Variant::legacy_fstring_only:
        info.variant = static_cast<uint32_t>(UASSET_INSPECTION_SOFT_PATH_LEGACY_FSTRING_ONLY);
        break;
    }
    info.package_name = uasset_name_ref{path.package_name.index, path.package_name.number};
    info.asset_name = uasset_name_ref{path.asset_name.index, path.asset_name.number};
    info.legacy_asset_path =
        uasset_name_ref{path.legacy_asset_path.index, path.legacy_asset_path.number};
    info.has_legacy_raw_sub_path_wire = path.legacy_raw_sub_path_wire.empty() ? 0U : 1U;
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string sub_path = path.sub_path.bytes;
            const std::string legacy_sub_path = path.legacy_sub_path.to_utf8();
            const std::string legacy_full_path = path.legacy_full_path.to_utf8();
            const uasset_status status =
                inspection_strings({{&sub_path, out_sub_path},
                                    {&legacy_sub_path, out_legacy_sub_path},
                                    {&legacy_full_path, out_legacy_full_path}},
                                   error, "Failed to allocate soft object path text");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected soft object path failure");
}

uint32_t
uasset_package_inspection_gatherable_text_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr || !loaded(inspection->snapshot, UASSET_INSPECTION_GATHERABLE_TEXT)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.gatherable_text.size());
}

uasset_status uasset_package_inspection_get_gatherable_text(
    const uasset_package_inspection* inspection, uint32_t entry_index,
    uasset_gatherable_text_info* out_info, uasset_string* out_namespace,
    uasset_string* out_source_string, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_GATHERABLE_TEXT,
                                              "Gatherable text section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_namespace == nullptr || out_source_string == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and gatherable text outputs must be non-NULL");
    }
    if (entry_index >= inspection->snapshot.gatherable_text.size()) {
        return invalid_get_argument(error, "Gatherable text entry index is out of range");
    }
    const libuasset::GatherableTextData& entry = inspection->snapshot.gatherable_text[entry_index];
    uasset_gatherable_text_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    info.context_count = static_cast<uint32_t>(entry.contexts.size());
    info.source_metadata_entry_count = static_cast<uint32_t>(entry.source_metadata.entries.size());
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string ns = entry.namespace_name.to_utf8();
            const std::string source = entry.source_string.to_utf8();
            const uasset_status status =
                inspection_strings({{&ns, out_namespace}, {&source, out_source_string}}, error,
                                   "Failed to allocate gatherable text strings");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected gatherable text failure");
}

uasset_status uasset_package_inspection_get_gatherable_text_context(
    const uasset_package_inspection* inspection, uint32_t entry_index, uint32_t context_index,
    uasset_gatherable_text_context_info* out_info, uasset_string* out_key_name,
    uasset_string* out_site_description, uasset_string* out_dev_notes, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_GATHERABLE_TEXT,
                                              "Gatherable text section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_info == nullptr || out_key_name == nullptr || out_site_description == nullptr ||
        out_dev_notes == nullptr) {
        return invalid_get_argument(error, "Inspection and context outputs must be non-NULL");
    }
    if (entry_index >= inspection->snapshot.gatherable_text.size() ||
        context_index >= inspection->snapshot.gatherable_text[entry_index].contexts.size()) {
        return invalid_get_argument(error, "Gatherable text context index is out of range");
    }
    const libuasset::TextSourceSiteContext& context =
        inspection->snapshot.gatherable_text[entry_index].contexts[context_index];
    uasset_gatherable_text_context_info info{};
    info.struct_size = static_cast<uint32_t>(sizeof(info));
    info.info_metadata_entry_count = static_cast<uint32_t>(context.info_metadata.entries.size());
    info.key_metadata_entry_count = static_cast<uint32_t>(context.key_metadata.entries.size());
    info.is_editor_only = context.is_editor_only ? 1U : 0U;
    info.is_optional = context.is_optional ? 1U : 0U;
    info.has_dev_notes = context.has_dev_notes ? 1U : 0U;
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string key = context.key_name.to_utf8();
            const std::string site = context.site_description.to_utf8();
            const std::string notes = context.dev_notes.to_utf8();
            const uasset_status status = inspection_strings(
                {{&key, out_key_name}, {&site, out_site_description}, {&notes, out_dev_notes}},
                error, "Failed to allocate gatherable context strings");
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        },
        "Unexpected gatherable context failure");
}

uint32_t
uasset_package_inspection_metadata_object_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_PACKAGE_METADATA)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.metadata.object_entries.size());
}

uasset_status
uasset_package_inspection_get_metadata_object(const uasset_package_inspection* inspection,
                                              uint32_t object_index, uasset_string* out_object_path,
                                              uint32_t* out_tag_count, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_PACKAGE_METADATA,
                                              "Package metadata section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_object_path == nullptr || out_tag_count == nullptr) {
        return invalid_get_argument(error,
                                    "Inspection and metadata object outputs must be non-NULL");
    }
    if (object_index >= inspection->snapshot.metadata.object_entries.size()) {
        return invalid_get_argument(error, "Metadata object index is out of range");
    }
    const libuasset::MetadataObjectEntry& entry =
        inspection->snapshot.metadata.object_entries[object_index];
    const uint32_t tag_count = static_cast<uint32_t>(entry.tags.size());
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            const std::string path = libuasset::format_inspection_soft_object_path(
                inspection->snapshot, entry.object_path);
            const uasset_status status = inspection_strings(
                {{&path, out_object_path}}, error, "Failed to allocate metadata object path");
            if (status != UASSET_OK) {
                return status;
            }
            *out_tag_count = tag_count;
            return UASSET_OK;
        },
        "Unexpected metadata object path failure");
}

uasset_status uasset_package_inspection_get_metadata_object_tag(
    const uasset_package_inspection* inspection, uint32_t object_index, uint32_t tag_index,
    uasset_string* out_key, uasset_string* out_value, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_PACKAGE_METADATA,
                                              "Package metadata section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_key == nullptr || out_value == nullptr) {
        return invalid_get_argument(error, "Inspection and metadata tag outputs must be non-NULL");
    }
    if (object_index >= inspection->snapshot.metadata.object_entries.size() ||
        tag_index >= inspection->snapshot.metadata.object_entries[object_index].tags.size()) {
        return invalid_get_argument(error, "Metadata object tag index is out of range");
    }
    const libuasset::MetadataTag& tag =
        inspection->snapshot.metadata.object_entries[object_index].tags[tag_index];
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            std::string key;
            if (!libuasset::resolve_inspection_name(inspection->snapshot, tag.key, key)) {
                return make_error_status(
                    error, UASSET_ERROR_MALFORMED_STRUCTURE, ErrorCategory::malformed_structure,
                    "Metadata tag key is unavailable in the name table", kInspectionSection);
            }
            const std::string value = tag.value.to_utf8();
            return inspection_strings({{&key, out_key}, {&value, out_value}}, error,
                                      "Failed to allocate metadata tag strings");
        },
        "Unexpected metadata tag failure");
}

uint32_t
uasset_package_inspection_metadata_root_count(const uasset_package_inspection* inspection) {
    if (inspection == nullptr ||
        !loaded(inspection->snapshot, UASSET_INSPECTION_PACKAGE_METADATA)) {
        return 0U;
    }
    return static_cast<uint32_t>(inspection->snapshot.metadata.root_entries.size());
}

uasset_status
uasset_package_inspection_get_metadata_root(const uasset_package_inspection* inspection,
                                            uint32_t root_index, uasset_string* out_key,
                                            uasset_string* out_value, uasset_error* error) {
    const uasset_status ready = section_ready(inspection, UASSET_INSPECTION_PACKAGE_METADATA,
                                              "Package metadata section", error);
    if (ready != UASSET_OK) {
        return ready;
    }
    if (out_key == nullptr || out_value == nullptr) {
        return invalid_get_argument(error, "Inspection and metadata root outputs must be non-NULL");
    }
    if (root_index >= inspection->snapshot.metadata.root_entries.size()) {
        return invalid_get_argument(error, "Metadata root index is out of range");
    }
    const libuasset::MetadataRootEntry& entry =
        inspection->snapshot.metadata.root_entries[root_index];
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            std::string key;
            if (!libuasset::resolve_inspection_name(inspection->snapshot, entry.key, key)) {
                return make_error_status(
                    error, UASSET_ERROR_MALFORMED_STRUCTURE, ErrorCategory::malformed_structure,
                    "Metadata root key is unavailable in the name table", kInspectionSection);
            }
            const std::string value = entry.value.to_utf8();
            return inspection_strings({{&key, out_key}, {&value, out_value}}, error,
                                      "Failed to allocate metadata root strings");
        },
        "Unexpected metadata root failure");
}

} // extern "C"
