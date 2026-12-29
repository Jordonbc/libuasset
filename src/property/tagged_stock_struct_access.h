// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/numeric_types.h"
#include "property/properties.h"
#include "property/typed_property_access.h"

namespace libuasset {

struct Package;

namespace property_detail {

/** Parsed tagged stream anchored at its absolute export payload offset. */
struct LocatedStockStream {
    std::span<const std::uint8_t> payload;
    TaggedPropertyStream stream;
    std::uint64_t offset = 0U;
    std::uint32_t export_index = 0U;
    const TaggedPropertyTag* tag = nullptr;
};

/** Section, messages and exact-size rule for locating one stock struct member. */
struct StockMemberAccess {
    const char* section = "";
    const char* missing_message = "";
    const char* overflow_message = "";
    const char* exceeds_message = "";
    std::uint64_t exact_size = 0U;
};

/** Creates an error in the caller-selected section. */
Error stock_struct_error(const char* section, ErrorCategory category, const char* message);

/** Normalizes malformed_structure framing errors to malformed_property. */
Error normalize_stock_framing_error(Error source);

/** True when a stock struct member tag carries a nonzero array index. */
bool stock_member_array_indexed(const TaggedPropertyTag& tag) noexcept;

/** True when a modern or legacy tag names one exact scalar property type. */
bool stock_scalar_property_named(const TaggedPropertyTag& tag, std::string_view type_name) noexcept;

/** Validates that a selected stock property tag has a nonnegative array index. */
Status validate_stock_array_index(const TaggedPropertyTag& tag, const char* section);

/** Parses a tagged stream and rejects unknown tag flags. */
ValueResult<LocatedStockStream> open_stock_stream(const Package& package, PropertyStreamRange range,
                                                  const char* section,
                                                  const char* unknown_flags_message);

/** Parses an outer stream and validates one common stock struct property tag. */
ValueResult<LocatedStockStream>
open_stock_struct_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                           const char* section, const char* ordinal_message,
                           const char* unsupported_message);

/** Opens one nested struct field value as its own located tagged stream. */
ValueResult<LocatedStockStream> open_nested_stock_stream(const Package& package,
                                                         const LocatedStockStream& parent,
                                                         const TaggedPropertyTag& field,
                                                         const char* section,
                                                         const char* unknown_flags_message);

/** Locates a validated member's exact value span inside the export payload. */
ValueResult<std::span<const std::uint8_t>>
locate_stock_member_span(const LocatedStockStream& parent, const TaggedPropertyTag& field,
                         const StockMemberAccess& access);

/** Locates a validated member's offset inside a same-size staged replacement. */
ValueResult<std::size_t> locate_stock_member_offset(const LocatedStockStream& parent,
                                                    const TaggedPropertyTag& field,
                                                    std::span<const std::uint8_t> replacement,
                                                    const StockMemberAccess& access);

/** Reads one exact-width numeric member using the shared scalar codec. */
ValueResult<NumericValue> read_stock_scalar_member(const Package& package,
                                                   const LocatedStockStream& stream,
                                                   const TaggedPropertyTag& field, NumericKind kind,
                                                   const StockMemberAccess& access);

/** Writes one exact-width numeric member into a staged replacement. */
Status write_stock_scalar_member(const Package& package, std::vector<std::uint8_t>& replacement,
                                 const LocatedStockStream& stream, const TaggedPropertyTag& field,
                                 NumericKind kind, const NumericValue& value,
                                 const StockMemberAccess& access);

/** Reads one exact four- or eight-byte member word using the shared archive. */
ValueResult<std::uint64_t> read_stock_member_word(std::span<const std::uint8_t> wire, bool swapped,
                                                  std::uint32_t width);

/** Writes one exact four- or eight-byte member word using the shared archive. */
Status write_stock_member_word(std::span<std::uint8_t> wire, bool swapped, std::uint32_t width,
                               std::uint64_t bits);

/** Applies a staged same-size replacement to the export payload. */
Status apply_stock_replacement(Package& package, std::uint32_t export_index,
                               const std::vector<std::uint8_t>& replacement,
                               std::span<const std::uint8_t> original);

} // namespace property_detail

} // namespace libuasset
