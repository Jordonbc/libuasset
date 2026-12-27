// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"

namespace libuasset {

/** None entry name sentinel used for enum resolution. */
inline constexpr std::string_view GEnumNoneEntryName = "None";
/** Maximum member entries accepted from one caller enum schema. */
inline constexpr std::uint32_t GMaxEnumSchemaMembers = 65536U;

/** Resolution outcome for a stored enum entry name. */
enum class EnumResolution : std::uint32_t {
    /** Exact member name matched. */
    member = 1U,
    /** Flag-enum combined member names joined by '|' matched. */
    bitfield = 2U,
    /** Stored None sentinel mapped to zero for a flag enum. */
    none = 3U,
    /** Unknown/invalid name mapped to the library-policy fallback value. */
    fallback = 4U,
};

/** Warning status for numeric-tag-to-enum conversion. */
enum class EnumConversionWarning : std::uint32_t {
    /** Stored numeric value was valid and converted without fallback. */
    none = 0U,
    /** Invalid non-flag value fell back to the enum maximum. */
    invalid_non_flag_maximum = 1U,
    /** Invalid flag value fell back to zero. */
    invalid_flag_zero = 2U,
};

/** One C-neutral caller enum schema member entry. */
struct EnumSchemaMember {
    /** NUL-terminated UTF-8 entry name owned by the caller for the current call. */
    const char* name = nullptr;
    /** Signed numeric enumerator value. */
    std::int64_t value = 0;
};

/** C-neutral caller enum schema definition used by private enum resolution. */
struct EnumSchemaDefinition {
    /** Caller-owned member entries in declaration order. */
    std::vector<EnumSchemaMember> members;
    /** Destination underlying storage width in bytes: 1, 2, 4 or 8. */
    std::uint32_t storage_width = 8U;
    /** True for a flag/bitfield enum. */
    bool is_flags = false;
    /** True when the destination underlying numeric type is unsigned. */
    bool storage_unsigned = false;
};

/** Semantic result of resolving one stored enum entry name. */
struct EnumResolvedValue {
    /** Resolution outcome. */
    EnumResolution resolution = EnumResolution::fallback;
    /** Signed numeric value after member/bitfield resolution or fallback. */
    std::int64_t value = 0;
};

/** Semantic result of converting an older numeric tag to an enum value. */
struct EnumNumericConversionResult {
    /** Resolution outcome for the converted/fallback value. */
    EnumResolution resolution = EnumResolution::fallback;
    /** Invalid-value fallback warning status. */
    EnumConversionWarning warning = EnumConversionWarning::none;
    /** Destination underlying storage width in bytes. */
    std::uint32_t destination_width = 8U;
    /** Converted enum value or documented fallback value. */
    std::int64_t value = 0;
};

/** Validated lookup index reused for exact and bitfield member resolution. */
struct EnumSchemaIndex {
    std::unordered_map<std::string_view, int64_t> members;
    int64_t minimum_value = 0;
    int64_t maximum_value = 0;
    uint64_t allowed_mask = 0U;
    bool is_flags = false;
    bool has_negative_member = false;
    uint32_t storage_width = 8U;
    bool storage_unsigned = false;
};

/** Scanner for a bounded NUL-terminated enum member/entry string.
 *
 * @param text NUL-terminated candidate string.
 * @param limit Maximum accepted byte length.
 * @param out Receives the measured length on success.
 * @return True when a NUL terminator was found within limit + 1 bytes.
 */
bool bounded_enum_length(const char* text, std::size_t limit, std::size_t& out) noexcept;

/** Validates a C-neutral caller enum schema and builds its member lookup index.
 *
 * @param schema Caller-supplied schema definition; validated field by field.
 * @param limits Parse limits bounding member count and name length.
 * @param index Receives the validated lookup index on success.
 * @param section Section name used for validation errors.
 * @return Empty Status or invalid_argument.
 */
Status build_enum_schema_index(const EnumSchemaDefinition& schema, const ParseLimits& limits,
                               EnumSchemaIndex& index, const char* section = "stored-enum");

/** Resolves one stored entry name through the validated member index.
 *
 * Unknown-name fallback outcomes follow specification 12.1 sections 3.2 and
 * 4.2 as library policy; raw names are preserved by the caller.
 *
 * @param text Resolved entry name text.
 * @param is_none True when the stored FName is the None sentinel.
 * @param index Validated enum schema lookup index.
 * @param out Receives the resolution result; always overwritten.
 */
void resolve_enum_text(std::string_view text, bool is_none, const EnumSchemaIndex& index,
                       EnumResolvedValue& out) noexcept;

/** Returns true when a signed logical value fits a storage width/signedness. */
bool enum_value_fits_storage(int64_t value, uint32_t width, bool is_unsigned) noexcept;

/**
 * Returns true when nonnegative bitfield bits fit a storage width/signedness.
 * Width 8 is additionally bounded to INT64_MAX because resolved enum values
 * and flag masks are exposed through int64_t public fields.
 */
bool enum_bits_fit_storage(uint64_t bits, uint32_t width, bool is_unsigned) noexcept;

/** Validates schema member values against the schema destination storage. */
Status validate_conversion_schema(const EnumSchemaIndex& index,
                                  const char* section = "stored-enum");

/** Resolves one stored numeric value through validated enum schema rules. */
EnumNumericConversionResult convert_numeric_value(const EnumSchemaIndex& index, uint64_t raw_bits,
                                                  int64_t stored_value, bool stored_unsigned,
                                                  bool stored_negative) noexcept;

/** Callback resolving one C-neutral enum schema definition for an enum path. */
using EnumSchemaResolverCallback = ValueResult<std::optional<EnumSchemaDefinition>> (*)(
    void* user_data, std::string_view enum_path, std::uint64_t offset, const char* section,
    const ParseLimits& limits);

/** Caller-supplied enum schema lookup context used by the value decoder. */
struct EnumSchemaResolver {
    /** Opaque caller pointer passed unchanged to the callback. */
    void* user_data = nullptr;
    /** Optional resolver callback; null leaves enum values name-only. */
    EnumSchemaResolverCallback callback = nullptr;

    /** True when a resolver callback has been configured. */
    bool present() const noexcept {
        return callback != nullptr;
    }
};

/** Looks up and validates the schema for one resolved enum path.
 *
 * @param resolver Configured resolver; a missing callback is not an error.
 * @param enum_path Resolved UTF-8 enum path text.
 * @param offset Source offset associated with any failure.
 * @param limits Parse limits bounding member count and name length.
 * @param section Section name used for callback and schema errors.
 * @return Empty optional when no schema was supplied; a validated index or an
 * error otherwise.
 */
ValueResult<std::optional<EnumSchemaIndex>>
resolve_enum_schema(const EnumSchemaResolver& resolver, std::string_view enum_path,
                    std::uint64_t offset, const ParseLimits& limits, const char* section);

} // namespace libuasset
