// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "property/property_mutation.h"
#include "property/tagged_stream_writer.h"
#include "schema/enum_schema.h"
#include "schema/immutable_struct_schema.h"
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/** Bounds for type-name descriptor node arrays shared by property adapters. */
inline constexpr std::size_t GPropertyDescriptorMaxNodes = 1U << 16;
/** Bounds for recursive type-name descriptor depth shared by property adapters. */
inline constexpr std::size_t GPropertyDescriptorMaxDepth = 64U;
/** Reserved/unknown modern property tag flag bits refused by property adapters. */
inline constexpr std::uint8_t GPropertyTagUnknownFlags = 0xC0U;
/** Number of 32-bit words in a native-order GUID. */
inline constexpr std::size_t GPropertyGuidWordCount = 4U;
/** Maximum accepted immutable struct field name length in bytes. */
inline constexpr std::size_t GPropertyFieldNameMaxBytes = 256U;

/**
 * Builds a checked invalid-argument Error naming a public record field.
 *
 * @param record_name Public record name.
 * @param suffix Diagnostic suffix such as " is too small".
 * @return Error classified as invalid_argument.
 */
inline Error property_record_error(const char* record_name, const char* suffix) {
    return make_error(ErrorCategory::invalid_argument, std::string(record_name) + suffix,
                      "property-adapter");
}

/**
 * Reads one compatible versioned ABI record from a contiguous record array.
 *
 * A zero struct_size defaults to sizeof(Record); a nonzero value must be at
 * least sizeof(Record). Every element in an array must declare the same
 * normalized stride.
 *
 * @tparam Record Versioned public record type with a leading uint32 struct_size.
 * @param base First record of the array.
 * @param index Zero-based record index.
 * @param stride Normalized record stride; set from record zero.
 * @param record_name Public record name used in diagnostics.
 * @param out Receives the copied record on success.
 * @return Empty Status or an invalid_argument Error.
 */
template <typename Record>
Status read_public_record(const std::byte* base, std::size_t index, std::size_t& stride,
                          const char* record_name, Record& out) {
    if (index != 0U &&
        stride > (std::numeric_limits<std::size_t>::max)() / static_cast<std::size_t>(index)) {
        return std::unexpected(property_record_error(record_name, ".struct_size is inconsistent"));
    }
    const std::byte* element = base + (index == 0U ? 0U : stride * static_cast<std::size_t>(index));
    std::uint32_t raw_size = 0U;
    std::memcpy(&raw_size, element, sizeof(raw_size));
    if (raw_size != 0U && raw_size < sizeof(Record)) {
        return std::unexpected(property_record_error(record_name, ".struct_size is too small"));
    }
    const std::size_t normalized = raw_size == 0U ? sizeof(Record) : raw_size;
    if (index == 0U) {
        stride = normalized;
    } else if (normalized != stride) {
        return std::unexpected(property_record_error(record_name, ".struct_size is inconsistent"));
    }
    std::memcpy(&out, element, sizeof(Record));
    return {};
}

/** Converts native A, B, C, D word bytes to a Guid. */
Guid to_guid(const std::uint8_t bytes[16]) noexcept;

/** True when a public name reference is the canonical zero (None) reference. */
bool name_ref_zero(const uasset_name_ref& ref) noexcept;

/** Copies a public name reference into the private name model. */
NameRef to_name_ref(const uasset_name_ref& ref) noexcept;

