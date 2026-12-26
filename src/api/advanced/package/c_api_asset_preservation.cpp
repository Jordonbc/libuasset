#include <libuasset/advanced/package/asset_preservation.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>

struct uasset_asset_preservation_report {
    struct CustomVersionEntry {
        uasset_custom_version_info info{};
        std::string key;
        std::string friendly_name;
        std::string registered_name;
    };

    uasset_asset_preservation_info info{};
    uasset_package_summary_metadata summary_metadata{};
    uasset_asset_export_inspection asset_inspection{};
    std::vector<std::uint8_t> payload;
    std::vector<CustomVersionEntry> custom_versions;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-preservation";

/** Copies one owned C string into a std::string; the owner releases the buffer. */
void take_string(const OwnedUassetString& source, std::string& destination) {
    const uasset_string& value = source.value();
    if (value.data != nullptr) {
        destination.assign(value.data, value.length);
    }
}

/** Classifies one stored package index using the public reference classifier. */
uasset_status classify_index(uasset_package* package, std::int32_t package_index, std::uint32_t* out_kind,
                         uasset_error* error) {
    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    std::int32_t resolved = 0;
    const uasset_status status =
        uasset_package_classify_reference(package, package_index, &kind, &resolved, error);
    if (status != UASSET_OK) {
        return status;
    }
    *out_kind = static_cast<std::uint32_t>(kind);
    return UASSET_OK;
}

/** Copies all custom-version entries from the package into the report. */
uasset_status copy_custom_versions(uasset_package* package, uasset_asset_preservation_report& report,
                               uasset_error* error) {
    const std::uint32_t count = uasset_package_custom_version_count(package);
    report.custom_versions.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_custom_version_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        OwnedUassetString key;
        OwnedUassetString friendly_name;
        OwnedUassetString registered_name;
        const uasset_status status = uasset_package_get_custom_version(
            package, index, &info, key.out(), friendly_name.out(), registered_name.out(), error);
        if (status != UASSET_OK) {
            return status;
        }
        uasset_asset_preservation_report::CustomVersionEntry entry;
        entry.info = info;
        entry.info.struct_size = static_cast<std::uint32_t>(sizeof(entry.info));
        take_string(key, entry.key);
        take_string(friendly_name, entry.friendly_name);
        take_string(registered_name, entry.registered_name);
        report.custom_versions.push_back(std::move(entry));
    }
    report.info.custom_version_count = static_cast<std::uint32_t>(report.custom_versions.size());
    report.info.flags |= UASSET_ASSET_PRESERVATION_FLAG_CUSTOM_VERSIONS_PRESERVED;
    return UASSET_OK;
}

/** Counts special tag metadata forms without interpreting unknown values. */
void collect_tag_counts(const uasset_tagged_property_list* list, uasset_asset_preservation_report& report) {
    const std::uint32_t count = uasset_tagged_property_list_count(list);
    report.info.tagged_property_count = count;
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_tagged_property_info tag{};
        tag.struct_size = static_cast<std::uint32_t>(sizeof(tag));
        if (uasset_tagged_property_list_get(list, ordinal, &tag, nullptr) != UASSET_OK) {
            continue;
        }
        if (tag.has_unknown_flags != 0U) {
            ++report.info.unknown_flag_tag_count;
        }
        if (tag.has_tag_extensions != 0U) {
            ++report.info.extension_tag_count;
        }
        if (tag.skipped_serialize != 0U) {
            ++report.info.skipped_tag_count;
        }
    }
    if (report.info.unknown_flag_tag_count != 0U) {
        report.info.flags |= UASSET_ASSET_PRESERVATION_FLAG_UNKNOWN_TAG_FLAGS_PRESENT;
    }
    if (report.info.extension_tag_count != 0U) {
        report.info.flags |= UASSET_ASSET_PRESERVATION_FLAG_TAG_EXTENSIONS_PRESENT;
    }
    if (report.info.skipped_tag_count != 0U) {
        report.info.flags |= UASSET_ASSET_PRESERVATION_FLAG_SKIPPED_TAGS_PRESENT;
    }
}

