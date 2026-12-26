#include "schema/enum_schema.h"

#include <limits>
#include <string>

#include "api/common/c_api_hook_error.h"

namespace libuasset {
namespace {

constexpr char GFlagSeparator = '|';
constexpr uint32_t GDefaultStorageWidth = 8U;
constexpr uint32_t GBitsPerByte = 8U;
constexpr uint32_t GMaxStorageWidth = 8U;
constexpr uint64_t GMaxUnsigned64 = UINT64_MAX;

/** Validates a caller schema message as an invalid-argument error. */
Status schema_invalid(const char* message, const char* section) {
    return std::unexpected(
        make_error(ErrorCategory::invalid_argument, message, section == nullptr ? "" : section));
}

/** Returns the low-bit mask for one unsigned storage width. */
uint64_t storage_width_mask(uint32_t width) noexcept {
    if (width >= GMaxStorageWidth) {
        return GMaxUnsigned64;
    }
    return (uint64_t{1U} << (width * GBitsPerByte)) - 1U;
}

} // namespace

constexpr std::uint32_t GMaxEnumSchemaMembers = 65536U;

bool bounded_enum_length(const char* text, std::size_t limit, std::size_t& out) noexcept {
    if (text == nullptr)
        return false;
    for (std::size_t index = 0U; index <= limit; ++index) {
        if (text[index] == '\0') {
            out = index;
            return true;
        }
    }
    return false;
}

Status build_enum_schema_index(const uasset_enum_schema* schema, const ParseLimits& limits,
                               EnumSchemaIndex& index, const char* section) {
    if (schema == nullptr)
        return schema_invalid("Enum schema is required", section);
    if (schema->struct_size != 0U && schema->struct_size < sizeof(uasset_enum_schema))
        return schema_invalid("uasset_enum_schema.struct_size is too small", section);
    if (schema->reserved[0] != 0U || schema->reserved[1] != 0U || schema->reserved[2] != 0U ||
        schema->reserved2[0] != 0U || schema->reserved2[1] != 0U)
        return schema_invalid("uasset_enum_schema reserved bytes must be zero", section);
    if (schema->is_flags > 1U)
        return schema_invalid("uasset_enum_schema.is_flags must be 0 or 1", section);
    if (schema->underlying_unsigned > 1U)
        return schema_invalid("uasset_enum_schema.underlying_unsigned must be 0 or 1", section);
    const uint32_t storage_width =
        schema->underlying_width == 0U ? GDefaultStorageWidth : schema->underlying_width;
    if (storage_width != 1U && storage_width != 2U && storage_width != 4U &&
        storage_width != GMaxStorageWidth)
        return schema_invalid("uasset_enum_schema.underlying_width must be 0, 1, 2, 4 or 8", section);
    if (schema->members == nullptr || schema->member_count == 0U)
        return schema_invalid("Enum schema requires at least one member", section);
    if (schema->member_count > effective_max_entries(limits, GMaxEnumSchemaMembers))
        return schema_invalid("Enum schema member count exceeds configured bounds", section);
    index = EnumSchemaIndex{};
    index.is_flags = schema->is_flags != 0U;
    index.storage_width = storage_width;
    index.storage_unsigned = schema->underlying_unsigned != 0U;
    index.members.reserve(schema->member_count);
    for (uint32_t member_index = 0U; member_index < schema->member_count; ++member_index) {
        const uasset_enum_member& member = schema->members[member_index];
        std::size_t length = 0U;
        if (!bounded_enum_length(member.name, limits.max_name_characters, length))
            return schema_invalid("Enum schema member name exceeds supported length", section);
        if (length == 0U)
            return schema_invalid("Enum schema member name is required", section);
        const std::string_view name(member.name, length);
        if (index.members.find(name) != index.members.end())
            return schema_invalid("Enum schema contains duplicate member names", section);
        index.members.emplace(name, member.value);
        if (member.value < 0)
            index.has_negative_member = true;
        index.allowed_mask |= static_cast<uint64_t>(member.value);
        if (member_index == 0U || member.value > index.maximum_value)
            index.maximum_value = member.value;
        if (member_index == 0U || member.value < index.minimum_value)
            index.minimum_value = member.value;
    }
    return {};
}

void resolve_enum_text(std::string_view text, bool is_none, const EnumSchemaIndex& index,
                       uasset_enum_resolved_value& out) noexcept {
    out = uasset_enum_resolved_value{};
    out.struct_size = static_cast<uint32_t>(sizeof(out));
    if (is_none) {
        if (index.is_flags) {
            out.resolution = UASSET_ENUM_RESOLUTION_NONE;
            out.value = 0;
        } else {
            out.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
            out.value = index.maximum_value;
        }
        return;
    }
    if (index.is_flags) {
        const std::unordered_map<std::string_view, int64_t>::const_iterator exact =
            index.members.find(text);
        if (exact != index.members.end()) {
            out.resolution = UASSET_ENUM_RESOLUTION_MEMBER;
            out.value = exact->second;
            return;
        }
        std::uint64_t combined = 0U;
        std::size_t start = 0U;
        std::size_t parts = 0U;
        while (true) {
            const std::size_t separator = text.find(GFlagSeparator, start);
            const std::string_view part = separator == std::string_view::npos
                                              ? text.substr(start)
                                              : text.substr(start, separator - start);
            if (part.empty()) {
                out.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
                out.value = 0;
                return;
            }
            const std::unordered_map<std::string_view, int64_t>::const_iterator member =
                index.members.find(part);
            if (member == index.members.end()) {
                out.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
                out.value = 0;
                return;
            }
            combined |= static_cast<std::uint64_t>(member->second);
            ++parts;
            if (separator == std::string_view::npos)
                break;
            start = separator + 1U;
        }
        out.resolution = parts > 1U ? UASSET_ENUM_RESOLUTION_BITFIELD : UASSET_ENUM_RESOLUTION_MEMBER;
        out.value = static_cast<int64_t>(combined);
        return;
    }
    const std::unordered_map<std::string_view, int64_t>::const_iterator member =
        index.members.find(text);
    if (member != index.members.end()) {
        out.resolution = UASSET_ENUM_RESOLUTION_MEMBER;
        out.value = member->second;
    } else {
        out.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
        out.value = index.maximum_value;
    }
}

bool enum_value_fits_storage(int64_t value, uint32_t width, bool is_unsigned) noexcept {
    if (is_unsigned) {
        if (value < 0) {
            return false;
        }
        if (width >= GMaxStorageWidth) {
            return true;
        }
        return static_cast<uint64_t>(value) <= storage_width_mask(width);
    }
    switch (width) {
    case 1U:
        return value >= std::numeric_limits<int8_t>::min() &&
               value <= std::numeric_limits<int8_t>::max();
    case 2U:
        return value >= std::numeric_limits<int16_t>::min() &&
               value <= std::numeric_limits<int16_t>::max();
    case 4U:
        return value >= std::numeric_limits<int32_t>::min() &&
               value <= std::numeric_limits<int32_t>::max();
    default:
        return true;
    }
}

bool enum_bits_fit_storage(uint64_t bits, uint32_t width, bool is_unsigned) noexcept {
    if (width >= GMaxStorageWidth) {
        /* Public resolved/mask fields are int64_t, so bit 63 is unsupported. */
        return bits <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    }
    const uint64_t mask = storage_width_mask(width);
    if ((bits & ~mask) != 0U) {
        return false;
    }
    if (!is_unsigned) {
        const uint64_t signed_max = mask >> 1U;
        return bits <= signed_max;
    }
    return true;
}

Status validate_conversion_schema(const EnumSchemaIndex& index, const char* section) {
    for (const std::pair<const std::string_view, int64_t>& member : index.members) {
        if (!enum_value_fits_storage(member.second, index.storage_width, index.storage_unsigned)) {
            return schema_invalid("Enum schema member value does not fit destination storage width",
                                  section);
        }
    }
    if (index.is_flags) {
        if (index.has_negative_member) {
            return schema_invalid("Flag enum member values must be non-negative", section);
        }
        if (!enum_bits_fit_storage(index.allowed_mask, index.storage_width,
                                   index.storage_unsigned)) {
            return schema_invalid(
                "Flag enum bitfield does not fit destination storage width or signed 64-bit "
                "public value range",
                section);
        }
    }
    return {};
}

uasset_enum_numeric_conversion_result convert_numeric_value(const EnumSchemaIndex& index,
                                                        uint64_t raw_bits, int64_t stored_value,
                                                        bool stored_unsigned,
                                                        bool stored_negative) noexcept {
    uasset_enum_numeric_conversion_result result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.destination_width = index.storage_width;
    if (!index.is_flags) {
        const bool representable =
            !stored_unsigned ||
            raw_bits <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
        const int64_t candidate =
            stored_unsigned && representable ? static_cast<int64_t>(raw_bits) : stored_value;
        if (representable && candidate >= index.minimum_value && candidate <= index.maximum_value) {
            result.resolution = UASSET_ENUM_RESOLUTION_MEMBER;
            result.warning = UASSET_ENUM_CONVERSION_WARNING_NONE;
            result.value = candidate;
        } else {
            result.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
            result.warning = UASSET_ENUM_CONVERSION_WARNING_INVALID_NON_FLAG_MAXIMUM;
            result.value = index.maximum_value;
        }
        return result;
    }
    const bool representable =
        raw_bits <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    const bool within_mask = (raw_bits & ~index.allowed_mask) == 0U;
    const bool valid = !stored_negative && representable && within_mask &&
                       enum_bits_fit_storage(raw_bits, index.storage_width, index.storage_unsigned);
    if (!valid) {
        result.resolution = UASSET_ENUM_RESOLUTION_FALLBACK;
        result.warning = UASSET_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO;
        result.value = 0;
        return result;
    }
    result.warning = UASSET_ENUM_CONVERSION_WARNING_NONE;
    result.value = static_cast<int64_t>(raw_bits);
    if (raw_bits == 0U) {
        result.resolution = UASSET_ENUM_RESOLUTION_NONE;
        return result;
    }
    bool exact_member = false;
    for (const std::pair<const std::string_view, int64_t>& member : index.members) {
        if (member.second >= 0 && static_cast<uint64_t>(member.second) == raw_bits) {
            exact_member = true;
            break;
        }
    }
    result.resolution = exact_member ? UASSET_ENUM_RESOLUTION_MEMBER : UASSET_ENUM_RESOLUTION_BITFIELD;
    return result;
}

ValueResult<std::optional<EnumSchemaIndex>>
resolve_enum_schema(const EnumSchemaResolver& resolver, std::string_view enum_path,
                    std::uint64_t offset, const ParseLimits& limits, const char* section) {
    if (!resolver.present()) {
        return std::optional<EnumSchemaIndex>{};
    }
    const std::string path_text(enum_path);
    const uasset_enum_schema* schema = nullptr;
    uasset_error public_error{};
    const uasset_status status =
        resolver.callback(resolver.user_data, path_text.c_str(), &schema, &public_error);
    if (status != UASSET_OK) {
        return std::unexpected(c_api_detail::hook_error_from_status(
            status, public_error, section == nullptr ? "" : section, offset));
    }
    if (schema == nullptr) {
        return std::optional<EnumSchemaIndex>{};
    }
    EnumSchemaIndex index;
    const Status validated = build_enum_schema_index(schema, limits, index, section);
    if (!validated) {
        return std::unexpected(validated.error());
    }
    return std::optional<EnumSchemaIndex>(std::move(index));
}

} // namespace libuasset
