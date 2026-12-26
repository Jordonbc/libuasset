#include "blueprint/blueprint_value_node.h"

#include <limits>
#include <string_view>
#include <utility>

#include "api/common/c_api_hook_error.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "property/property_values_detail.h"
#include <libuasset/advanced/property/fstring.h>

namespace libuasset::blueprint_value {
namespace {

constexpr const char* GValueSection = "blueprint-value";
constexpr std::int8_t kHistoryNone = -1;
constexpr std::int8_t kHistoryBase = 0;

/** Builds a malformed property error for a node extraction failure. */
Error malformed(const char* message) {
    return make_error(ErrorCategory::malformed_property, message, GValueSection);
}

/** Returns true when a public status describes genuinely malformed wire bytes. */
bool is_malformed_string_status(uasset_status status) {
    const ErrorCategory category =
        c_api_detail::hook_error_category_bits(c_api_detail::enum_storage_bits(status));
    return category == ErrorCategory::malformed_property ||
           category == ErrorCategory::malformed_structure;
}

/** Converts one failed public FString operation into an internal Blueprint value error. */
Error fstring_operation_error(uasset_status status, const uasset_error& public_error,
                              const char* fallback_message) {
    if (status == UASSET_OK) {
        return make_error(ErrorCategory::internal_error, fallback_message, GValueSection);
    }
    Error converted = c_api_detail::hook_error_from_status(status, public_error, GValueSection, 0U);
    if (converted.message == "External callback failed") {
        converted.message = fallback_message;
    }
    return converted;
}

/** Converts a stored FString node wire value into UTF-8 text. */
ValueResult<std::string> fstring_node_text(const DecodedPropertyValue& document,
                                           const DecodedValueNode& node) {
    if (node.value_offset > document.value_bytes.size() ||
        node.value_size > document.value_bytes.size() - node.value_offset) {
        return std::unexpected(malformed("FString node wire range exceeds the value snapshot"));
    }
    const std::uint8_t* data =
        document.value_bytes.data() + static_cast<std::size_t>(node.value_offset);
    uasset_fstring_value* decoded = nullptr;
    uasset_error decode_error{};
    const uasset_status status =
        uasset_fstring_decode(document.byte_swapped ? 1U : 0U, data,
                          static_cast<std::size_t>(node.value_size), &decoded, &decode_error);
    if (status != UASSET_OK || decoded == nullptr) {
        if (decoded != nullptr) {
            uasset_fstring_release(decoded);
        }
        if (status != UASSET_OK && is_malformed_string_status(status)) {
            return std::unexpected(malformed("Decoded FString node bytes are malformed"));
        }
        return std::unexpected(fstring_operation_error(
            status, decode_error, "Decoded FString node bytes are unavailable"));
    }
    uasset_fstring_view view{};
    uasset_error view_error{};
    const uasset_status view_status = uasset_fstring_get_view(decoded, &view, &view_error);
    if (view_status != UASSET_OK) {
        uasset_fstring_release(decoded);
        if (is_malformed_string_status(view_status)) {
            return std::unexpected(malformed("Decoded FString view is unavailable"));
        }
        return std::unexpected(fstring_operation_error(view_status, view_error,
                                                       "Decoded FString view is unavailable"));
    }
    std::string text;
    if (view.form == UASSET_FSTRING_ANSI) {
        if (view.ansi != nullptr && view.units != 0U) {
            text.assign(reinterpret_cast<const char*>(view.ansi), view.units);
        }
    } else if (view.form == UASSET_FSTRING_UTF16) {
        if (view.utf16 != nullptr && view.units != 0U) {
            text = utf16_to_utf8(
                std::u16string_view(reinterpret_cast<const char16_t*>(view.utf16), view.units));
        }
    }
    uasset_fstring_release(decoded);
    return text;
}

/** Decodes an FText document from raw record bytes. */
ValueResult<DecodedPropertyValue>
decode_ftext_impl(const Package& package, std::span<const std::uint8_t> bytes, bool swapped) {
    value_detail::DecodeState state(package, package.limits);
    state.byte_swapped = swapped;
    state.doc.byte_swapped = swapped;
    state.doc.value_bytes.assign(bytes.begin(), bytes.end());
    PropertyTypeSpec type;
    type.name = "TextProperty";
    BinaryReader reader(bytes, swapped);
    const ValueResult<std::uint32_t> root = value_detail::decode_text_value(
        state, reader, 0U, type, UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT, 0U);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(malformed("FText record did not consume its exact byte span"));
    }
    return std::move(state.doc);
}

} // namespace

