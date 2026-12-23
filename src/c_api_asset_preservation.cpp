#include "libuasset/libuasset_asset_preservation.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_asset_types.h"
#include "libuasset/libuasset_metadata.h"
#include "libuasset/libuasset_object_properties.h"
#include "libuasset/libuasset_summary_metadata.h"
#include "libuasset/libuasset_tagged.h"

struct lu_asset_preservation_report {
    struct CustomVersionEntry {
        lu_custom_version_info info{};
        std::string key;
        std::string friendly_name;
        std::string registered_name;
    };

    lu_asset_preservation_info info{};
    lu_package_summary_metadata summary_metadata{};
    lu_asset_export_inspection asset_inspection{};
    std::vector<std::uint8_t> payload;
    std::vector<CustomVersionEntry> custom_versions;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-preservation";

/**
 * Owns one C-allocated string buffer until it is released or transferred.
 *
 * Construction starts with a null buffer so a C API call may populate the
 * wrapped storage directly and still have any allocated buffer freed when the
 * owner is destroyed. Ownership can be handed back to a caller with release().
 */
class OwnedLuString {
  public:
    OwnedLuString() = default;
    OwnedLuString(const OwnedLuString&) = delete;
    OwnedLuString& operator=(const OwnedLuString&) = delete;

    /** Releases any buffer that has not been transferred. */
    ~OwnedLuString() {
        lu_string_release(&value_);
    }

    /** Returns writable storage for a C API string output. */
    lu_string* out() noexcept {
        return &value_;
    }

    /** Returns the currently owned buffer without transferring ownership. */
    const lu_string& value() const noexcept {
        return value_;
    }

    /** Transfers ownership of the buffer to the caller and resets the owner. */
    lu_string release() noexcept {
        lu_string released = value_;
        value_ = lu_string{nullptr, 0U};
        return released;
    }

  private:
    lu_string value_{nullptr, 0U};
};

/** Copies one owned C string into a std::string; the owner releases the buffer. */
void take_string(const OwnedLuString& source, std::string& destination) {
    const lu_string& value = source.value();
    if (value.data != nullptr) {
        destination.assign(value.data, value.length);
    }
}

/** Classifies one stored package index using the public reference classifier. */
lu_status classify_index(lu_package* package, std::int32_t package_index, std::uint32_t* out_kind,
                         lu_error* error) {
    lu_reference_kind kind = LU_REFERENCE_NULL;
    std::int32_t resolved = 0;
    const lu_status status =
        lu_package_classify_reference(package, package_index, &kind, &resolved, error);
    if (status != LU_OK) {
        return status;
    }
    *out_kind = static_cast<std::uint32_t>(kind);
    return LU_OK;
}

/** Copies all custom-version entries from the package into the report. */
lu_status copy_custom_versions(lu_package* package, lu_asset_preservation_report& report,
                               lu_error* error) {
    const std::uint32_t count = lu_package_custom_version_count(package);
    report.custom_versions.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_custom_version_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        OwnedLuString key;
        OwnedLuString friendly_name;
        OwnedLuString registered_name;
        const lu_status status = lu_package_get_custom_version(
            package, index, &info, key.out(), friendly_name.out(), registered_name.out(), error);
        if (status != LU_OK) {
            return status;
        }
        lu_asset_preservation_report::CustomVersionEntry entry;
        entry.info = info;
        entry.info.struct_size = static_cast<std::uint32_t>(sizeof(entry.info));
        take_string(key, entry.key);
        take_string(friendly_name, entry.friendly_name);
        take_string(registered_name, entry.registered_name);
        report.custom_versions.push_back(std::move(entry));
    }
    report.info.custom_version_count = static_cast<std::uint32_t>(report.custom_versions.size());
    report.info.flags |= LU_ASSET_PRESERVATION_FLAG_CUSTOM_VERSIONS_PRESERVED;
    return LU_OK;
}

