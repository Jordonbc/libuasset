// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "schema/schema_node_view.h"

namespace libuasset::property_delta_detail {

/** Private field identity bits. */
inline constexpr std::uint32_t GDeltaFieldHasName = 1U << 0;
inline constexpr std::uint32_t GDeltaFieldHasRootType = 1U << 1;
inline constexpr std::uint32_t GDeltaFieldHasPropertyGuid = 1U << 2;
inline constexpr std::uint32_t GDeltaFieldHasArrayIndex = 1U << 3;
inline constexpr std::uint32_t GDeltaFieldHasDefaultValue = 1U << 4;
inline constexpr std::uint32_t GDeltaFieldHasSchemaNode = 1U << 5;
inline constexpr std::uint32_t GDeltaFieldAllFlags =
    GDeltaFieldHasName | GDeltaFieldHasRootType | GDeltaFieldHasPropertyGuid |
    GDeltaFieldHasArrayIndex | GDeltaFieldHasDefaultValue | GDeltaFieldHasSchemaNode;

/** Private save-context filtering bits. */
inline constexpr std::uint32_t GDeltaSaveContextFilter = 1U << 0;
inline constexpr std::uint32_t GDeltaSaveContextDuplicateArchive = 1U << 1;
inline constexpr std::uint32_t GDeltaSaveContextDuplicateForPie = 1U << 2;
inline constexpr std::uint32_t GDeltaSaveContextEditorOnlyFiltering = 1U << 3;
inline constexpr std::uint32_t GDeltaSaveContextSerializingDefaults = 1U << 4;
inline constexpr std::uint32_t GDeltaSaveContextAllFlags =
    GDeltaSaveContextFilter | GDeltaSaveContextDuplicateArchive | GDeltaSaveContextDuplicateForPie |
    GDeltaSaveContextEditorOnlyFiltering | GDeltaSaveContextSerializingDefaults;

/** Private property classification bits. */
inline constexpr std::uint32_t GDeltaSavePropertyTransient = 1U << 0;
inline constexpr std::uint32_t GDeltaSavePropertyDuplicateTransient = 1U << 1;
inline constexpr std::uint32_t GDeltaSavePropertyNonPieDuplicateTransient = 1U << 2;
inline constexpr std::uint32_t GDeltaSavePropertyDeprecated = 1U << 3;
inline constexpr std::uint32_t GDeltaSavePropertyNonTransactional = 1U << 4;
inline constexpr std::uint32_t GDeltaSavePropertyDevelopmentAsset = 1U << 5;
inline constexpr std::uint32_t GDeltaSavePropertySkipSerialization = 1U << 6;
inline constexpr std::uint32_t GDeltaSavePropertyEditorOnly = 1U << 7;
inline constexpr std::uint32_t GDeltaSavePropertyAllFlags =
    GDeltaSavePropertyTransient | GDeltaSavePropertyDuplicateTransient |
    GDeltaSavePropertyNonPieDuplicateTransient | GDeltaSavePropertyDeprecated |
    GDeltaSavePropertyNonTransactional | GDeltaSavePropertyDevelopmentAsset |
    GDeltaSavePropertySkipSerialization | GDeltaSavePropertyEditorOnly;

/** Private result field state bits. */
inline constexpr std::uint32_t GDeltaResultPresent = 1U << 0;
inline constexpr std::uint32_t GDeltaResultDefaultReconstructed = 1U << 1;
inline constexpr std::uint32_t GDeltaResultGuidRedirected = 1U << 2;
inline constexpr std::uint32_t GDeltaResultDuplicateTags = 1U << 3;
inline constexpr std::uint32_t GDeltaResultAmbiguous = 1U << 4;
inline constexpr std::uint32_t GDeltaResultSkippedSerialize = 1U << 5;
inline constexpr std::uint32_t GDeltaResultUnresolved = 1U << 6;
inline constexpr std::uint32_t GDeltaResultFiltered = 1U << 7;
inline constexpr std::uint32_t GDeltaResultFilteredTagPresent = 1U << 16;
inline constexpr std::uint32_t GDeltaResultClassifiedTransient = 1U << 8;
inline constexpr std::uint32_t GDeltaResultClassifiedDuplicateTransient = 1U << 9;
inline constexpr std::uint32_t GDeltaResultClassifiedNonPieDuplicateTransient = 1U << 10;
inline constexpr std::uint32_t GDeltaResultClassifiedDeprecated = 1U << 11;
inline constexpr std::uint32_t GDeltaResultClassifiedNonTransactional = 1U << 12;
inline constexpr std::uint32_t GDeltaResultClassifiedDevelopmentAsset = 1U << 13;
inline constexpr std::uint32_t GDeltaResultClassifiedSkipSerialization = 1U << 14;
inline constexpr std::uint32_t GDeltaResultClassifiedEditorOnly = 1U << 15;

/** Logical field identity and exact default bytes for private resolution. */
struct PropertyDeltaField {
    std::uint32_t flags = 0U;
    NameRef name{};
    NameRef root_type{};
    std::int32_t array_index = 0;
    std::uint32_t schema_node_index = 0U;
    std::array<std::uint8_t, 16> property_guid{};
    std::span<const std::uint8_t> default_value;
    std::uint32_t save_property_flags = 0U;
};

/** Caller-supplied raw PropertyFlags classification masks. */
struct PropertyDeltaFlagPolicy {
    std::uint64_t transient_mask = 0U;
    std::uint64_t duplicate_transient_mask = 0U;
    std::uint64_t non_pie_duplicate_transient_mask = 0U;
    std::uint64_t deprecated_mask = 0U;
    std::uint64_t non_transactional_mask = 0U;
    std::uint64_t development_asset_mask = 0U;
    std::uint64_t skip_serialization_mask = 0U;
    std::uint64_t editor_only_mask = 0U;
};

/** C-neutral property delta context. */
struct PropertyDeltaContext {
    std::span<const PropertyDeltaField> fields;
    std::uint32_t save_context_flags = 0U;
    const PropertyDeltaFlagPolicy* flag_policy = nullptr;
};

/** Optional internal controls for generalized property delta resolution. */
struct PropertyDeltaInternalOptions {
    /** Optional per-node schema package pointers aligned with schema.nodes. */
    const std::vector<const Package*>* schema_node_packages = nullptr;
    /** Treat a SkippedSerialize tag without default bytes as unresolved instead of failing. */
    bool allow_skipped_without_default = false;
    /** Optional per-field matched present tag value bytes for default-source derivation. */
    std::vector<std::optional<std::vector<std::uint8_t>>>* matched_tag_bytes = nullptr;
};

/** Summary counters for a private delta resolution result. */
struct PropertyDeltaSummary {
    std::uint32_t field_count = 0U;
    std::uint32_t present_count = 0U;
    std::uint32_t reconstructed_default_count = 0U;
    std::uint32_t guid_redirected_count = 0U;
    std::uint32_t duplicate_tag_count = 0U;
    std::uint32_t ambiguous_count = 0U;
    std::uint32_t skipped_tag_count = 0U;
    std::uint32_t unresolved_count = 0U;
    std::uint32_t unmatched_tag_count = 0U;
    std::uint32_t export_index = 0U;
    bool has_script_block = false;
};

/** Save-context classification and filtering counters. */
struct PropertyDeltaFilterSummary {
    std::uint32_t save_context_flags = 0U;
    std::uint32_t classified_count = 0U;
    std::uint32_t filtered_count = 0U;
    std::uint32_t filtered_tag_present_count = 0U;
    std::uint32_t transient_count = 0U;
    std::uint32_t duplicate_transient_count = 0U;
    std::uint32_t non_pie_duplicate_transient_count = 0U;
    std::uint32_t deprecated_count = 0U;
    std::uint32_t non_transactional_count = 0U;
    std::uint32_t development_asset_count = 0U;
    std::uint32_t skip_serialization_count = 0U;
    std::uint32_t editor_only_count = 0U;
};

/** Per-field private delta result descriptor. */
struct PropertyDeltaFieldResult {
    std::uint32_t flags = 0U;
    std::uint32_t field_index = 0U;
    std::uint32_t tag_ordinal = 0U;
    std::uint32_t schema_node_index = 0U;
    std::int32_t array_index = 0;
    std::uint32_t matched_tag_count = 0U;
    NameRef name{};
    NameRef root_type{};
    std::array<std::uint8_t, 16> property_guid{};
    bool has_property_guid = false;
    bool has_value = false;
    bool has_schema_identity = false;
    NameRef tag_name{};
    NameRef tag_root_type{};
    std::int32_t tag_array_index = 0;
    std::array<std::uint8_t, 16> tag_property_guid{};
    bool has_tag_identity = false;
    bool tag_has_array_index = false;
    bool tag_has_property_guid = false;
};

/** Owned C-neutral property delta result. */
struct PropertyDeltaResult {
    PropertyDeltaSummary summary;
    PropertyDeltaFilterSummary filter_summary;
    std::vector<PropertyDeltaFieldResult> fields;
    std::vector<std::optional<DecodedPropertyValue>> values;
};

/** Copies an internal GUID into little-endian A/B/C/D byte order. */
void copy_guid(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept;

/** Resolves a name reference to UTF-8 text, returning empty on failure. */
std::string resolve_text(const Package& package, const NameRef& reference);

/** Returns the root property type name of a parsed tag. */
NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept;

/** Returns direct child schema field node indices of one schema node. */
std::vector<std::uint32_t> schema_field_children(const schema_detail::SchemaNodeView& schema,
                                                 std::uint32_t node_index);

/** Matches one modern tag type-tree node against a schema node tree. */
bool match_schema_type_node(const Package& package, const schema_detail::SchemaNodeView& schema,
                            const std::vector<const Package*>* schema_node_packages,
                            std::uint32_t node_index, const TypeNameNode& tag_node,
                            std::size_t depth);

/** Matches a parsed tag type tree against a schema field node. */
bool match_schema_tree(const Package& package, const schema_detail::SchemaNodeView& schema,
                       const std::vector<const Package*>* schema_node_packages,
                       std::uint32_t node_index, const TaggedPropertyTag& tag);

/** Builds the synthetic modern type tree for a schema node default decode. */
TypeNameNode schema_type_node(const Package& package, const schema_detail::SchemaNodeView& schema,
                              const std::vector<const Package*>* schema_node_packages,
                              std::uint32_t node_index, std::size_t depth);

/** Decodes exact caller-supplied default bytes into a semantic value snapshot. */
ValueResult<DecodedPropertyValue>
decode_default_value(const Package& package, std::span<const std::uint8_t> default_value_bytes,
                     const schema_detail::SchemaNodeView* schema,
                     const std::vector<const Package*>* schema_node_packages,
                     std::uint32_t schema_node_index, bool has_schema_node, const NameRef& name,
                     const NameRef& root_type);

/** Resolves one logical property set into a C-neutral result. */
ValueResult<PropertyDeltaResult> resolve_property_delta(
    const Package& source, std::uint32_t export_index, const schema_detail::SchemaNodeView& schema,
    const PropertyDeltaContext& context, const PropertyDeltaInternalOptions& options);

} // namespace libuasset::property_delta_detail
