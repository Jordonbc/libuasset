// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "property/container_value_encode.h"
#include "property/properties.h"
#include "property/property_mutation.h"

namespace libuasset::property_mutation_detail {

/** Maximum semantic path depth accepted before recursion. */
inline constexpr std::size_t GMaxMutationPathDepth = GDefaultMaxValueDepth;
/** Package index 0 represents a null object reference. */
inline constexpr std::int32_t GNullObjectIndex = 0;

Error mutation_error(ErrorCategory category, const char* message);

std::int32_t effective_array_index(const TaggedPropertyTag& tag) noexcept;

ValueResult<NameRef> existing_name(const Package& package, std::string_view text);

/** Resolves a canonical object path; the package path itself is not an object reference. */
ValueResult<std::int32_t> reference_index_for(const Package& package, bool is_null,
                                              const std::string& path);

ValueResult<NumericValue> numeric_from_mutation(const PropertyMutationValue& value,
                                                const NumericType& type);

/** True when a reference kind cannot be retargeted without a caller GUID proof. */
Status reject_unproved_reference_retarget(std::int32_t index);

/** Explicit caller context passed through the mutation call graph. */
struct MutationContext {
    EnumSchemaResolver enum_resolver;
    const std::vector<immutable_struct::FieldSchema>* immutable_fields = nullptr;
    std::string_view immutable_struct_name;

    explicit MutationContext(const PropertyMutation& mutation) noexcept
        : enum_resolver(mutation.enum_resolver), immutable_fields(mutation.immutable_fields.get()),
          immutable_struct_name(mutation.immutable_struct_name) {}
};

/** Renders a complete qualified type-name path including outer parameters. */
std::string render_type_node_path(const Package& package, const TypeNameNode& node);

/** Resolves the actual enum type path for a tagged property, or empty when unavailable. */
std::string enum_type_path_for(const Package& package, const TaggedPropertyTag& tag);

/** Digest identifying caller enum resolver and immutable schema context. */
std::uint64_t mutation_context_digest(const PropertyMutation& mutation);

Status require_enum_membership(const Package& package, const MutationContext& context,
                               std::string_view enum_type, std::string_view entry_name);

struct SemanticLeaf {
    std::vector<std::uint8_t> bytes;
    std::optional<bool> bool_value;
};

/** Optional stored FieldPath owner context for segment-only edits. */
struct FieldPathOwnerContext {
    /** True when the original value had a validated stored owner. */
    bool has_stored_owner = false;
    /** Stored owner package index. */
    std::int32_t stored_owner = 0;
    /** Stored owner validated against package tables. */
    bool stored_owner_valid = false;
};

Status encode_semantic_leaf(const Package& package, const MutationContext& context,
                            std::string_view root_type, bool byte_enum_backed,
                            std::string_view enum_type_path, const PropertyMutationValue& value,
                            const FieldPathOwnerContext& field_path_owner, SemanticLeaf& out);

/** Validates enum membership for semantic leaves without a concrete stored tag. */
Status validate_descriptor_enum_value(const Package& package, const MutationContext& context,
                                      std::string_view root_type, std::string_view enum_type_path,
                                      const PropertyMutationValue& value);

bool tag_byte_enum(const Package& package, const TaggedPropertyTag& tag) noexcept;

/** Validates a decoded proposed value recursively against mutation safety policy. */
Status validate_proposed_value_policy(const Package& package, const MutationContext& context,
                                      const TaggedPropertyTag& tag,
                                      std::span<const std::uint8_t> bytes);

Status validate_mutable_tag(const TaggedPropertyTag& tag, bool allow_native_struct_navigation);

Status build_container_semantic(const Package& package, const MutationContext& context,
                                const container_detail::TypeSpec& spec,
                                const PropertyMutationValue& value, container_detail::Value& out);

ValueResult<std::vector<std::uint8_t>>
edit_container_path(const Package& package, const MutationContext& context,
                    const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
                    const PropertyPath& path, std::size_t pos, const PropertyMutation& mutation);

ValueResult<std::vector<std::uint8_t>> edit_optional_root(const Package& package,
                                                          const MutationContext& context,
                                                          const TaggedPropertyTag& tag,
                                                          std::span<const std::uint8_t> value_bytes,
                                                          const PropertyMutation& mutation);

ValueResult<std::vector<std::uint8_t>> edit_stream_impl(const Package& package,
                                                        const MutationContext& context,
                                                        std::span<const std::uint8_t> bytes,
                                                        const PropertyPath& path, std::size_t pos,
                                                        const PropertyMutation& mutation);

ValueResult<std::vector<std::uint8_t>>
edit_immutable_schema_body(const Package& package,
                           const std::vector<immutable_struct::FieldSchema>& fields,
                           std::span<const std::uint8_t> body, const PropertyPath& path,
                           std::size_t pos, const PropertyMutation& mutation);

ValueResult<std::vector<std::uint8_t>>
edit_struct_body(const Package& package, const MutationContext& context,
                 const TaggedPropertyTag& tag, std::span<const std::uint8_t> body,
                 const PropertyPath& path, std::size_t pos, const PropertyMutation& mutation);

} // namespace libuasset::property_mutation_detail
