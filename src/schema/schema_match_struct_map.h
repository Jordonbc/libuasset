// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "format/binary_types.h"
#include "package/package.h"
#include "property/properties.h"
#include "schema/schema_list.h"

namespace libuasset::schema_match_detail {

/** C-neutral private struct mapping entry backing the public C ABI. */
struct StructMapEntry {
    /** Size of this entry in bytes. */
    std::uint32_t struct_size = 0U;
    /** Mapping entry kind. */
    std::uint32_t kind = 0U;
    /** Stored path or modern GUID child FName text. */
    const char* stored_text = nullptr;
    /** Expected schema struct object path or final short name. */
    const char* expected_path = nullptr;
    /** Legacy StructGuid bytes in A, B, C, D word order. */
    std::uint8_t stored_legacy_guid[16] = {};
    /** Reserved padding, zero. */
    std::uint8_t reserved[4] = {};
    /** Expected modern custom-struct GUID child FName text. */
    const char* expected_modern_guid = nullptr;
    /** Expected legacy custom-struct Guid bytes in A, B, C, D word order. */
    std::uint8_t expected_legacy_guid[16] = {};
};

/** Private struct mapping kind and match flag numeric values. */
inline constexpr std::uint32_t GSchemaStructMapPath = 1U;
inline constexpr std::uint32_t GSchemaStructMapModernGuid = 2U;
inline constexpr std::uint32_t GSchemaStructMapLegacyGuid = 3U;
inline constexpr std::uint32_t GSchemaStructMapExpectedGuid = 4U;
inline constexpr std::uint32_t GSchemaMatchStructPath = 1U << 4;
inline constexpr std::uint32_t GSchemaMatchStructGuid = 1U << 5;
inline constexpr std::uint32_t GSchemaMatchStructExpectedGuid = 1U << 6;

/** Folds ASCII letters to lowercase for case-insensitive identity keys. */
std::string fold_ascii(std::string_view text);

/** Compares two ASCII strings case-insensitively without locale rules. */
bool ascii_case_equal(std::string_view left, std::string_view right) noexcept;

/** Resolves a package FName reference to UTF-8 text, or empty on failure. */
std::string resolve_name_text(const Package& package, const NameRef& reference);

/** Copies a GUID into the little-endian A, B, C, D word layout used by reports. */
void copy_guid(const Guid& guid, std::uint8_t (&out)[16]) noexcept;

/** Original stored struct identity extracted from one StructProperty tag. */
struct StoredStructIdentity {
    /** True when the tag carries a resolved struct path identity. */
    bool present = false;
    /** Stored struct name reference (modern path leaf or legacy StructName). */
    NameRef name{};
    /** Stored struct short name text. */
    std::string leaf;
    /** Rendered modern type path or legacy StructName text. */
    std::string rendered;
    /** Folded leaf text used for mapping index lookups. */
    std::string folded_leaf;
    /** Folded rendered path text used for mapping index lookups. */
    std::string folded_rendered;
    /** True when a modern GUID child is present with nonempty text. */
    bool has_modern_guid = false;
    /** Modern GUID child FName reference. */
    NameRef modern_guid_name{};
    /** Resolved modern GUID child FName text. */
    std::string modern_guid;
    /** Folded modern GUID child text used for mapping index lookups. */
    std::string folded_modern_guid;
    /** True when a legacy StructGuid field is present. */
    bool has_legacy_guid = false;
    /** Legacy StructGuid bytes in A, B, C, D word order. */
    std::uint8_t legacy_guid[16] = {};
};

/** Expected struct identity resolved from a schema StructProperty reference. */
struct ExpectedStructIdentity {
    /** True when the schema reference resolved to a usable object path. */
    bool present = false;
    /** Resolved canonical schema struct object path. */
    std::string path;
    /** Final object path component (short struct name). */
    std::string leaf;
    /** Folded canonical object path for mapping comparisons. */
    std::string folded_path;
    /** Folded short struct name for mapping comparisons. */
    std::string folded_leaf;
};

/** Extracts original stored struct identity from a StructProperty tag. */
StoredStructIdentity extract_stored_struct_identity(const Package& package,
                                                    const TaggedPropertyTag& tag);

/** Extracts original stored struct identity from one modern StructProperty type node. */
StoredStructIdentity extract_struct_identity_from_node(const Package& package,
                                                       const TypeNameNode& struct_node);

/** Resolves expected struct identity from one schema StructProperty node. */
ExpectedStructIdentity expected_struct_identity(const Package& package,
                                                std::span<const SchemaNodeRecord> nodes,
                                                std::uint32_t node_index);

/**
 * Hash-indexed explicit renamed-struct mappings.
 *
 * Construction validates duplicate selectors, lookup is constant-time per
 * stored identity, and consistency checks inspect only the selectors present
 * on one tag rather than scanning the whole mapping list.
 */
class StructMapIndex {
  public:
    /**
     * Adds one validated mapping entry.
     *
     * @return False when an existing selector names a different expected path.
     */
    bool add(std::uint32_t kind, std::string_view stored_text, std::string_view expected_path,
             const std::uint8_t* legacy_guid);

    /**
     * Adds an expected schema custom-GUID identity for implicit GUID equality.
     *
     * @param expected_path Expected schema struct path or short name.
     * @param modern_guid Expected modern GUID FName text, or empty when absent.
     * @param legacy_guid Expected legacy 16-byte GUID, or null when absent.
     * @return False when duplicate selectors name conflicting expected paths.
     */
    bool add_expected_guid(std::string_view expected_path, std::string_view modern_guid,
                           const std::uint8_t* legacy_guid);

    /** Returns false when matching selectors name conflicting expected targets. */
    bool targets_consistent(const StoredStructIdentity& stored) const;

    /** Returns mapping flags whose selectors match stored and expected identities. */
    std::uint32_t mapping_flags(const StoredStructIdentity& stored,
                                const ExpectedStructIdentity& expected) const;

  private:
    std::unordered_map<std::string, std::string> path_targets_;
    std::unordered_map<std::string, std::string> modern_guid_targets_;
    std::unordered_map<std::string, std::string> legacy_guid_targets_;
    std::unordered_map<std::string, std::string> expected_modern_guid_targets_;
    std::unordered_map<std::string, std::string> expected_legacy_guid_targets_;
};

/**
 * Validates mapping entry count and pointer against package limits.
 *
 * Allows ABI boundaries to reject invalid counts before allocating or
 * traversing entries and without duplicating limit diagnostics.
 */
Status validate_struct_map_count(const void* entries, std::uint32_t count,
                                 const ParseLimits& limits);

/**
 * Validates one mapping entry ABI header.
 *
 * Rejects a mismatched struct_size and nonzero reserved padding so callers at
 * the public boundary can fail before converting entries and private callers
 * never skip reserved validation.
 */
Status validate_struct_map_entry_header(std::uint32_t struct_size, std::uint32_t expected_size,
                                        std::span<const std::uint8_t> reserved);

/**
 * Validates public mapping/expected-GUID entries and builds the lookup index.
 *
 * Every entry must use the current StructMapEntry size so
 * array element indexing always matches the declared C structure stride.
 */
Status build_struct_map_index(const StructMapEntry* entries, std::uint32_t count,
                              const ParseLimits& limits, StructMapIndex& out);

} // namespace libuasset::schema_match_detail
