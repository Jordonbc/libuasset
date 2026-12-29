// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_stock_struct_access.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "property/numeric_scalar_codec.h"
#include "property/tagged_stock_struct.h"

namespace libuasset::property_detail {
namespace {

constexpr std::uint32_t GWord32Bytes = sizeof(std::uint32_t);

ValueResult<LocatedStockStream> parse_located_stream(const Package& package,
                                                     PropertyStreamRange range) {
    ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(normalize_stock_framing_error(parsed.error()));
    }
    LocatedStockStream out;
    out.payload = parsed->payload;
    out.stream = std::move(parsed->stream);
    out.offset = parsed->offset;
    out.export_index = range.export_index;
    return out;
}

} // namespace

Error stock_struct_error(const char* section, ErrorCategory category, const char* message) {
    return make_error(category, message, section);
}

Error normalize_stock_framing_error(Error source) {
    if (source.category == ErrorCategory::malformed_structure) {
        source.category = ErrorCategory::malformed_property;
    }
    return source;
}

bool stock_member_array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

bool stock_scalar_property_named(const TaggedPropertyTag& tag,
                                 std::string_view type_name) noexcept {
    if (tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag)) {
        return false;
    }
    if (!tag.modern) {
        return std::string_view(tag.root_type_name) == type_name;
    }
    if (tag.type_tree.size() != 1U) {
        return false;
    }
    const TypeNameNode& scalar = tag.type_tree.front();
    return scalar.name.number == 0 && std::string_view(scalar.name_text) == type_name &&
           scalar.children.empty();
}

Status validate_stock_array_index(const TaggedPropertyTag& tag, const char* section) {
    if (tag.array_index < 0) {
        return std::unexpected(stock_struct_error(section, ErrorCategory::malformed_property,
                                                  "Stock struct property array index is negative"));
    }
    return {};
}

ValueResult<LocatedStockStream> open_stock_stream(const Package& package, PropertyStreamRange range,
                                                  const char* section,
                                                  const char* unknown_flags_message) {
    ValueResult<LocatedStockStream> out = parse_located_stream(package, range);
    if (!out) {
        return std::unexpected(out.error());
    }
    if (!understood_struct_framing(out->stream)) {
        return std::unexpected(stock_struct_error(section, ErrorCategory::unsupported_operation,
                                                  unknown_flags_message));
    }
    return out;
}

ValueResult<LocatedStockStream>
open_stock_struct_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                           const char* section, const char* ordinal_message,
                           const char* unsupported_message) {
    ValueResult<LocatedStockStream> out = parse_located_stream(package, outer);
    if (!out) {
        return std::unexpected(out.error());
    }
    const std::vector<TaggedPropertyTag>& tags = out->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(
            stock_struct_error(section, ErrorCategory::invalid_argument, ordinal_message));
    }
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(out->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        tag.root_type_name != "StructProperty") {
        return std::unexpected(
            stock_struct_error(section, ErrorCategory::unsupported_operation, unsupported_message));
    }
    out->tag = &out->stream.properties[ordinal];
    return out;
}

ValueResult<LocatedStockStream> open_nested_stock_stream(const Package& package,
                                                         const LocatedStockStream& parent,
                                                         const TaggedPropertyTag& field,
                                                         const char* section,
                                                         const char* unknown_flags_message) {
    if (!field.has_value_bytes) {
        return std::unexpected(stock_struct_error(section, ErrorCategory::malformed_property,
                                                  "Nested struct field has no value bytes"));
    }
    const PropertyStreamRange range{parent.offset + field.value_offset, field.value_size,
                                    parent.export_index, 0U};
    return open_stock_stream(package, range, section, unknown_flags_message);
}

ValueResult<std::span<const std::uint8_t>>
locate_stock_member_span(const LocatedStockStream& parent, const TaggedPropertyTag& field,
                         const StockMemberAccess& access) {
    if (!field.has_value_bytes ||
        (access.exact_size != 0U && field.value_size != access.exact_size)) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::malformed_property,
                                                  access.missing_message));
    }
    if (parent.offset > std::numeric_limits<std::uint64_t>::max() - field.value_offset) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::malformed_property,
                                                  access.overflow_message));
    }
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > parent.payload.size() || field.value_size > parent.payload.size() - start) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::malformed_property,
                                                  access.exceeds_message));
    }
    return parent.payload.subspan(static_cast<std::size_t>(start),
                                  static_cast<std::size_t>(field.value_size));
}

