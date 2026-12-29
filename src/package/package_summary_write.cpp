// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include "core/error.h"
#include "format/serialization_archive.h"
#include "package/package_summary_fields.h"

namespace libuasset {

using namespace summary_fields;

Status write_package_summary(BinaryWriter& writer, const PackageSummary& summary,
                             std::uint64_t* saved_hash_offset) {
    SaveArchive archive(writer, SerializationContext(summary.versions));

    Status status = archive.u32(kPackageFileTag);
    if (!status) {
        return status;
    }

    ValueResult<std::int32_t> raw_legacy = pack_legacy_file_version(
        summary.versions.legacy_file_version, summary.legacy_unpacked.offset_table_offset);
    if (!raw_legacy) {
        return std::unexpected(raw_legacy.error());
    }
    status = archive.i32(*raw_legacy);
    if (!status) {
        return status;
    }

    status = summary_fields::global_versions(archive, summary);
    if (!status) {
        return status;
    }

    const bool saved_hash_gate = summary.versions.ue5 >= GSavedHashGate;
    if (saved_hash_gate) {
        status = summary_fields::saved_hash_digest(archive, summary, saved_hash_offset);
        if (!status) {
            return status;
        }
        status = summary_fields::total_header_size(archive, summary);
        if (!status) {
            return status;
        }
    }

    status = summary.custom_versions.write(writer, summary.versions.legacy_file_version);
    if (!status) {
        return status;
    }

    if (!saved_hash_gate) {
        status = summary_fields::total_header_size(archive, summary);
        if (!status) {
            return status;
        }
    }

    const VersionView versions(summary.versions, summary.custom_versions);
    const bool omit_filtered_fields = summary.is_filter_editor_only();
    status = summary_fields::header_prefix(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::fields_after_filter_probe(archive, summary, omit_filtered_fields);
    if (!status) {
        return status;
    }
    status = summary_fields::guid_fields(archive, summary, omit_filtered_fields);
    if (!status) {
        return status;
    }
    status = summary_fields::generations_block(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::engine_versions_block(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::compression_flags(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::compression_chunks_block(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::package_source_block(archive, summary);
    if (!status) {
        return status;
    }
    status = summary_fields::cook_packages_block(archive, summary);
    if (!status) {
        return status;
    }
    return summary_fields::tail_fields_block(archive, summary);
}

} // namespace libuasset
