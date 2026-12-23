#include "package_section_validation.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "package_sections.h"

namespace libuasset {

namespace {

/** ELocMetadataType discriminator values documented by specification 18. */
constexpr std::int32_t kLocMetadataNoneType = 0;
constexpr std::int32_t kLocMetadataBoolType = 1;
constexpr std::int32_t kLocMetadataStringType = 2;
constexpr std::int32_t kLocMetadataArrayType = 3;
constexpr std::int32_t kLocMetadataObjectType = 4;

static_assert(kLocMetadataNoneType == 0 && kLocMetadataBoolType == 1 &&
                  kLocMetadataStringType == 2 && kLocMetadataArrayType == 3 &&
                  kLocMetadataObjectType == 4,
              "LocMetadata type discriminators must match specification 18");

/** Fixed serialized header size of one FObjectThumbnail payload. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;

/** Builds a malformed-structure validation error with path and limit fields. */
Error section_validation_error(std::string message, std::string_view section,
                               std::string_view path, std::string limit,
                               std::uint64_t offset, bool has_offset) {
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message),
                             std::string(section));
    error.path = std::string(path);
    error.limit = std::move(limit);
    if (has_offset) {
        error.offset = offset;
        error.has_offset = true;
    }
    return error;
}

} // namespace

Status validate_section_field_offset(std::int32_t offset, std::uint64_t header_limit,
                                     std::string_view section, std::string_view field) {
    if (offset < 0) {
        return std::unexpected(section_validation_error(
            std::string(field) + " is negative (" + std::to_string(offset) + ")",
            section, field, "minimum=0", 0U, false));
    }
    if (offset != 0 && static_cast<std::uint64_t>(offset) > header_limit) {
        const std::uint64_t value = static_cast<std::uint64_t>(offset);
        return std::unexpected(section_validation_error(
            std::string(field) + " " + std::to_string(value) +
                " is outside the header limit " + std::to_string(header_limit),
            section, field, "maximum=header_limit=" + std::to_string(header_limit), value,
            true));
    }
    return {};
}

Status validate_nonnegative_section_count(std::int32_t count, std::string_view section,
                                          std::string_view field) {
    if (count < 0) {
        return std::unexpected(section_validation_error(
            std::string(field) + " is negative (" + std::to_string(count) + ")", section,
            field, "minimum=0", 0U, false));
    }
    return {};
}

Status validate_section_unsigned_field_offset(std::uint64_t offset, std::uint64_t header_limit,
                                             std::string_view section, std::string_view field) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(section_validation_error(
            std::string(field) + " " + std::to_string(offset) +
                " is negative or exceeds the signed int32 offset range",
            section, field, "range=0..2147483647", offset, true));
    }
    return validate_section_field_offset(static_cast<std::int32_t>(offset), header_limit, section,
                                         field);
}

Status validate_section_count_limit(std::int32_t count, std::uint64_t max_entries,
                                    std::string_view section, std::string_view field) {
    const Status nonnegative = validate_nonnegative_section_count(count, section, field);
    if (!nonnegative) {
        return nonnegative;
    }
    const std::uint64_t value = static_cast<std::uint64_t>(count);
    if (value > max_entries) {
        return std::unexpected(section_validation_error(
            std::string(field) + " " + std::to_string(value) + " exceeds configured limit " +
                std::to_string(max_entries),
            section, field, "maximum=" + std::to_string(max_entries), 0U, false));
    }
    return {};
}

Status validate_section_range_bounds(std::uint64_t offset, std::uint64_t length,
                                     std::uint64_t limit, std::string_view section,
                                     std::string_view field) {
    if (offset > limit) {
        return std::unexpected(section_validation_error(
            std::string(field) + " offset " + std::to_string(offset) +
                " exceeds containing limit " + std::to_string(limit),
            section, field, "maximum=" + std::to_string(limit), offset, true));
    }
    if (length > limit - offset) {
        return std::unexpected(section_validation_error(
            std::string(field) + " span [" + std::to_string(offset) + ", +" +
                std::to_string(length) + ") exceeds containing limit " + std::to_string(limit),
            section, field,
            "maximum=" + std::to_string(length > limit - offset ? limit - offset : 0U),
            offset, true));
    }
    return {};
}