/**
 * Builds a recursive type-name tree from a preorder node array.
 *
 * @param nodes Preorder public type-name nodes.
 * @param count Number of nodes in the array.
 * @param section Logical API section recorded on failures.
 * @param out Receives the parsed type-name tree on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status build_type_tree(const uasset_property_type_node* nodes, std::size_t count,
                       const char* section, TypeNameNode& out);

/**
 * Converts a public property tag descriptor into the private descriptor.
 *
 * @param input Public tag descriptor.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private descriptor on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status convert_tag_descriptor(const uasset_property_tag_desc* input, const char* section,
                              PropertyTagDescriptor& out);

/**
 * Recursively adapts public immutable struct field descriptors with checked
 * expansion under the supplied package limits.
 *
 * @param fields Public field descriptor array.
 * @param field_count Number of entries in fields.
 * @param depth Current recursion depth.
 * @param list_values Receives the expanded leaf value count of this list.
 * @param limits Package parse limits bounding depth, fields and nodes.
 * @param section Logical API section recorded on failures.
 * @param out Receives the adapted schema on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status parse_public_field_list(const uasset_struct_field_desc* fields, std::uint32_t field_count,
                               std::size_t depth, std::uint64_t& list_values,
                               const ParseLimits& limits, const char* section,
                               std::vector<immutable_struct::FieldSchema>& out);

/**
 * Copies a required NUL-terminated text pointer into a string.
 *
 * @param text Caller-supplied NUL-terminated text; NULL is rejected.
 * @param message Diagnostic used when text is NULL.
 * @param section Logical API section recorded on failures.
 * @param out Receives a copy of text on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status copy_required_text(const char* text, const char* message, const char* section,
                          std::string& out);

/**
 * Translates one public advanced mutation value record recursively.
 *
 * @param source Public mutation value record.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private semantic value on success.
 * @param depth Current recursion depth.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_mutation_value(const uasset_property_mutation_value* source,
                                       const char* section, PropertyMutationValue& out,
                                       std::size_t depth);

/**
 * Translates one public simple edit value record recursively.
 *
 * @param source Public edit value record.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private semantic value on success.
 * @param depth Current recursion depth.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_edit_value(const uasset_edit_value* source, const char* section,
                                   PropertyMutationValue& out, std::size_t depth);

/**
 * Translates the public path segment array into the private semantic path.
 *
 * @param source Public path segment array.
 * @param count Number of segments; at least one and within the depth limit.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private semantic path on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_path(const uasset_property_path_segment* source, std::size_t count,
                             const char* section, PropertyPath& out);

/**
 * Translates a public mutation operation enum value.
 *
 * @param operation UASSET_PROPERTY_MUTATION_* value.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private operation on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_operation(std::uint32_t operation, const char* section,
                                  PropertyEditOperation& out);

/**
 * Resolves one public enum schema callback into a private definition.
 *
 * @param user_data Adapter-owned PublicEnumSchemaResolver pointer.
 * @param enum_path Resolved enum type path text.
 * @param offset Stream offset recorded on callback failures.
 * @param section Logical API section recorded on failures.
 * @param limits Package parse limits applied to the returned schema.
 * @return Private definition, empty optional for no schema, or Error.
 */
ValueResult<std::optional<EnumSchemaDefinition>>
public_enum_schema_lookup(void* user_data, std::string_view enum_path, std::uint64_t offset,
                          const char* section, const ParseLimits& limits);

/** Adapter-owned state for one simple edit-session enum membership callback. */
struct SimpleEnumResolverState {
    /** Caller enum membership callback. */
    uasset_edit_enum_resolver callback = nullptr;
    /** Opaque pointer passed through to callback. */
    void* user_data = nullptr;
    /** Candidate entry names validated through callback. */
    std::vector<std::string> entries;
};

/**
 * Attaches a simple edit-session enum membership resolver to a mutation.
 *
 * @param state Adapter-owned state kept alive for the mutation call.
 * @param callback Caller enum membership callback; must be non-NULL.
 * @param user_data Opaque pointer passed through to callback.
 * @param entries Candidate entry names validated through callback.
 * @param out Receives the private resolver on success.
 */
void attach_simple_enum_resolver(SimpleEnumResolverState& state, uasset_edit_enum_resolver callback,
                                 void* user_data, std::vector<std::string> entries,
                                 EnumSchemaResolver& out);

/**
 * Adapts public context callbacks and immutable schema into a mutation.
 *
 * @param package Package supplying parse limits.
 * @param source Optional public mutation context; NULL selects defaults.
 * @param section Logical API section recorded on failures.
 * @param enum_state Receives adapter-owned callback state on success.
 * @param out Receives the translated context fields on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_mutation_context(const Package& package,
                                         const uasset_property_mutation_context* source,
                                         const char* section, PublicEnumSchemaResolver& enum_state,
                                         PropertyMutation& out);

/**
 * Translates a public advanced mutation request into a private mutation.
 *
 * @param request Public mutation request.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private mutation on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_public_mutation_request(const uasset_property_mutation& request,
                                         const char* section, PropertyMutation& out);

/**
 * Translates a public simple edit property request into a private mutation.
 *
 * Uses the same variable-stride path/value/presence semantics and shared depth
 * limit as the advanced property-mutation adapter.
 *
 * @param request Public simple edit property request.
 * @param section Logical API section recorded on failures.
 * @param out Receives the private mutation on success.
 * @return Empty Status or an invalid_argument Error.
 */
Status translate_simple_property_request(const uasset_edit_property_request& request,
                                         const char* section, PropertyMutation& out);

} // namespace libuasset::c_api_detail
