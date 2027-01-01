// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/numeric_types.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "property/container_value_encode.h"

namespace libuasset::container_detail {

/** Count framing width shared by every container header. */
inline constexpr std::size_t GContainerCountWidth = sizeof(std::int32_t);
/** Replacement sentinel stored in override-array and map removal counts. */
inline constexpr std::int32_t GContainerReplaceSentinel = -1;
/** Maximum numeric leaf wire width. */
inline constexpr std::size_t GContainerNumericMaxWidth = sizeof(std::uint64_t);
/** Combined flag marking an override-map removal key. */
inline constexpr std::uint32_t GOverrideMapRemovalFlags =
    GValueFlagMapRemoval | GValueFlagOverrideRemoved;
/** Ordered delta section flags for override arrays. */
inline constexpr std::array<std::uint32_t, 4> GOverrideArrayDeltaSections = {
    GValueFlagOverrideRemoved, GValueFlagOverrideModified, GValueFlagOverrideShadowed,
    GValueFlagOverrideAdded};
/** Ordered delta section flags for override maps (removals are handled separately). */
inline constexpr std::array<std::uint32_t, 3> GOverrideMapDeltaSections = {
    GValueFlagOverrideModified, GValueFlagOverrideShadowed, GValueFlagOverrideAdded};

/** Returns true for Array/Set/Map/Optional container kinds. */
bool is_container_value_kind(ContainerValueKind kind) noexcept;
/** Returns true for Array/Optional kinds that may carry a single inner type. */
bool is_unary_container_kind(ContainerValueKind kind) noexcept;
/** Returns true when a legacy inner tag gate applies to Array/Optional. */
bool has_legacy_inner_tag(const TypeSpec& type) noexcept;
/** Returns true when override record mode is enabled for Array/Map. */
bool is_override_record(const TypeSpec& type) noexcept;
/** Returns true when a Byte kind carries an enum-backed name. */
bool is_byte_enum(const TypeSpec& type) noexcept;

/**
 * Evaluates the override-record version gates shared by decode and encode.
 *
 * @param ue5 Package UE5 version.
 * @param type Schema node carrying override flags.
 * @param include_shadowed Receives whether shadowed sections apply.
 * @return True when override records are supported for the version.
 */
bool override_record_supported(std::int32_t ue5, const TypeSpec& type,
                               bool& include_shadowed) noexcept;
/** Evaluates whether shadowed override entries are available for the version. */
bool override_shadowed_available(std::int32_t ue5, const TypeSpec& type) noexcept;

/** Returns true when package versions require legacy array-of-struct inner tags. */
bool legacy_array_struct_requires_inner_tag(std::int32_t ue4, std::int32_t ue5,
                                            const TypeSpec& type) noexcept;
/** Returns true when the legacy inner tag gates reject the package version. */
bool legacy_inner_tag_version_mismatch(std::int32_t ue4, std::int32_t ue5) noexcept;

/**
 * Reads the FLegacyFOptionPropertyCustomVersion value; absent resolves to 0.
 *
 * @param package Package supplying custom versions.
 * @return Version in 0..3, or -1 when no package is available.
 */
std::int32_t legacy_option_property_version(const Package& package) noexcept;

/**
 * Applies the version-dependent pre-non-nullable Object/Class heuristic.
 *
 * Only the ClassProperty/ObjectProperty special case is representable from a
 * bare typed-container schema; callers without raw PropertyFlags treat the
 * CPF_NonNullable flag as clear for other property types.
 *
 * @param version FLegacyFOptionPropertyCustomVersion value.
 * @param inner Inner property type spec.
 * @return True when the pre-v2 direct object-reference branch applies.
 */
bool legacy_option_property_non_nullable(std::int32_t version, const TypeSpec& inner) noexcept;

/**
 * Formats the documented text-structured-archive OptionProperty slot payload.
 *
 * Text-format packages are rejected by this binary-format project; this helper
 * provides the documented JSON array slot form for callers that already hold
 * structured values: "[true,<inner>]" or "[false]".
 *
 * @param present True when the optional value is set.
 * @param inner_json Serialized inner value JSON text (ignored when unset).
 * @return JSON array slot text.
 */
std::string format_legacy_option_text_slot(bool present, std::string_view inner_json);

/** Returns true when the decoded count is the replacement sentinel. */
inline bool is_replace_sentinel(std::int32_t count) noexcept {
    return count == GContainerReplaceSentinel;
}
/**
 * Validates a non-sentinel collection count against element and node budgets.
 *
 * @param count Decoded nonnegative count.
 * @param limits Effective container limits.
 * @param nodes_used Nodes already consumed in this operation.
 * @return True when the count fits both budgets.
 */
bool container_count_fits(std::int32_t count, const Limits& limits,
                          std::size_t nodes_used) noexcept;
/** Returns true when an encoded element count fits the element and int32 budgets. */
bool encode_count_fits(std::size_t count, const Limits& limits) noexcept;
/** Returns true when the aggregate node budget allows one more node. */
inline bool container_node_available(std::size_t nodes_used, const Limits& limits) noexcept {
    return nodes_used < limits.max_nodes;
}
/** Returns true when the aggregate FString budget allows another string header. */
inline bool container_string_count_available(std::size_t strings_used,
                                             const Limits& limits) noexcept {
    return strings_used < limits.max_strings;
}
/** Returns true when the aggregate string wire budget allows byte_count more bytes. */
inline bool container_string_wire_available(std::uint64_t bytes_used, std::uint64_t byte_count,
                                            const Limits& limits) noexcept {
    return bytes_used <= limits.max_string_wire &&
           byte_count <= limits.max_string_wire - bytes_used;
}

/** Encodes one numeric leaf into exactly numeric.width wire bytes. */
Status encode_container_numeric(const NumericType& numeric, bool swapped, const NumericValue& value,
                                std::array<std::uint8_t, GContainerNumericMaxWidth>& out);
/** Decodes one numeric leaf from exactly numeric.width wire bytes. */
ValueResult<NumericValue> decode_container_numeric(const NumericType& numeric, bool swapped,
                                                   std::span<const std::uint8_t> wire);
/** Validates a nested BoolProperty leaf byte is 0 or 1. */
inline bool is_valid_nested_bool_byte(std::uint8_t value) noexcept {
    return value <= 1U;
}

/** Outcome of reading one bare FName container leaf, preserving failure offset. */
struct ContainerNameLeafRead {
    /** Decoded name reference when valid. */
    NameRef name{};
    /** Failure message when not valid, or null on success. */
    const char* message = nullptr;
    /** Cursor offset after the failed or successful read. */
    std::uint64_t offset = 0U;
    /** True when the read succeeded. */
    bool valid() const noexcept {
        return message == nullptr;
    }
};

/**
 * Validates one bare FName leaf against package context and name table.
 *
 * @param context Package and byte-order context.
 * @param ref Name reference to validate.
 * @return Empty Status or invalid_argument Error.
 */
Status validate_container_name_leaf(const Context& context, NameRef ref);
/**
 * Writes one bare FName leaf after validating package context and index.
 *
 * @param archive Target save archive.
 * @param context Package and byte-order context.
 * @param ref Name reference to validate and write.
 * @return Empty Status or invalid_argument Error.
 */
Status write_container_name_leaf(SaveArchive& archive, const Context& context, NameRef ref);
/**
 * Reads and validates one bare FName container leaf.
 *
 * @param archive Source load archive.
 * @param context Package and byte-order context.
 * @return Name, failure message and cursor offset after the read attempt.
 */
ContainerNameLeafRead read_container_name_leaf(LoadArchive& archive, const Context& context);

/** Builds the shared context carrying package versions, limits and byte-order diagnostics. */
SerializationContext make_archive_context(const Context& context);

} // namespace libuasset::container_detail