/** Counts special tag metadata forms without interpreting unknown values. */
void collect_tag_counts(const lu_tagged_property_list* list, lu_asset_preservation_report& report) {
    const std::uint32_t count = lu_tagged_property_list_count(list);
    report.info.tagged_property_count = count;
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        lu_tagged_property_info tag{};
        tag.struct_size = static_cast<std::uint32_t>(sizeof(tag));
        if (lu_tagged_property_list_get(list, ordinal, &tag, nullptr) != LU_OK) {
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
        report.info.flags |= LU_ASSET_PRESERVATION_FLAG_UNKNOWN_TAG_FLAGS_PRESENT;
    }
    if (report.info.extension_tag_count != 0U) {
        report.info.flags |= LU_ASSET_PRESERVATION_FLAG_TAG_EXTENSIONS_PRESENT;
    }
    if (report.info.skipped_tag_count != 0U) {
        report.info.flags |= LU_ASSET_PRESERVATION_FLAG_SKIPPED_TAGS_PRESENT;
    }
}

/** True when any raw summary metadata offset indicates a metadata section. */
bool metadata_sections_present(const lu_package_summary_metadata& metadata) noexcept {
    return metadata.metadata_offset != 0 || metadata.thumbnail_table_offset != 0 ||
           metadata.asset_registry_data_offset != 0 || metadata.world_tile_info_data_offset != 0;
}