/** True when any raw summary metadata offset indicates a metadata section. */
bool metadata_sections_present(const uasset_package_summary_metadata& metadata) noexcept {
    return metadata.metadata_offset != 0 || metadata.thumbnail_table_offset != 0 ||
           metadata.asset_registry_data_offset != 0 || metadata.world_tile_info_data_offset != 0;
}

/** Shared preservation inspection implementation. */
uasset_status inspect_impl(const uasset_package* package, std::uint32_t export_index,
                       uasset_asset_preservation_report** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and preservation output are required", GSection);
            }
            uasset_package* mutable_package = const_cast<uasset_package*>(package);
            uasset_package_info package_info{};
            package_info.struct_size = static_cast<std::uint32_t>(sizeof(package_info));
            const uasset_status info_status =
                uasset_package_get_info(mutable_package, &package_info, error);
            if (info_status != UASSET_OK) {
                return info_status;
            }
            uasset_export_info export_info{};
            const uasset_status export_status =
                uasset_package_get_export(mutable_package, export_index, &export_info, error);
            if (export_status != UASSET_OK) {
                return export_status;
            }
            uasset_package_summary_metadata summary_metadata{};
            summary_metadata.struct_size = static_cast<std::uint32_t>(sizeof(summary_metadata));
            const uasset_status summary_status =
                uasset_package_get_summary_metadata(package, &summary_metadata, error);
            if (summary_status != UASSET_OK) {
                return summary_status;
            }
            uasset_asset_export_inspection inspection{};
            inspection.struct_size = static_cast<std::uint32_t>(sizeof(inspection));
            const uasset_status inspect_status =
                uasset_package_inspect_asset_export(package, export_index, &inspection, error);
            if (inspect_status != UASSET_OK) {
                return inspect_status;
            }
            const std::uint8_t* payload_data = nullptr;
            std::size_t payload_size = 0U;
            const uasset_status payload_status = uasset_package_get_export_payload(
                mutable_package, export_index, &payload_data, &payload_size, error);
            if (payload_status != UASSET_OK) {
                return payload_status;
            }

            std::unique_ptr<uasset_asset_preservation_report> report =
                std::make_unique<uasset_asset_preservation_report>();
            report->info.struct_size = static_cast<std::uint32_t>(sizeof(report->info));
            report->info.export_index = export_index;
            report->info.asset_family = inspection.family;
            report->info.package_flags = package_info.package_flags;
            report->info.effective_package_flags = package_info.effective_package_flags;
            report->info.legacy_file_version = package_info.legacy_file_version;
            report->info.file_version_ue4 = package_info.file_version_ue4;
            report->info.file_version_ue5 = package_info.file_version_ue5;
            report->info.file_version_licensee = package_info.file_version_licensee;
            report->info.byte_swapped = package_info.byte_swapped;
            if (package_info.byte_swapped != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_BYTE_SWAPPED;
            }
            report->info.outer_index = export_info.outer_index;
            report->info.class_index = export_info.class_index;
            report->info.super_index = export_info.super_index;
            report->info.template_index = export_info.template_index;
            report->info.serial_offset = export_info.serial_offset;
            report->info.serial_size = export_info.serial_size;
            const uasset_status outer_status =
                classify_index(mutable_package, export_info.outer_index,
                               &report->info.outer_reference_kind, error);
            if (outer_status != UASSET_OK) {
                return outer_status;
            }
            const uasset_status class_status =
                classify_index(mutable_package, export_info.class_index,
                               &report->info.class_reference_kind, error);
            if (class_status != UASSET_OK) {
                return class_status;
            }
            const uasset_status super_status =
                classify_index(mutable_package, export_info.super_index,
                               &report->info.super_reference_kind, error);
            if (super_status != UASSET_OK) {
                return super_status;
            }
            report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_SUBOBJECT_ORDERING_PRESERVED;

            report->summary_metadata = summary_metadata;
            report->summary_metadata.struct_size =
                static_cast<std::uint32_t>(sizeof(report->summary_metadata));
            report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_METADATA_FIELDS_PRESERVED;
            if (metadata_sections_present(summary_metadata)) {
                report->info.has_metadata_sections = 1U;
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_METADATA_SECTIONS_PRESENT;
            }

            report->asset_inspection = inspection;
            report->asset_inspection.struct_size =
                static_cast<std::uint32_t>(sizeof(report->asset_inspection));
            report->info.has_property_frame = inspection.has_property_frame;
            report->info.has_opaque_native_block = inspection.has_opaque_native_block;
            report->info.has_cooked_flag = inspection.has_cooked_flag;
            report->info.is_cooked = inspection.is_cooked;
            report->info.tagged_stream_offset = inspection.tagged_stream_offset;
            report->info.tagged_stream_length = inspection.tagged_stream_length;
            report->info.opaque_native_offset = inspection.opaque_native_offset;
            report->info.opaque_native_size = inspection.opaque_native_size;
            if (inspection.has_strip_flags != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_STRIP_FLAGS_PRESENT;
            }
            if (inspection.has_shader_map_blocks != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_SHADER_MAP_BLOCKS_PRESENT;
            }
            if (inspection.has_data_table_section != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_DATA_TABLE_SECTION_PRESENT;
            }
            if (inspection.has_anim_compressed_flag != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_ANIM_COMPRESSED_FLAG_PRESENT;
            }
            if (inspection.has_sound_wave_flags != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_SOUND_WAVE_FLAGS_PRESENT;
            }
            if (inspection.has_opaque_native_block != 0U) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT;
                if (inspection.opaque_is_cooked_only != 0U) {
                    report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_COOKED_ONLY;
                }
            }
            if (inspection.has_property_frame != 0U &&
                inspection.tagged_stream_offset <= payload_size &&
                inspection.tagged_stream_length <= payload_size - inspection.tagged_stream_offset) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED;
            }
            uasset_error cooked_error{};
            const uasset_status cooked_status =
                uasset_asset_export_validate_uncooked(&inspection, &cooked_error);
            report->info.cooked_validation_status = static_cast<std::uint32_t>(cooked_status);
            if (cooked_status == UASSET_ERROR_UNSUPPORTED_COOKED) {
                report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED;
            }

            if (payload_size != 0U) {
                report->payload.assign(payload_data, payload_data + payload_size);
            }
            report->info.payload_size = static_cast<std::uint64_t>(report->payload.size());
            report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_EXPORT_PAYLOAD_PRESERVED;

            uasset_status custom_status = copy_custom_versions(mutable_package, *report, error);
            if (custom_status != UASSET_OK) {
                return custom_status;
            }

            uasset_object_property_frame frame{};
            frame.struct_size = static_cast<std::uint32_t>(sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            uasset_error frame_error{};
            const uasset_status frame_status = uasset_package_read_export_properties(
                mutable_package, export_index, &frame, &list, &frame_error);
            if (frame_status == UASSET_OK && list != nullptr) {
                collect_tag_counts(list, *report);
                if (report->info.has_property_frame == 0U && frame.stream.offset <= payload_size &&
                    frame.stream.length <= payload_size - frame.stream.offset) {
                    report->info.has_property_frame = 1U;
                    report->info.tagged_stream_offset = frame.stream.offset;
                    report->info.tagged_stream_length = frame.stream.length;
                    report->info.flags |= UASSET_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED;
                }
            }
            uasset_tagged_property_list_release(list);
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected asset preservation inspection failure");
}

