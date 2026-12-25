#include <libuasset/advanced/blueprint/blueprint.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "format/binary_types.h"
#include "property/ftext_decode_internal.h"
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/values.h>

namespace {

constexpr const char* GSection = "blueprint";
constexpr std::int8_t kHistoryNone = -1;
constexpr std::int8_t kHistoryBase = 0;
constexpr std::int8_t kHistoryNamedFormat = 1;
constexpr std::int8_t kHistoryOrderedFormat = 2;
constexpr std::int8_t kHistoryArgumentFormat = 3;
constexpr std::int8_t kHistoryTransform = 10;
constexpr std::uint8_t kTransformToUpper = 1U;
constexpr std::uint32_t kAsciiLimit = 0x80U;

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;

/** Converts raw public status storage bits into the internal error category. */
ErrorCategory map_status_bits(std::underlying_type_t<lu_status> status_bits) noexcept {
    using StatusBits = std::underlying_type_t<lu_status>;
    switch (status_bits) {
    case static_cast<StatusBits>(LU_ERROR_INVALID_ARGUMENT):
        return ErrorCategory::invalid_argument;
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_VERSION):
        return ErrorCategory::unsupported_version;
    case static_cast<StatusBits>(LU_ERROR_MALFORMED_STRUCTURE):
    case static_cast<StatusBits>(LU_ERROR_MALFORMED_PROPERTY):
        return ErrorCategory::malformed_property;
    case static_cast<StatusBits>(LU_ERROR_SCHEMA_UNRESOLVED):
        return ErrorCategory::schema_unresolved;
    case static_cast<StatusBits>(LU_ERROR_UNSUPPORTED_OPERATION):
        return ErrorCategory::unsupported_operation;
    case static_cast<StatusBits>(LU_ERROR_INTERNAL):
        return ErrorCategory::internal_error;
    default:
        return ErrorCategory::unsupported_operation;
    }
}

/** Converts a public status into the internal error category. */
ErrorCategory map_status(lu_status status) noexcept {
    return map_status_bits(libuasset::c_api_detail::enum_storage_bits(status));
}

/** Builds an internal error from a public lu_error record. */
Error public_error(lu_status status, const lu_error& error) {
    const char* message = error.message[0] != '\0' ? error.message : "FText decode failed";
    const std::underlying_type_t<lu_status> status_bits =
        libuasset::c_api_detail::enum_storage_bits(status);
    return libuasset::make_error(map_status(static_cast<lu_status>(status_bits)), message, GSection,
                                 error.offset);
}

/** Fetches one public value node record. */
ValueResult<lu_value_node_info> node_info(const lu_property_value* value, std::uint32_t index) {
    lu_value_node_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    lu_error error{};
    const lu_status status = lu_property_value_get_node(value, index, &info, &error);
    if (status != LU_OK) {
        return std::unexpected(public_error(status, error));
    }
    return info;
}

/** Finds a direct child node by decoded property name. */
ValueResult<std::optional<std::uint32_t>>
child_named(const lu_property_value* value, const lu_value_node_info& parent, const char* name) {
    std::uint32_t child = parent.first_child;
    const std::uint32_t sentinel = LU_VALUE_NO_INDEX;
    std::size_t guard = 0U;
    while (child != sentinel && guard <= parent.child_count + 1U) {
        const ValueResult<lu_value_node_info> info = node_info(value, child);
        if (!info) {
            return std::unexpected(info.error());
        }
        lu_string property_name{};
        lu_error error{};
        const lu_status named =
            lu_property_value_get_property_name(value, child, &property_name, &error);
        if (named != LU_OK) {
            return std::unexpected(public_error(named, error));
        }
        const bool matches = property_name.data != nullptr && property_name.length > 0U &&
                             std::string_view(property_name.data, property_name.length) == name;
        lu_string_release(&property_name);
        if (matches) {
            return std::optional<std::uint32_t>(child);
        }
        child = info->next_sibling;
        ++guard;
    }
    return std::optional<std::uint32_t>();
}