/** Shared preservation inspection implementation. */
lu_status inspect_impl(const lu_package* package, std::uint32_t export_index,
                       lu_asset_preservation_report** out_report, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and preservation output are required", GSection);
            }
            lu_package* mutable_package = const_cast<lu_package*>(package);
            lu_package_info package_info{};
            package_info.struct_size = static_cast<std::uint32_t>(sizeof(package_info));
            const lu_status info_status =
                lu_package_get_info(mutable_package, &package_info, error);
            if (info_status != LU_OK) {
                return info_status;
            }
            lu_export_info export_info{};
            const lu_status export_status =
                lu_package_get_export(mutable_package, export_index, &export_info, error);
            if (export_status != LU_OK) {
                return export_status;
            }
            lu_package_summary_metadata summary_metadata{};
            summary_metadata.struct_size = static_cast<std::uint32_t>(sizeof(summary_metadata));
            const lu_status summary_status =
                lu_package_get_summary_metadata(package, &summary_metadata, error);
            if (summary_status != LU_OK) {
                return summary_status;
            }
            lu_asset_export_inspection inspection{};
            inspection.struct_size = static_cast<std::uint32_t>(sizeof(inspection));
            const lu_status inspect_status =
                lu_package_inspect_asset_export(package, export_index, &inspection, error);
            if (inspect_status != LU_OK) {
                return inspect_status;
            }
            const std::uint8_t* payload_data = nullptr;
            std::size_t payload_size = 0U;
            const lu_status payload_status = lu_package_get_export_payload(
                mutable_package, export_index, &payload_data, &payload_size, error);
            if (payload_status != LU_OK) {
                return payload_status;
            }

            std::unique_ptr<lu_asset_preservation_report> report =
                std::make_unique<lu_asset_preservation_report>();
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
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_BYTE_SWAPPED;
            }
            report->info.outer_index = export_info.outer_index;
            report->info.class_index = export_info.class_index;
            report->info.super_index = export_info.super_index;
            report->info.template_index = export_info.template_index;
            report->info.serial_offset = export_info.serial_offset;
            report->info.serial_size = export_info.serial_size;
            const lu_status outer_status =
                classify_index(mutable_package, export_info.outer_index,
                               &report->info.outer_reference_kind, error);
            if (outer_status != LU_OK) {
                return outer_status;
            }
            const lu_status class_status =
                classify_index(mutable_package, export_info.class_index,
                               &report->info.class_reference_kind, error);
            if (class_status != LU_OK) {
                return class_status;
            }
            const lu_status super_status =
                classify_index(mutable_package, export_info.super_index,
                               &report->info.super_reference_kind, error);
            if (super_status != LU_OK) {
                return super_status;
            }
            report->info.flags |= LU_ASSET_PRESERVATION_FLAG_SUBOBJECT_ORDERING_PRESERVED;

            report->summary_metadata = summary_metadata;
            report->summary_metadata.struct_size =
                static_cast<std::uint32_t>(sizeof(report->summary_metadata));
            report->info.flags |= LU_ASSET_PRESERVATION_FLAG_METADATA_FIELDS_PRESERVED;
            if (metadata_sections_present(summary_metadata)) {
                report->info.has_metadata_sections = 1U;
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_METADATA_SECTIONS_PRESENT;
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
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_STRIP_FLAGS_PRESENT;
            }
            if (inspection.has_shader_map_blocks != 0U) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_SHADER_MAP_BLOCKS_PRESENT;
            }
            if (inspection.has_data_table_section != 0U) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_DATA_TABLE_SECTION_PRESENT;
            }
            if (inspection.has_anim_compressed_flag != 0U) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_ANIM_COMPRESSED_FLAG_PRESENT;
            }
            if (inspection.has_sound_wave_flags != 0U) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_SOUND_WAVE_FLAGS_PRESENT;
            }
            if (inspection.has_opaque_native_block != 0U) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT;
                if (inspection.opaque_is_cooked_only != 0U) {
                    report->info.flags |= LU_ASSET_PRESERVATION_FLAG_OPAQUE_COOKED_ONLY;
                }
            }
            if (inspection.has_property_frame != 0U &&
                inspection.tagged_stream_offset <= payload_size &&
                inspection.tagged_stream_length <= payload_size - inspection.tagged_stream_offset) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED;
            }
            lu_error cooked_error{};
            const lu_status cooked_status =
                lu_asset_export_validate_uncooked(&inspection, &cooked_error);
            report->info.cooked_validation_status = static_cast<std::uint32_t>(cooked_status);
            if (cooked_status == LU_ERROR_UNSUPPORTED_COOKED) {
                report->info.flags |= LU_ASSET_PRESERVATION_FLAG_COOKED_REJECTED;
            }

            if (payload_size != 0U) {
                report->payload.assign(payload_data, payload_data + payload_size);
            }
            report->info.payload_size = static_cast<std::uint64_t>(report->payload.size());
            report->info.flags |= LU_ASSET_PRESERVATION_FLAG_EXPORT_PAYLOAD_PRESERVED;

            lu_status custom_status = copy_custom_versions(mutable_package, *report, error);
            if (custom_status != LU_OK) {
                return custom_status;
            }

            lu_object_property_frame frame{};
            frame.struct_size = static_cast<std::uint32_t>(sizeof(frame));
            lu_tagged_property_list* list = nullptr;
            lu_error frame_error{};
            const lu_status frame_status = lu_package_read_export_properties(
                mutable_package, export_index, &frame, &list, &frame_error);
            if (frame_status == LU_OK && list != nullptr) {
                collect_tag_counts(list, *report);
                if (report->info.has_property_frame == 0U && frame.stream.offset <= payload_size &&
                    frame.stream.length <= payload_size - frame.stream.offset) {
                    report->info.has_property_frame = 1U;
                    report->info.tagged_stream_offset = frame.stream.offset;
                    report->info.tagged_stream_length = frame.stream.length;
                    report->info.flags |= LU_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED;
                }
            }
            lu_tagged_property_list_release(list);
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected asset preservation inspection failure");
}

/** Shared validation helper for borrowed byte views. */
lu_status validate_raw_outputs(const lu_asset_preservation_report* report,
                               const std::uint8_t** out_data, std::size_t* out_size,
                               lu_error* error) {
    if (report == nullptr || out_data == nullptr || out_size == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report and raw byte outputs are required", GSection);
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_inspect_asset_preservation(const lu_package* package,
                                                std::uint32_t export_index,
                                                lu_asset_preservation_report** out_report,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return inspect_impl(package, export_index, out_report, error); },
        GSection, "Unexpected preserved asset inspection failure");
}

lu_status lu_asset_preservation_get_info(const lu_asset_preservation_report* report,
                                         lu_asset_preservation_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and info output are required", GSection);
            }
            *out = report->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected preservation info read failure");
}

lu_status lu_asset_preservation_get_summary_metadata(const lu_asset_preservation_report* report,
                                                     lu_package_summary_metadata* out,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and summary metadata output are required",
                                    GSection);
            }
            *out = report->summary_metadata;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected preservation summary metadata read failure");
}