std::string text_from_span(const DecodedPropertyValue& document, const ValueTextSpan& span) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return std::string();
    }
    return std::string(document.text_pool.data() + span.offset, span.length);
}

const DecodedValueNode* node_at(const DecodedPropertyValue& document, std::uint32_t index) {
    if (index >= document.nodes.size()) {
        return nullptr;
    }
    return &document.nodes[index];
}

std::vector<std::uint32_t> child_nodes(const DecodedPropertyValue& document,
                                       std::uint32_t parent_index) {
    std::vector<std::uint32_t> children;
    const DecodedValueNode* parent = node_at(document, parent_index);
    if (parent == nullptr) {
        return children;
    }
    std::uint32_t child = parent->first_child;
    std::size_t guard = 0U;
    while (child != UINT32_MAX && child < document.nodes.size() && guard <= document.nodes.size()) {
        children.push_back(child);
        child = document.nodes[child].next_sibling;
        ++guard;
    }
    return children;
}

std::optional<std::uint32_t> find_child_named(const DecodedPropertyValue& document,
                                              std::uint32_t parent_index, std::string_view name) {
    for (const std::uint32_t child : child_nodes(document, parent_index)) {
        const DecodedValueNode& node = document.nodes[child];
        if (text_from_span(document, node.property_name_text) == name) {
            return child;
        }
    }
    return std::nullopt;
}

ValueResult<std::string> node_to_string(const DecodedPropertyValue& document,
                                        std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr) {
        return std::unexpected(malformed("String node index is out of range"));
    }
    if (node->kind == UASSET_VALUE_FSTRING) {
        return fstring_node_text(document, *node);
    }
    if (node->kind == UASSET_VALUE_UTF8_STRING || node->kind == UASSET_VALUE_ANSI_STRING) {
        if (node->payload_offset > document.value_bytes.size() ||
            node->payload_size > document.value_bytes.size() - node->payload_offset) {
            return std::unexpected(malformed("Compact string node range exceeds the snapshot"));
        }
        const char* start = reinterpret_cast<const char*>(
            document.value_bytes.data() + static_cast<std::size_t>(node->payload_offset));
        return std::string(start, static_cast<std::size_t>(node->payload_size));
    }
    if (node->kind == UASSET_VALUE_NAME || node->kind == UASSET_VALUE_ENUM) {
        return text_from_span(document, node->name_text);
    }
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "Value node is not a string or name", GValueSection));
}

ValueResult<NameRef> node_to_name(const DecodedPropertyValue& document, std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr || !node->has_name_ref ||
        (node->kind != UASSET_VALUE_NAME && node->kind != UASSET_VALUE_ENUM)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not a stored FName reference",
                                          GValueSection));
    }
    return node->name_ref;
}

ValueResult<bool> node_to_bool(const DecodedPropertyValue& document, std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr || node->kind != UASSET_VALUE_BOOL) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not a boolean", GValueSection));
    }
    return node->boolean != 0U;
}

ValueResult<std::int64_t> node_to_i64(const DecodedPropertyValue& document,
                                      std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr) {
        return std::unexpected(malformed("Integer node index is out of range"));
    }
    if (node->kind == UASSET_VALUE_UINT8) {
        return static_cast<std::int64_t>(node->byte_value);
    }
    switch (node->numeric.kind) {
    case UASSET_NUMERIC_INT8:
        return node->numeric.value.i8;
    case UASSET_NUMERIC_INT16:
        return node->numeric.value.i16;
    case UASSET_NUMERIC_INT32:
        return node->numeric.value.i32;
    case UASSET_NUMERIC_INT64:
        return node->numeric.value.i64;
    case UASSET_NUMERIC_UINT16:
        return node->numeric.value.u16;
    case UASSET_NUMERIC_UINT32:
        return node->numeric.value.u32;
    case UASSET_NUMERIC_UINT64:
        if (node->numeric.value.u64 >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::unexpected(malformed("Unsigned integer node does not fit int64"));
        }
        return static_cast<std::int64_t>(node->numeric.value.u64);
    default:
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not an integer", GValueSection));
    }
}