/** Extracts UTF-8 text from a public FString value node. */
ValueResult<std::string> node_fstring_text(const lu_property_value* value, std::uint32_t index) {
    lu_fstring_value* decoded = nullptr;
    lu_error error{};
    const lu_status status = lu_property_value_get_fstring(value, index, &decoded, &error);
    if (status != LU_OK) {
        return std::unexpected(public_error(status, error));
    }
    lu_fstring_view view{};
    if (lu_fstring_get_view(decoded, &view, &error) != LU_OK) {
        lu_fstring_release(decoded);
        return std::unexpected(public_error(LU_ERROR_INTERNAL, error));
    }
    std::string text;
    if (view.form == LU_FSTRING_ANSI) {
        if (view.ansi != nullptr && view.units != 0U) {
            text.assign(reinterpret_cast<const char*>(view.ansi), view.units);
        }
    } else if (view.form == LU_FSTRING_UTF16) {
        if (view.utf16 != nullptr && view.units != 0U) {
            text = libuasset::utf16_to_utf8(
                std::u16string_view(reinterpret_cast<const char16_t*>(view.utf16), view.units));
        }
    }
    lu_fstring_release(decoded);
    return text;
}

/** Applies the documented Transform history to ASCII text. */
ValueResult<std::string> transform_ascii(std::string text, bool to_upper) {
    for (char& byte : text) {
        const unsigned char value = static_cast<unsigned char>(byte);
        if (value >= kAsciiLimit) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::unsupported_operation,
                "FText Transform of non-ASCII source requires locale case mapping", GSection));
        }
        if (to_upper && value >= 'a' && value <= 'z') {
            byte = static_cast<char>(value - ('a' - 'A'));
        } else if (!to_upper && value >= 'A' && value <= 'Z') {
            byte = static_cast<char>(value + ('a' - 'A'));
        }
    }
    return text;
}

/** Materializes one decoded public FText node tree. */
ValueResult<std::string> materialize_node(const lu_property_value* value, std::uint32_t index) {
    const ValueResult<lu_value_node_info> root = node_info(value, index);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (root->kind != LU_VALUE_TEXT) {
        return std::unexpected(libuasset::make_error(ErrorCategory::unsupported_operation,
                                                     "Value node is not an FText", GSection));
    }
    if (root->text_history == kHistoryNone) {
        const ValueResult<std::optional<std::uint32_t>> marker =
            child_named(value, *root, "HasCultureInvariantString");
        if (!marker) {
            return std::unexpected(marker.error());
        }
        if (marker->has_value()) {
            const ValueResult<lu_value_node_info> marker_info = node_info(value, **marker);
            if (!marker_info) {
                return std::unexpected(marker_info.error());
            }
            if (marker_info->kind == LU_VALUE_BOOL && marker_info->boolean != 0U) {
                const ValueResult<std::optional<std::uint32_t>> invariant =
                    child_named(value, *root, "CultureInvariantString");
                if (!invariant) {
                    return std::unexpected(invariant.error());
                }
                if (!invariant->has_value()) {
                    return std::unexpected(libuasset::make_error(
                        ErrorCategory::malformed_property,
                        "Culture invariant FText string is missing", GSection));
                }
                return node_fstring_text(value, **invariant);
            }
        }
        return std::string();
    }
    if (root->text_history == kHistoryBase) {
        const ValueResult<std::optional<std::uint32_t>> source =
            child_named(value, *root, "SourceString");
        if (!source) {
            return std::unexpected(source.error());
        }
        if (!source->has_value()) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::malformed_property, "Base FText SourceString is missing", GSection));
        }
        return node_fstring_text(value, **source);
    }
    if (root->text_history == kHistoryTransform) {
        const ValueResult<std::optional<std::uint32_t>> source_text =
            child_named(value, *root, "SourceText");
        if (!source_text) {
            return std::unexpected(source_text.error());
        }
        if (!source_text->has_value()) {
            return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                         "Transform FText SourceText is missing",
                                                         GSection));
        }
        ValueResult<std::string> source = materialize_node(value, **source_text);
        if (!source) {
            return std::unexpected(source.error());
        }
        const ValueResult<std::optional<std::uint32_t>> transform_type =
            child_named(value, *root, "TransformType");
        if (!transform_type) {
            return std::unexpected(transform_type.error());
        }
        if (!transform_type->has_value()) {
            return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                         "Transform FText TransformType is missing",
                                                         GSection));
        }
        const ValueResult<lu_value_node_info> type_info = node_info(value, **transform_type);
        if (!type_info) {
            return std::unexpected(type_info.error());
        }
        if (type_info->kind != LU_VALUE_UINT8 || type_info->byte_value > kTransformToUpper) {
            return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                         "Transform FText TransformType is invalid",
                                                         GSection));
        }
        return transform_ascii(std::move(*source), type_info->byte_value == kTransformToUpper);
    }
    if (root->text_history == kHistoryNamedFormat || root->text_history == kHistoryOrderedFormat ||
        root->text_history == kHistoryArgumentFormat) {
        const ValueResult<std::optional<std::uint32_t>> format =
            child_named(value, *root, "FormatText");
        if (!format) {
            return std::unexpected(format.error());
        }
        if (!format->has_value()) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::malformed_property, "Format FText FormatText is missing", GSection));
        }
        const ValueResult<std::optional<std::uint32_t>> arguments =
            child_named(value, *root, "Arguments");
        if (!arguments) {
            return std::unexpected(arguments.error());
        }
        if (arguments->has_value()) {
            const ValueResult<lu_value_node_info> args_info = node_info(value, **arguments);
            if (!args_info) {
                return std::unexpected(args_info.error());
            }
            if (args_info->kind == LU_VALUE_ARRAY &&
                (args_info->element_count != 0U || args_info->child_count != 0U)) {
                return std::unexpected(libuasset::make_error(
                    ErrorCategory::unsupported_operation,
                    "Formatted FText arguments require runtime formatting semantics", GSection));
            }
        }
        return materialize_node(value, **format);
    }
    return std::unexpected(libuasset::make_error(
        ErrorCategory::unsupported_operation,
        "FText history requires runtime formatting, culture, string-table or generator data",
        GSection));
}

} // namespace