Status validate_loc_metadata_value_type(std::int32_t type, std::uint64_t offset) {
    constexpr const char* kLocMetadataSection = "loc-metadata";
    constexpr const char* kLocMetadataPath = "LocMetadataValue.Type";
    constexpr const char* kLocMetadataLimit = "Boolean=1|String=2|Array=3|Object=4";
    if (type == kLocMetadataNoneType) {
        return std::unexpected(section_validation_error(
            "LocMetadata value type None (0) is invalid on load", kLocMetadataSection,
            kLocMetadataPath, kLocMetadataLimit, offset, true));
    }
    if (type < kLocMetadataBoolType || type > kLocMetadataObjectType) {
        return std::unexpected(section_validation_error(
            "LocMetadata value type " + std::to_string(type) +
                " is outside the supported range [1,4]",
            kLocMetadataSection, kLocMetadataPath, kLocMetadataLimit, offset, true));
    }
    return {};
}

Status validate_thumbnail_section_structure(const ThumbnailSection& section) {
    constexpr const char* kThumbnailSection = "thumbnails";
    if (!section.present) {
        return {};
    }
    if (section.entries.empty()) {
        return {};
    }
    if (section.offset == 0U) {
        return std::unexpected(section_validation_error(
            "Thumbnail table offset is zero while thumbnail entries are present",
            kThumbnailSection, "ThumbnailTableOffset", "nonzero-required-for-present-table", 0U,
            false));
    }
    for (std::size_t index = 0U; index < section.entries.size(); ++index) {
        const ThumbnailTableEntry& entry = section.entries[index];
        const ObjectThumbnail& thumbnail = entry.thumbnail;
        const std::string path_prefix =
            "thumbnails[" + std::to_string(index) + "]";
        if (thumbnail.width < 0) {
            return std::unexpected(section_validation_error(
                path_prefix + ".ImageWidth is negative (" + std::to_string(thumbnail.width) +
                    ")",
                kThumbnailSection, path_prefix + ".ImageWidth", "minimum=0",
                entry.original_payload_offset, true));
        }
        if (thumbnail.height < 0) {
            return std::unexpected(section_validation_error(
                path_prefix + ".ImageHeight is negative after normalization (" +
                    std::to_string(thumbnail.height) + ")",
                kThumbnailSection, path_prefix + ".ImageHeight", "minimum=0",
                entry.original_payload_offset, true));
        }
        if ((thumbnail.width == 0) != (thumbnail.height == 0)) {
            return std::unexpected(section_validation_error(
                path_prefix + " has mismatched zero width/height (" +
                    std::to_string(thumbnail.width) + "x" +
                    std::to_string(thumbnail.height) + ")",
                kThumbnailSection, path_prefix + ".ImageWidth/ImageHeight",
                "zero-width-and-height-paired", entry.original_payload_offset, true));
        }
        if (thumbnail.width == 0 && !thumbnail.compressed_data.empty()) {
            return std::unexpected(section_validation_error(
                path_prefix + " has zero dimensions but carries " +
                    std::to_string(thumbnail.compressed_data.size()) + " image bytes",
                kThumbnailSection, path_prefix + ".CompressedImageData",
                "empty-when-zero-dimensions", entry.original_payload_offset, true));
        }
        if (entry.original_payload_offset == 0U) {
            return std::unexpected(section_validation_error(
                path_prefix + ".FileOffset must be nonzero for a stored thumbnail payload",
                kThumbnailSection, path_prefix + ".FileOffset", "minimum=1",
                entry.original_payload_offset, true));
        }
        if (entry.original_payload_size < kThumbnailPayloadHeaderSize) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload size " + std::to_string(entry.original_payload_size) +
                    " is smaller than the fixed thumbnail header",
                kThumbnailSection, path_prefix + ".FileOffset",
                "minimum=" + std::to_string(kThumbnailPayloadHeaderSize),
                entry.original_payload_offset, true));
        }
        const std::uint64_t max_offset =
            std::numeric_limits<std::uint64_t>::max() - entry.original_payload_size;
        if (entry.original_payload_offset > max_offset) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload range overflows 64-bit offsets", kThumbnailSection,
                path_prefix + ".FileOffset", "checked-range", entry.original_payload_offset,
                true));
        }
        const std::uint64_t payload_end =
            entry.original_payload_offset + entry.original_payload_size;
        if (entry.original_payload_offset >= section.offset ||
            payload_end > section.offset) {
            return std::unexpected(section_validation_error(
                path_prefix + " payload range [" +
                    std::to_string(entry.original_payload_offset) + ", " +
                    std::to_string(payload_end) + ") is not before ThumbnailTableOffset " +
                    std::to_string(section.offset),
                kThumbnailSection, path_prefix + ".FileOffset",
                "payload-range-before-table-offset", entry.original_payload_offset, true));
        }
    }
    return {};
}

} // namespace libuasset