/** Shared validation helper for borrowed byte views. */
uasset_status validate_raw_outputs(const uasset_asset_preservation_report* report,
                               const std::uint8_t** out_data, std::size_t* out_size,
                               uasset_error* error) {
    if (report == nullptr || out_data == nullptr || out_size == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report and raw byte outputs are required", GSection);
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_inspect_asset_preservation(const uasset_package* package,
                                                std::uint32_t export_index,
                                                uasset_asset_preservation_report** out_report,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return inspect_impl(package, export_index, out_report, error); },
        GSection, "Unexpected preserved asset inspection failure");
}

uasset_status uasset_asset_preservation_get_info(const uasset_asset_preservation_report* report,
                                         uasset_asset_preservation_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and info output are required", GSection);
            }
            *out = report->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected preservation info read failure");
}

uasset_status uasset_asset_preservation_get_summary_metadata(const uasset_asset_preservation_report* report,
                                                     uasset_package_summary_metadata* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and summary metadata output are required",
                                    GSection);
            }
            *out = report->summary_metadata;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected preservation summary metadata read failure");
}

uasset_status uasset_asset_preservation_get_asset_inspection(const uasset_asset_preservation_report* report,
                                                     uasset_asset_export_inspection* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and asset inspection output are required",
                                    GSection);
            }
            *out = report->asset_inspection;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected preservation asset inspection read failure");
}

