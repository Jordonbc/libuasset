#include <libuasset/advanced/property/value_convert.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "property/values_internal.h"

namespace {

using libuasset::DecodedPropertyValue;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::ParseLimits;
using libuasset::PropertyTypeSpec;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "property-convert";
constexpr std::uint64_t GMaxStreamBytes = 16U << 20;

} // namespace

namespace {

/** Decodes and converts one property value using already validated options. */
uasset_status decode_property_value_as(const uasset_package* package, const uasset_tagged_stream_range* range,
                                   uint32_t property_ordinal,
                                   const uasset_value_type_desc* destination_type,
                                   const uasset_value_decode_options* options,
                                   uasset_property_value** out_value, uasset_error* error) {
    if (package == nullptr || range == nullptr || destination_type == nullptr ||
        out_value == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range, destination type and output are required",
                            GSection);
    }
    if (range->length > GMaxStreamBytes) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged stream exceeds the bounded decode stream size", GSection);
    }
    libuasset::EnumSchemaResolver resolver;
    const uasset_status option_status = parse_value_decode_options(options, resolver, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    const ValueResult<PropertyTypeSpec> parsed_descriptor =
        libuasset::value_detail::parse_value_type_descriptor(destination_type,
                                                             package->package.limits);
    if (!parsed_descriptor) {
        return set_error(error, parsed_descriptor.error());
    }
    const PropertyTypeSpec& destination = *parsed_descriptor;
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package->package, *range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        const std::uint64_t value_offset =
            static_cast<std::uint64_t>(range->offset) + tag.value_offset;
        if (value_offset > parsed->payload.size() ||
            tag.value_size > parsed->payload.size() - value_offset) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Selected property value exceeds its export payload", GSection);
        }
        value_bytes = parsed->payload.subspan(static_cast<std::size_t>(value_offset),
                                              static_cast<std::size_t>(tag.value_size));
    }
    const ValueResult<PropertyTypeSpec> stored =
        libuasset::value_detail::build_property_type_spec(package->package, tag);
    if (!stored) {
        return set_error(error, stored.error());
    }
    ValueResult<DecodedPropertyValue> decoded =
        libuasset::decode_tagged_property_value_with_resolver(package->package, tag, value_bytes,
                                                              package->package.limits, resolver);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    libuasset::Diagnostics diagnostics;
    const Status converted = libuasset::value_detail::convert_decoded_value(
        package->package, *decoded, *stored, destination, resolver, diagnostics);
    if (!converted) {
        return set_error(error, converted.error());
    }
    const std::vector<libuasset::Diagnostic>& items = diagnostics.items();
    decoded->diagnostics.insert(decoded->diagnostics.end(), items.begin(), items.end());
    std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
    result->document = std::move(*decoded);
    *out_value = result.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_property_value_as(const uasset_package* package,
                                              const uasset_tagged_stream_range* range,
                                              uint32_t property_ordinal,
                                              const uasset_value_type_desc* destination_type,
                                              uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_property_value_as(package, range, property_ordinal, destination_type,
                                            nullptr, out_value, error);
        },
        GSection, "Unexpected property value conversion failure");
}

uasset_status uasset_package_decode_property_value_as_with_options(
    const uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    const uasset_value_type_desc* destination_type, const uasset_value_decode_options* options,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_property_value_as(package, range, property_ordinal, destination_type,
                                            options, out_value, error);
        },
        GSection, "Unexpected property value conversion failure");
}

uasset_status uasset_property_value_get_conversion_diagnostic(const uasset_property_value* value,
                                                      uint32_t index,
                                                      uasset_conversion_diagnostic_info* out_info,
                                                      uasset_string* out_message, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (value == nullptr || out_info == nullptr || out_message == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property value, diagnostic info and message are required",
                                    GSection);
            }
            if (index >= value->document.diagnostics.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Conversion diagnostic index is invalid", GSection);
            }
            const libuasset::Diagnostic& diagnostic = value->document.diagnostics[index];
            uasset_conversion_diagnostic_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            switch (diagnostic.severity) {
            case libuasset::Severity::info:
                info.severity = UASSET_SEVERITY_INFO;
                break;
            case libuasset::Severity::warning:
                info.severity = UASSET_SEVERITY_WARNING;
                break;
            case libuasset::Severity::error:
                info.severity = UASSET_SEVERITY_ERROR;
                break;
            }
            info.has_offset = diagnostic.has_offset ? 1U : 0U;
            info.no_output = diagnostic.no_output ? 1U : 0U;
            info.offset = diagnostic.has_offset ? diagnostic.offset : 0U;
            libuasset::c_api_detail::copy_c_string(
                info.category, sizeof(info.category),
                libuasset::error_category_name(diagnostic.category));
            libuasset::c_api_detail::copy_c_string(info.section, sizeof(info.section),
                                                   diagnostic.section);
            libuasset::c_api_detail::copy_c_string(info.path, sizeof(info.path), diagnostic.path);
            libuasset::c_api_detail::copy_c_string(info.limit, sizeof(info.limit),
                                                   diagnostic.limit);
            uasset_string message{};
            const uasset_status status =
                libuasset::c_api_detail::make_uasset_string(diagnostic.message, &message, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            *out_message = message;
            return UASSET_OK;
        },
        GSection, "Unexpected conversion diagnostic access failure");
}
