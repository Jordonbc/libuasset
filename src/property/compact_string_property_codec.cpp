// SPDX-License-Identifier: MPL-2.0

#include "property/compact_string_property_codec.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "property/property_values.h"

namespace libuasset::property_detail {
namespace {

constexpr const char* GSection = "compact-string-property";

/** Validate UTF-8 as Unicode without changing or returning converted code units. */
Status validate_encoding(std::uint32_t encoding, std::string_view bytes) {
if (encoding == GCompactStringUtf8) {
const ValueResult<std::u16string> validated = utf8_to_utf16(bytes);
if (!validated) {
return std::unexpected(validated.error());
}
}
return {};
}

} // namespace

ValueResult<CompactStringProperty> read_compact_string_property(const Package& package,
PropertyStreamRange range, std::uint32_t ordinal) {
const ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(package, range);
if (!parsed) {
return std::unexpected(parsed.error());
}
const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
if (ordinal >= tags.size() || tags[ordinal].terminator) {
return std::unexpected(make_error(ErrorCategory::invalid_argument,
"Invalid compact string property ordinal", GSection));
}
const TaggedPropertyTag& tag = tags[ordinal];
const bool shape_ok = tag.modern
? (!tag.type_tree.empty() && tag.type_tree.front().children.empty() &&
tag.type_tree.front().name.number == 0)
: (tag.legacy_type.number == 0 && !tag.has_legacy_inner_type &&
!tag.has_legacy_value_type && !tag.has_legacy_struct_name &&
!tag.has_legacy_enum_name);
if (!shape_ok || !tag.has_value_bytes || tag.has_unknown_flags ||
tag.has_binary_or_native_serialize || tag.bool_true ||
(tag.has_overridable_information && tag.experimental_overridable_logic) ||
(tag.has_external_objects && tag.experimental_external_objects)) {
return std::unexpected(make_error(ErrorCategory::unsupported_operation,
"Expected a plain Utf8StrProperty or AnsiStrProperty tag", GSection));
}
std::uint32_t encoding = 0U;
if (tag.root_type_name == "Utf8StrProperty") {
encoding = GCompactStringUtf8;
} else if (tag.root_type_name == "AnsiStrProperty") {
encoding = GCompactStringAnsi;
} else {
return std::unexpected(make_error(ErrorCategory::unsupported_operation,
"Tag is not Utf8StrProperty or AnsiStrProperty", GSection));
}
const std::size_t offset = static_cast<std::size_t>(range.offset + tag.value_offset);
BinaryReader reader(parsed->payload.subspan(offset, static_cast<std::size_t>(tag.value_size)),
package.byte_swapped);
ValueResult<std::string> bytes = reader.read_compact_bytes(package.limits);
if (!bytes) {
return std::unexpected(bytes.error());
}
if (reader.remaining() != 0) {
return std::unexpected(make_error(ErrorCategory::malformed_property,
"Compact string does not consume the full tagged value", GSection, reader.position()));
}
const Status valid = validate_encoding(encoding, *bytes);
if (!valid) {
return std::unexpected(
make_error(ErrorCategory::malformed_property, valid.error().message, GSection));
}
return CompactStringProperty{encoding, std::move(*bytes), offset, parsed->payload};
}

Status write_compact_string_property(Package& package, PropertyStreamRange range,
std::uint32_t ordinal, std::uint32_t encoding,
std::span<const std::uint8_t> bytes) {
const ValueResult<CompactStringProperty> field =
read_compact_string_property(package, range, ordinal);
if (!field) {
return std::unexpected(field.error());
}
if (encoding != field->encoding || bytes.size() != field->bytes.size()) {
return std::unexpected(make_error(ErrorCategory::unsupported_operation,
"Compact string edit would change its encoding or byte count", GSection));
}
const std::string_view new_bytes =
bytes.empty() ? std::string_view{}
: std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
const Status valid = validate_encoding(encoding, new_bytes);
if (!valid) {
return std::unexpected(make_error(ErrorCategory::invalid_argument, valid.error().message,
GSection));
}
if (new_bytes == field->bytes) {
return {};
}
BinaryWriter writer(package.byte_swapped);
const Status encoded = writer.write_compact_bytes(new_bytes);
if (!encoded) {
return encoded;
}
const std::vector<std::uint8_t>& value = writer.bytes();
std::vector<std::uint8_t> replacement(field->export_payload.begin(), field->export_payload.end());
std::copy(value.begin(), value.end(),
replacement.begin() + static_cast<std::ptrdiff_t>(field->value_offset));
const ExportEntry& entry = package.exports.entries()[range.export_index];
return package.set_export_payload(range.export_index, replacement,
entry.script_serialization_start_offset, entry.script_serialization_end_offset);
}

} // namespace libuasset::property_detail
