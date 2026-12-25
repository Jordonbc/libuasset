#include "libuasset/libuasset_bool.h"

#include <cstring>
#include <span>
#include <vector>

#include "binary_io.h"
#include "c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* kSection = "bool-property";
constexpr uint8_t kTrue = 1;
constexpr unsigned GBool32Width = 4U;

lu_status report(lu_error* error, lu_status status, const char* description) noexcept {
    return tagged_error(error, status, description, kSection);
}

struct Field {
    std::span<const uint8_t> export_bytes;
    size_t offset;
    uint8_t mask;

    uint8_t get() const noexcept {
        return (export_bytes[offset] & mask) ? kTrue : 0;
    }
};

ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Bool index is outside the tagged stream", kSection));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    const bool plain_type = tag.root_type_name == "BoolProperty" &&
                            (tag.modern ? tag.type_tree.front().children.empty() &&
                                              tag.type_tree.front().name.number == 0
                                        : tag.legacy_type.number == 0 && tag.has_legacy_bool_value);
    if (plain_type && tag.size != 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "A tagged BoolProperty must have Size=0", kSection,
                                          tag.tag_offset));
    }
    if (!plain_type || tag.skipped_serialize || tag.has_binary_or_native_serialize ||
        tag.has_unknown_flags || tag.has_value_bytes ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported inline BoolProperty", kSection));
    }
    if (tag.bool_wire_mask == 0 || tag.bool_wire_offset < tag.tag_offset ||
        tag.bool_wire_offset - tag.tag_offset >= tag.tag_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Inline bool lies outside its tag header", kSection));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.bool_wire_offset),
                 tag.bool_wire_mask};
}
} // namespace

lu_status lu_bool_value_decode(const uint8_t* data, size_t size, uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!data || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing bool input or output");
            if (size != 1 || *data > kTrue)
                return report(error, LU_ERROR_MALFORMED_PROPERTY,
                              "Expected exactly one byte of 0 or 1");
            *out = *data;
            return LU_OK;
        },
        kSection);
}

lu_status lu_archive_bool_decode(uint8_t swapped, const uint8_t* data, size_t size, uint8_t* out,
                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!data || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Missing archive bool input or output");
            if (size != GBool32Width)
                return report(error, LU_ERROR_MALFORMED_PROPERTY,
                              "Generic archive bool requires exactly four bytes");
            BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped != 0U);
            bool value = false;
            if (!reader.read_bool32(value))
                return report(error, LU_ERROR_MALFORMED_PROPERTY,
                              "Generic archive bool must be 0 or 1");
            *out = value ? kTrue : 0U;
            return LU_OK;
        },
        kSection);
}

lu_status lu_bool_property_value_get(const lu_property_value* value, uint32_t node_index,
                                     uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!value || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Missing property value or bool output");
            lu_value_node_info info;
            std::memset(&info, 0, sizeof(info));
            const lu_status status = lu_property_value_get_node(value, node_index, &info, error);
            if (status != LU_OK)
                return status;
            if (info.kind != LU_VALUE_BOOL)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Property value node is not a decoded Boolean value");
            *out = info.boolean != 0U ? kTrue : 0U;
            return LU_OK;
        },
        kSection);
}

lu_status lu_bool_value_encode(uint8_t value, uint8_t* out, size_t size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!out || size != 1 || value > kTrue)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Expected 0 or 1 and one output byte");
            *out = value;
            return LU_OK;
        },
        kSection);
}

lu_status lu_archive_bool_encode(uint8_t value, uint8_t swapped, uint8_t* out, size_t size,
                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out == nullptr || swapped > 1U || size != GBool32Width || value > kTrue) {
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Expected 0 or 1, a byte order and four output bytes");
            }
            BinaryWriter writer(swapped != 0U);
            writer.write_bool32(value != 0U);
            std::memcpy(out, writer.bytes().data(), GBool32Width);
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_get_bool_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            *out = field->get();
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_bool_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || value > kTrue)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Missing package or invalid bool input");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            if (field->get() == value)
                return LU_OK;
            std::vector<uint8_t> replacement(field->export_bytes.begin(),
                                             field->export_bytes.end());
            uint8_t& encoded = replacement[field->offset];
            encoded = static_cast<uint8_t>((encoded & ~field->mask) | (value ? field->mask : 0));
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? LU_OK : set_error(error, result.error());
        },
        kSection);
}