lu_status lu_blueprint_pin_text_materialize(const lu_package* package, const uint8_t* body,
                                            size_t body_size, const lu_blueprint_format* format,
                                            const lu_blueprint_text_span* span,
                                            const lu_ftext_decode_gates* gates, lu_string* out,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || body == nullptr || format == nullptr || span == nullptr ||
                out == nullptr) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "Package, body, format, span and output are required");
            }
            libuasset::BlueprintFormat parsed_format;
            // Validate shared Blueprint format snapshot through the public parser.
            const ValueResult<libuasset::BlueprintFormat> format_result =
                libuasset::parse_blueprint_format(*format);
            if (!format_result) {
                return set_error(error, format_result.error());
            }
            parsed_format = *format_result;
            if (!span->present) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, LU_ERROR_INVALID_ARGUMENT, "Blueprint pin text span is not present");
            }
            if (span->offset > body_size || span->size > body_size - span->offset) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, LU_ERROR_MALFORMED_PROPERTY,
                    "Blueprint pin text span exceeds the pin body");
            }
            const std::uint8_t* data = body + static_cast<std::size_t>(span->offset);
            const std::size_t size = static_cast<std::size_t>(span->size);
            lu_property_value* decoded = nullptr;
            size_t consumed = 0U;
            lu_error text_error{};
            const lu_status decode_status =
                libuasset::ftext_detail::decode_ftext_buffer_for_blueprint(
                    package->package, parsed_format.swapped, data, size, gates, nullptr, &decoded,
                    &consumed, &text_error);
            if (decode_status != LU_OK) {
                const Error converted = public_error(decode_status, text_error);
                return set_error(error, converted);
            }
            if (consumed != size) {
                lu_property_value_release(decoded);
                return libuasset::c_api_blueprint_detail::fail(
                    error, LU_ERROR_MALFORMED_PROPERTY,
                    "FText span has trailing bytes after the decoded record");
            }
            ValueResult<std::string> text = materialize_node(decoded, 0U);
            lu_property_value_release(decoded);
            if (!text) {
                return set_error(error, text.error());
            }
            lu_string result{};
            const lu_status made = make_lu_string(*text, &result, error);
            if (made != LU_OK) {
                return made;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected blueprint pin text materialization failure");
}
