// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_wire.h"

#include <string_view>

#include "package/package_lookup.h"
#include "package/package_tables.h"

namespace libuasset::blueprint_wire {

Error reader_error(const Error& source, const char* field) {
    Error converted = source;
    if (converted.category == ErrorCategory::malformed_structure) {
        converted.category = ErrorCategory::malformed_property;
    }
    converted.section = GBlueprintSection;
    if (field != nullptr && field[0] != '\0') {
        converted.message = std::string(field) + ": " + converted.message;
    }
    return converted;
}

Status read_bool_field(BinaryReader& reader, const char* field, bool& out) {
    const Status status = reader.read_bool32(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

Status read_i32_field(BinaryReader& reader, const char* field, std::int32_t& out) {
    const Status status = reader.read_i32(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

Status read_u32_field(BinaryReader& reader, const char* field, std::uint32_t& out) {
    const Status status = reader.read_u32(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

Status read_guid_field(BinaryReader& reader, const char* field, Guid& out) {
    const Status status = reader.read_guid(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

std::optional<Guid> decode_guid_bytes(std::span<const std::uint8_t> bytes, bool swapped) noexcept {
    if (bytes.size() != 16U) {
        return std::nullopt;
    }
    BinaryReader reader(bytes, swapped);
    Guid guid;
    if (!reader.read_guid(guid) || !reader.at_end()) {
        return std::nullopt;
    }
    return guid;
}

Status read_u8_field(BinaryReader& reader, const char* field, std::uint8_t& out) {
    const Status status = reader.read_u8(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

Status validate_package_ref(const Package& package, std::int32_t raw_index, const char* field,
                            std::uint64_t offset) {
    const PackageIndexClassification classification =
        classify_package_index_for(package, raw_index);
    if (classification.valid) {
        return {};
    }
    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                      std::string(field) + " package index " +
                                          std::to_string(raw_index) + " is out of range for " +
                                          std::to_string(package.export_count()) + " exports and " +
                                          std::to_string(package.import_count()) + " imports",
                                      GBlueprintSection, offset));
}

ValueResult<std::string> decode_name_text(BinaryReader& reader, const Package& package,
                                          bool use_fname, const char* field) {
    if (!use_fname) {
        return decode_fstring_utf8(reader, package.limits, field);
    }
    NameRef reference;
    const Status name_status = reader.read_name_ref(reference);
    if (!name_status) {
        return std::unexpected(reader_error(name_status.error(), field));
    }
    const ValueResult<std::string> resolved = package.names.resolve_utf8(reference);
    if (!resolved) {
        Error converted = resolved.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    return *resolved;
}

ValueResult<NameRef> decode_validated_name_ref(BinaryReader& reader, const Package& package,
                                               const char* field) {
    NameRef reference;
    const Status read_status = reader.read_name_ref(reference);
    if (!read_status) {
        return std::unexpected(reader_error(read_status.error(), field));
    }
    const Status validation = package.names.validate_reference(reference, package.limits);
    if (!validation) {
        Error converted = validation.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    return reference;
}

ValueResult<std::string> decode_fstring_utf8(BinaryReader& reader, const ParseLimits& limits,
                                             const char* field) {
    const ValueResult<FString> text = reader.read_fstring(limits);
    if (!text) {
        return std::unexpected(reader_error(text.error(), field));
    }
    ValueResult<std::string> converted = text->to_utf8();
    if (!converted) {
        return std::unexpected(reader_error(converted.error(), field));
    }
    return *converted;
}

} // namespace libuasset::blueprint_wire