ValueResult<std::size_t> locate_stock_member_offset(const LocatedStockStream& parent,
                                                    const TaggedPropertyTag& field,
                                                    std::span<const std::uint8_t> replacement,
                                                    const StockMemberAccess& access) {
    const ValueResult<std::span<const std::uint8_t>> wire =
        locate_stock_member_span(parent, field, access);
    if (!wire) {
        return std::unexpected(wire.error());
    }
    const std::uint64_t start = parent.offset + field.value_offset;
    if (start > replacement.size() ||
        field.value_size > replacement.size() - static_cast<std::size_t>(start)) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::malformed_property,
                                                  access.exceeds_message));
    }
    return static_cast<std::size_t>(start);
}

ValueResult<NumericValue> read_stock_scalar_member(const Package& package,
                                                   const LocatedStockStream& stream,
                                                   const TaggedPropertyTag& field, NumericKind kind,
                                                   const StockMemberAccess& access) {
    const ValueResult<std::span<const std::uint8_t>> wire =
        locate_stock_member_span(stream, field, access);
    if (!wire) {
        return std::unexpected(wire.error());
    }
    const NumericType* type = numeric_type(kind);
    if (type == nullptr) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::internal_error,
                                                  "Unknown scalar kind"));
    }
    return decode_numeric_scalar(*type, package.byte_swapped, *wire);
}

Status write_stock_scalar_member(const Package& package, std::vector<std::uint8_t>& replacement,
                                 const LocatedStockStream& stream, const TaggedPropertyTag& field,
                                 NumericKind kind, const NumericValue& value,
                                 const StockMemberAccess& access) {
    const ValueResult<std::size_t> offset =
        locate_stock_member_offset(stream, field, replacement, access);
    if (!offset) {
        return std::unexpected(offset.error());
    }
    const NumericType* type = numeric_type(kind);
    if (type == nullptr) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::internal_error,
                                                  "Unknown scalar kind"));
    }
    std::span<std::uint8_t> target(replacement);
    if (*offset > target.size() || type->width > target.size() - *offset) {
        return std::unexpected(stock_struct_error(access.section, ErrorCategory::malformed_property,
                                                  access.exceeds_message));
    }
    return encode_numeric_scalar(*type, package.byte_swapped, value,
                                 target.subspan(*offset, type->width));
}

ValueResult<std::uint64_t> read_stock_member_word(std::span<const std::uint8_t> wire, bool swapped,
                                                  std::uint32_t width) {
    BinaryReader reader(wire, swapped);
    LoadArchive archive(reader);
    std::uint64_t bits = 0U;
    Status read;
    if (width == GWord32Bytes) {
        std::uint32_t low = 0U;
        read = archive.u32(low);
        bits = static_cast<std::uint64_t>(low);
    } else {
        read = archive.u64(bits);
    }
    if (!read) {
        return std::unexpected(normalize_stock_framing_error(read.error()));
    }
    return bits;
}

Status write_stock_member_word(std::span<std::uint8_t> wire, bool swapped, std::uint32_t width,
                               std::uint64_t bits) {
    if (wire.size() != width) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Stock struct word width mismatch", "stock-struct"));
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer);
    if (width == GWord32Bytes) {
        const Status written = archive.u32(static_cast<std::uint32_t>(bits));
        if (!written) {
            return written;
        }
    } else {
        const Status written = archive.u64(bits);
        if (!written) {
            return written;
        }
    }
    std::copy(writer.bytes().begin(), writer.bytes().end(), wire.begin());
    return {};
}

Status apply_stock_replacement(Package& package, std::uint32_t export_index,
                               const std::vector<std::uint8_t>& replacement,
                               std::span<const std::uint8_t> original) {
    if (std::equal(replacement.begin(), replacement.end(), original.begin())) {
        return {};
    }
    const ExportEntry& entry = package.exports[export_index];
    return package.set_export_payload(export_index, replacement,
                                      entry.script_serialization_start_offset,
                                      entry.script_serialization_end_offset);
}

} // namespace libuasset::property_detail
