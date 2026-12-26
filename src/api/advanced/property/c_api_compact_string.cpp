#include <libuasset/advanced/property/compact_string.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "api/common/c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "compact-string-property";

/** Record the validated value's bytes and replacement location. */
struct CompactField {
    uint32_t encoding;
    std::string bytes;
    size_t value_offset;
    std::span<const uint8_t> export_payload;
};

/** Validate UTF-8 as Unicode without changing or returning converted code
 * units. */
Status validate_encoding(uint32_t encoding, std::string_view bytes) {
    if (encoding == UASSET_COMPACT_STRING_UTF8) {
        const ValueResult<std::u16string> validated = utf8_to_utf16(bytes);
        if (!validated)
            return std::unexpected(validated.error());
    }
    return {};
}

/** Read a bounded compact string using the explicit stored tag type. */
ValueResult<CompactField> read_field(const Package& package,
                                     const uasset_tagged_stream_range& range, uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    if (ordinal >= parsed->stream.properties.size() ||
        parsed->stream.properties[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid compact string property ordinal", GSection));
    const TaggedPropertyTag& tag = parsed->stream.properties[ordinal];
    const bool shape_ok = tag.modern
                              ? (!tag.type_tree.empty() && tag.type_tree.front().children.empty() &&
                                 tag.type_tree.front().name.number == 0)
                              : (tag.legacy_type.number == 0 && !tag.has_legacy_inner_type &&
                                 !tag.has_legacy_value_type && !tag.has_legacy_struct_name &&
                                 !tag.has_legacy_enum_name);
    if (!shape_ok || !tag.has_value_bytes || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize || tag.bool_true ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Expected a plain Utf8StrProperty or AnsiStrProperty tag",
                                          GSection));

    uint32_t encoding = 0;
    if (tag.root_type_name == "Utf8StrProperty")
        encoding = UASSET_COMPACT_STRING_UTF8;
    else if (tag.root_type_name == "AnsiStrProperty")
        encoding = UASSET_COMPACT_STRING_ANSI;
    else
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not Utf8StrProperty or AnsiStrProperty",
                                          GSection));
    const size_t offset = static_cast<size_t>(range.offset + tag.value_offset);
    BinaryReader reader(parsed->payload.subspan(offset, static_cast<size_t>(tag.value_size)),
                        package.byte_swapped);
    ValueResult<std::string> bytes = reader.read_compact_bytes(package.limits);
    if (!bytes)
        return std::unexpected(bytes.error());
    if (reader.remaining() != 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Compact string does not consume the full tagged value",
                                          GSection, reader.position()));
    const Status valid = validate_encoding(encoding, *bytes);
    if (!valid)
        return std::unexpected(
            make_error(ErrorCategory::malformed_property, valid.error().message, GSection));
    return CompactField{encoding, std::move(*bytes), offset, parsed->payload};
}
} // namespace

uasset_status uasset_package_get_compact_string_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal, uint32_t* out_encoding,
                                                         uint8_t** out_bytes, size_t* out_size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out_encoding || !out_bytes || !out_size)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or compact string output", GSection);
            const ValueResult<CompactField> field = read_field(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            uint8_t* output = nullptr;
            if (!field->bytes.empty()) {
                output = static_cast<uint8_t*>(std::malloc(field->bytes.size()));
                if (!output)
                    return tagged_error(error, UASSET_ERROR_INTERNAL,
                                        "Compact string allocation failed", GSection);
                std::memcpy(output, field->bytes.data(), field->bytes.size());
            }
            *out_size = field->bytes.size();
            *out_encoding = field->encoding;
            *out_bytes = output;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_compact_string_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal, uint32_t encoding,
                                                         const uint8_t* bytes, size_t size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || (!bytes && size != 0) ||
                (encoding != UASSET_COMPACT_STRING_UTF8 && encoding != UASSET_COMPACT_STRING_ANSI))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range, bytes or encoding", GSection);
            const ValueResult<CompactField> field = read_field(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            if (encoding != field->encoding || size != field->bytes.size())
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Compact string edit would change its encoding or byte count",
                                    GSection);
            const std::string_view new_bytes =
                size != 0 ? std::string_view(reinterpret_cast<const char*>(bytes), size)
                          : std::string_view{};
            const Status valid = validate_encoding(encoding, new_bytes);
            if (!valid)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    valid.error().message.c_str(), GSection);
            if (new_bytes == field->bytes)
                return UASSET_OK;
            BinaryWriter writer(package->package.byte_swapped);
            const Status encoded = writer.write_compact_bytes(new_bytes);
            if (!encoded)
                return set_error(error, encoded.error());
            const std::vector<uint8_t> value = writer.take_bytes();
            std::vector<uint8_t> replacement(field->export_payload.begin(),
                                             field->export_payload.end());
            std::copy(value.begin(), value.end(),
                      replacement.begin() + static_cast<ptrdiff_t>(field->value_offset));
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status changed = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return changed ? UASSET_OK : set_error(error, changed.error());
        },
        GSection);
}
