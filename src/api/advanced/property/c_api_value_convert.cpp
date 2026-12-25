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
lu_status decode_property_value_as(const lu_package* package, const lu_tagged_stream_range* range,
                                   uint32_t property_ordinal,
                                   const lu_value_type_desc* destination_type,
                                   const lu_value_decode_options* options,
                                   lu_property_value** out_value, lu_error* error) {
    if (package == nullptr || range == nullptr || destination_type == nullptr ||
        out_value == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range, destination type and output are required",
                            GSection);
    }
    if (range->length > GMaxStreamBytes) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged stream exceeds the bounded decode stream size", GSection);
    }
    libuasset::EnumSchemaResolver resolver;
    const lu_status option_status = parse_value_decode_options(options, resolver, error);
    if (option_status != LU_OK) {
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
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        const std::uint64_t value_offset =
            static_cast<std::uint64_t>(range->offset) + tag.value_offset;
        if (value_offset > parsed->payload.size() ||
            tag.value_size > parsed->payload.size() - value_offset) {
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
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
    std::unique_ptr<lu_property_value> result = std::make_unique<lu_property_value>();
    result->document = std::move(*decoded);
    *out_value = result.release();
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_property_value_as(const lu_package* package,
                                              const lu_tagged_stream_range* range,
                                              uint32_t property_ordinal,
                                              const lu_value_type_desc* destination_type,
                                              lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return decode_property_value_as(package, range, property_ordinal, destination_type,
                                            nullptr, out_value, error);
        },
        GSection, "Unexpected property value conversion failure");
}

lu_status lu_package_decode_property_value_as_with_options(
    const lu_package* package, const lu_tagged_stream_range* range, uint32_t property_ordinal,
    const lu_value_type_desc* destination_type, const lu_value_decode_options* options,
    lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return decode_property_value_as(package, range, property_ordinal, destination_type,
                                            options, out_value, error);
        },
        GSection, "Unexpected property value conversion failure");
}

lu_status lu_property_value_get_conversion_diagnostic(const lu_property_value* value,
                                                      uint32_t index,
                                                      lu_conversion_diagnostic_info* out_info,
                                                      lu_string* out_message, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (value == nullptr || out_info == nullptr || out_message == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Property value, diagnostic info and message are required",
                                    GSection);
            }
            if (index >= value->document.diagnostics.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Conversion diagnostic index is invalid", GSection);
            }
            const libuasset::Diagnostic& diagnostic = value->document.diagnostics[index];
            lu_conversion_diagnostic_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            switch (diagnostic.severity) {
            case libuasset::Severity::info:
                info.severity = LU_SEVERITY_INFO;
                break;
            case libuasset::Severity::warning:
                info.severity = LU_SEVERITY_WARNING;
                break;
            case libuasset::Severity::error:
                info.severity = LU_SEVERITY_ERROR;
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
            lu_string message{};
            const lu_status status =
                libuasset::c_api_detail::make_lu_string(diagnostic.message, &message, error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = info;
            *out_message = message;
            return LU_OK;
        },
        GSection, "Unexpected conversion diagnostic access failure");
}
