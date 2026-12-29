// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package_sections.h"

namespace libuasset::package_sections_archive {

/** Serialized size of a 32-bit field. */
inline constexpr std::uint64_t GInt32Size = 4U;
/** Serialized size of a NameRef (name index and number). */
inline constexpr std::uint64_t GNameRefSize = 8U;

/**
 * Creates a serialization context carrying only parsing limits.
 *
 * @param limits Parsing limits used by archive helpers.
 * @return Context with no file versions and the supplied limits.
 */
inline SerializationContext make_limits_context(const ParseLimits& limits) {
    SerializationContext context;
    context.set_limits(limits);
    return context;
}

/**
 * Transfers a collection count field through one load/save definition.
 *
 * On load the count is read from the archive and validated with the bounded
 * collection rules. On save the caller's source size is checked against the
 * int32 range using the legacy writer error before the count is written.
 *
 * @tparam Archive Shared serialization archive type.
 * @param archive Shared archive.
 * @param count Receives the decoded count on load or the narrowed count on save.
 * @param min_element_bytes Minimum serialized bytes per element on load.
 * @param max_entries Maximum allowed count on load.
 * @param section Section name used in load diagnostics.
 * @param save_count Source element count on save.
 * @param save_too_large_message Writer error message for counts beyond int32.
 * @param wording Load diagnostic wording selector.
 * @return Empty Status or the first count error.
 */
template <SerializationArchive Archive>
Status serialize_collection_count(Archive& archive, std::int32_t& count,
                                  std::uint64_t min_element_bytes, std::size_t max_entries,
                                  std::string_view section, std::size_t save_count,
                                  std::string_view save_too_large_message,
                                  BoundedCountWording wording = BoundedCountWording::collection) {
    (void)min_element_bytes;
    (void)max_entries;
    (void)section;
    (void)save_count;
    (void)save_too_large_message;
    (void)wording;
    if constexpr (Archive::is_loading) {
        return archive.bounded_count(count, min_element_bytes, max_entries, section, wording);
    } else {
        if (save_count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, std::string(save_too_large_message)));
        }
        count = static_cast<std::int32_t>(save_count);
        return archive.i32(count);
    }
}

/**
 * Transfers one NameRef and validates it against the name table on load.
 *
 * On save the reference is written unchanged without name-table validation;
 * callers validate authored packages separately.
 *
 * @tparam Archive Shared serialization archive type.
 * @tparam Reference Mutable or const NameRef reference type.
 * @param archive Shared archive.
 * @param reference Name reference to transfer.
 * @param names Name table used to validate the reference on load.
 * @param limits Parsing limits passed to name validation.
 * @return Empty Status or the first serialization/validation error.
 */
template <SerializationArchive Archive, typename Reference>
Status archive_name_ref_validated(Archive& archive, Reference& reference, const NameTable& names,
                                  const ParseLimits& limits)
    requires std::same_as<std::remove_cvref_t<Reference>, NameRef>
{
    const Status status = archive.name_ref(reference);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        return names.validate_reference(reference, limits);
    }
    return {};
}

} // namespace libuasset::package_sections_archive