ValueResult<std::uint64_t> node_to_u64(const DecodedPropertyValue& document,
                                       std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr) {
        return std::unexpected(malformed("Unsigned node index is out of range"));
    }
    if (node->kind == UASSET_VALUE_UINT8) {
        return static_cast<std::uint64_t>(node->byte_value);
    }
    switch (node->numeric.kind) {
    case UASSET_NUMERIC_UINT16:
    case UASSET_NUMERIC_UINT32:
    case UASSET_NUMERIC_UINT64:
    case UASSET_NUMERIC_INT8:
    case UASSET_NUMERIC_INT16:
    case UASSET_NUMERIC_INT32:
    case UASSET_NUMERIC_INT64:
        break;
    default:
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not an integer", GValueSection));
    }
    if (node->numeric.kind == UASSET_NUMERIC_UINT16) {
        return node->numeric.value.u16;
    }
    if (node->numeric.kind == UASSET_NUMERIC_UINT32) {
        return node->numeric.value.u32;
    }
    if (node->numeric.kind == UASSET_NUMERIC_UINT64) {
        return node->numeric.value.u64;
    }
    std::int64_t signed_value = 0;
    if (node->numeric.kind == UASSET_NUMERIC_INT8) {
        signed_value = node->numeric.value.i8;
    } else if (node->numeric.kind == UASSET_NUMERIC_INT16) {
        signed_value = node->numeric.value.i16;
    } else if (node->numeric.kind == UASSET_NUMERIC_INT32) {
        signed_value = node->numeric.value.i32;
    } else {
        signed_value = node->numeric.value.i64;
    }
    if (signed_value < 0) {
        return std::unexpected(malformed("Signed integer node is negative"));
    }
    return static_cast<std::uint64_t>(signed_value);
}

ValueResult<std::uint8_t> node_to_u8(const DecodedPropertyValue& document,
                                     std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr) {
        return std::unexpected(malformed("Byte node index is out of range"));
    }
    if (node->kind == UASSET_VALUE_UINT8) {
        return node->byte_value;
    }
    const ValueResult<std::uint64_t> value = node_to_u64(document, node_index);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (*value > 0xFFULL) {
        return std::unexpected(malformed("Byte node value exceeds one byte"));
    }
    return static_cast<std::uint8_t>(*value);
}

ValueResult<std::int32_t> node_to_package_index(const DecodedPropertyValue& document,
                                                std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr || !node->has_package_index) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not a package reference", GValueSection));
    }
    return node->package_index;
}

ValueResult<Guid> node_to_guid(const DecodedPropertyValue& document, std::uint32_t node_index) {
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr || node->kind != UASSET_VALUE_STRUCT) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not a native GUID struct", GValueSection));
    }
    if (node->value_size != 16U || node->value_offset > document.value_bytes.size() ||
        node->value_size > document.value_bytes.size() - node->value_offset) {
        return std::unexpected(malformed("GUID struct value is not sixteen wire bytes"));
    }
    const std::uint8_t* data =
        document.value_bytes.data() + static_cast<std::size_t>(node->value_offset);
    BinaryReader reader(std::span<const std::uint8_t>(data, 16U), document.byte_swapped);
    Guid guid;
    const Status read = reader.read_guid(guid);
    if (!read) {
        return std::unexpected(malformed("GUID struct value is truncated"));
    }
    return guid;
}

ValueResult<std::string> materialize_text_node(const DecodedPropertyValue& document,
                                               std::uint32_t text_node_index) {
    const DecodedValueNode* root = node_at(document, text_node_index);
    if (root == nullptr || root->kind != UASSET_VALUE_TEXT) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Value node is not an FText", GValueSection));
    }
    if (root->text_history == kHistoryNone) {
        const std::optional<std::uint32_t> marker =
            find_child_named(document, text_node_index, "HasCultureInvariantString");
        if (marker.has_value()) {
            const ValueResult<bool> present = node_to_bool(document, *marker);
            if (present && *present) {
                const std::optional<std::uint32_t> invariant =
                    find_child_named(document, text_node_index, "CultureInvariantString");
                if (!invariant.has_value()) {
                    return std::unexpected(malformed("Culture invariant text string is missing"));
                }
                return node_to_string(document, *invariant);
            }
        }
        return std::string();
    }
    if (root->text_history == kHistoryBase) {
        const std::optional<std::uint32_t> source =
            find_child_named(document, text_node_index, "SourceString");
        if (!source.has_value()) {
            return std::unexpected(malformed("Base FText SourceString is missing"));
        }
        return node_to_string(document, *source);
    }
    return std::unexpected(make_error(
        ErrorCategory::unsupported_operation,
        "FText history requires formatting or table data outside the record bytes", GValueSection));
}

ValueResult<DecodedPropertyValue>
decode_ftext_document(const Package& package, std::span<const std::uint8_t> bytes, bool swapped) {
    return decode_ftext_impl(package, bytes, swapped);
}

ValueResult<std::string>
materialize_ftext_bytes(const Package& package, std::span<const std::uint8_t> bytes, bool swapped) {
    ValueResult<DecodedPropertyValue> decoded = decode_ftext_impl(package, bytes, swapped);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return materialize_text_node(*decoded, 0U);
}

} // namespace libuasset::blueprint_value