uasset_status uasset_asset_preservation_get_export_payload(const uasset_asset_preservation_report* report,
                                                   const std::uint8_t** out_data,
                                                   std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != UASSET_OK) {
                return valid;
            }
            *out_data = report->payload.empty() ? nullptr : report->payload.data();
            *out_size = report->payload.size();
            return UASSET_OK;
        },
        GSection, "Unexpected preservation export payload read failure");
}

uasset_status uasset_asset_preservation_get_tagged_stream(const uasset_asset_preservation_report* report,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != UASSET_OK) {
                return valid;
            }
            if (report->info.has_property_frame == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export has no discovered tagged property stream", GSection);
            }
            if (report->info.tagged_stream_offset > report->payload.size() ||
                report->info.tagged_stream_length >
                    report->payload.size() - report->info.tagged_stream_offset) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Tagged stream span exceeds retained payload", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(report->info.tagged_stream_offset);
            const std::size_t size = static_cast<std::size_t>(report->info.tagged_stream_length);
            *out_data = size == 0U ? nullptr : report->payload.data() + offset;
            *out_size = size;
            return UASSET_OK;
        },
        GSection, "Unexpected preservation tagged stream read failure");
}

uasset_status uasset_asset_preservation_get_opaque_native(const uasset_asset_preservation_report* report,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != UASSET_OK) {
                return valid;
            }
            if (report->info.has_opaque_native_block == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export has no opaque native block", GSection);
            }
            if (report->info.opaque_native_offset > report->payload.size() ||
                report->info.opaque_native_size >
                    report->payload.size() - report->info.opaque_native_offset) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Opaque native span exceeds retained payload", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(report->info.opaque_native_offset);
            const std::size_t size = static_cast<std::size_t>(report->info.opaque_native_size);
            *out_data = size == 0U ? nullptr : report->payload.data() + offset;
            *out_size = size;
            return UASSET_OK;
        },
        GSection, "Unexpected preservation opaque native read failure");
}

std::uint32_t
uasset_asset_preservation_custom_version_count(const uasset_asset_preservation_report* report) {
    if (report == nullptr || report->custom_versions.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->custom_versions.size());
}

uasset_status uasset_asset_preservation_get_custom_version(const uasset_asset_preservation_report* report,
                                                   std::uint32_t index,
                                                   uasset_custom_version_info* out_info,
                                                   uasset_string* out_key, uasset_string* out_friendly_name,
                                                   uasset_string* out_registered_name,
                                                   uasset_error* error) {
    if (report == nullptr || out_info == nullptr || index >= report->custom_versions.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Preservation report, version index and info output are required",
                            GSection);
    }
    if ((out_key != nullptr && (out_key == out_friendly_name || out_key == out_registered_name)) ||
        (out_friendly_name != nullptr && out_friendly_name == out_registered_name)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Custom version string outputs must be distinct", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_asset_preservation_report::CustomVersionEntry& entry =
                report->custom_versions[index];
            OwnedUassetString key;
            OwnedUassetString friendly;
            OwnedUassetString registered;
            uasset_status status = UASSET_OK;
            if (out_key != nullptr) {
                status = make_uasset_string(entry.key, key.out(), error);
            }
            if (status == UASSET_OK && out_friendly_name != nullptr) {
                status = make_uasset_string(entry.friendly_name, friendly.out(), error);
            }
            if (status == UASSET_OK && out_registered_name != nullptr) {
                status = make_uasset_string(entry.registered_name, registered.out(), error);
            }
            if (status != UASSET_OK) {
                return status;
            }
            if (out_key != nullptr) {
                *out_key = key.release();
            }
            if (out_friendly_name != nullptr) {
                *out_friendly_name = friendly.release();
            }
            if (out_registered_name != nullptr) {
                *out_registered_name = registered.release();
            }
            *out_info = entry.info;
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
            return UASSET_OK;
        },
        GSection, "Unexpected custom version copy failure");
}

void uasset_asset_preservation_report_release(uasset_asset_preservation_report* report) {
    delete report;
}