lu_status lu_asset_preservation_get_asset_inspection(const lu_asset_preservation_report* report,
                                                     lu_asset_export_inspection* out,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Preservation report and asset inspection output are required",
                                    GSection);
            }
            *out = report->asset_inspection;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected preservation asset inspection read failure");
}

lu_status lu_asset_preservation_get_export_payload(const lu_asset_preservation_report* report,
                                                   const std::uint8_t** out_data,
                                                   std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != LU_OK) {
                return valid;
            }
            *out_data = report->payload.empty() ? nullptr : report->payload.data();
            *out_size = report->payload.size();
            return LU_OK;
        },
        GSection, "Unexpected preservation export payload read failure");
}

lu_status lu_asset_preservation_get_tagged_stream(const lu_asset_preservation_report* report,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != LU_OK) {
                return valid;
            }
            if (report->info.has_property_frame == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export has no discovered tagged property stream", GSection);
            }
            if (report->info.tagged_stream_offset > report->payload.size() ||
                report->info.tagged_stream_length >
                    report->payload.size() - report->info.tagged_stream_offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Tagged stream span exceeds retained payload", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(report->info.tagged_stream_offset);
            const std::size_t size = static_cast<std::size_t>(report->info.tagged_stream_length);
            *out_data = size == 0U ? nullptr : report->payload.data() + offset;
            *out_size = size;
            return LU_OK;
        },
        GSection, "Unexpected preservation tagged stream read failure");
}

lu_status lu_asset_preservation_get_opaque_native(const lu_asset_preservation_report* report,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = validate_raw_outputs(report, out_data, out_size, error);
            if (valid != LU_OK) {
                return valid;
            }
            if (report->info.has_opaque_native_block == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export has no opaque native block", GSection);
            }
            if (report->info.opaque_native_offset > report->payload.size() ||
                report->info.opaque_native_size >
                    report->payload.size() - report->info.opaque_native_offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Opaque native span exceeds retained payload", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(report->info.opaque_native_offset);
            const std::size_t size = static_cast<std::size_t>(report->info.opaque_native_size);
            *out_data = size == 0U ? nullptr : report->payload.data() + offset;
            *out_size = size;
            return LU_OK;
        },
        GSection, "Unexpected preservation opaque native read failure");
}

std::uint32_t
lu_asset_preservation_custom_version_count(const lu_asset_preservation_report* report) {
    if (report == nullptr || report->custom_versions.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->custom_versions.size());
}

lu_status lu_asset_preservation_get_custom_version(const lu_asset_preservation_report* report,
                                                   std::uint32_t index,
                                                   lu_custom_version_info* out_info,
                                                   lu_string* out_key, lu_string* out_friendly_name,
                                                   lu_string* out_registered_name,
                                                   lu_error* error) {
    if (report == nullptr || out_info == nullptr || index >= report->custom_versions.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Preservation report, version index and info output are required",
                            GSection);
    }
    if ((out_key != nullptr && (out_key == out_friendly_name || out_key == out_registered_name)) ||
        (out_friendly_name != nullptr && out_friendly_name == out_registered_name)) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Custom version string outputs must be distinct", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_asset_preservation_report::CustomVersionEntry& entry =
                report->custom_versions[index];
            OwnedLuString key;
            OwnedLuString friendly;
            OwnedLuString registered;
            lu_status status = LU_OK;
            if (out_key != nullptr) {
                status = make_lu_string(entry.key, key.out(), error);
            }
            if (status == LU_OK && out_friendly_name != nullptr) {
                status = make_lu_string(entry.friendly_name, friendly.out(), error);
            }
            if (status == LU_OK && out_registered_name != nullptr) {
                status = make_lu_string(entry.registered_name, registered.out(), error);
            }
            if (status != LU_OK) {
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
            return LU_OK;
        },
        GSection, "Unexpected custom version copy failure");
}

void lu_asset_preservation_report_release(lu_asset_preservation_report* report) {
    delete report;
}
