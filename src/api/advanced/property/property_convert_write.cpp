// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_convert_write.h>

#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_types.h"

#include "property/property_values.h"
#include "property/property_values_convert_internal.h"

namespace {

constexpr const char* GSection = "property-convert-write";

using libuasset::ConvertedPropertyTag;
using libuasset::DecodedValueNode;
using libuasset::EnumSchemaResolver;
using libuasset::Package;
using libuasset::PropertyTypeNode;
using libuasset::PropertyTypeSpec;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

uasset_status fail(uasset_error* error, uasset_status status, const char* message) {
    return tagged_error(error, status, message, GSection);
}

/** Translates one validated private destination tag into the public descriptor. */
uasset_status translate_destination_tag(const ConvertedPropertyTag& tag,
                                        uasset_property_tag_desc& out,
                                        std::vector<uasset_property_type_node>& nodes) {
    out = {};
    out.struct_size = sizeof(out);
    out.name = {tag.property_name.index, tag.property_name.number};
    out.has_array_index = tag.has_array_index ? 1U : 0U;
    out.array_index = tag.array_index;
    out.has_property_guid = tag.has_property_guid ? 1U : 0U;
    for (std::size_t byte = 0U; byte < sizeof(out.property_guid); ++byte) {
        out.property_guid[byte] = tag.property_guid[byte];
    }
    if (!tag.type_nodes.empty()) {
        nodes.reserve(tag.type_nodes.size());
        for (const PropertyTypeNode& node : tag.type_nodes) {
            nodes.push_back(uasset_property_type_node{{node.name.index, node.name.number},
                                                      node.parameter_count});
        }
        out.type_nodes = nodes.data();
        out.type_node_count = nodes.size();
        return UASSET_OK;
    }
    out.legacy_type = {tag.legacy_type.index, tag.legacy_type.number};
    out.has_legacy_enum_name = tag.has_legacy_enum_name ? 1U : 0U;
    out.legacy_enum_name = {tag.legacy_enum_name.index, tag.legacy_enum_name.number};
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_convert_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, std::uint32_t ordinal,
    const uasset_value_type_desc* destination_type, const uasset_value_decode_options* options,
    uasset_property_value** out_converted, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || destination_type == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and destination type are required");
            }
            const Package& source = package->package;
            if (range->export_index >= source.exports.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Tagged range export index is outside the export table");
            }
            const ValueResult<PropertyTypeSpec> destination =
                libuasset::c_api_detail::parse_public_value_type_descriptor(destination_type,
                                                                            source.limits);
            if (!destination)
                return set_error(error, destination.error());
            libuasset::c_api_detail::PublicEnumSchemaResolver resolver_state;
            EnumSchemaResolver resolver;
            const uasset_status option_status =
                parse_value_decode_options(options, resolver_state, resolver, error);
            if (option_status != UASSET_OK)
                return option_status;
            uasset_property_value* snapshot = nullptr;
            const uasset_status converted = uasset_package_decode_property_value_as_with_options(
                package, range, ordinal, destination_type, options, &snapshot, error);
            if (converted != UASSET_OK)
                return converted;
            std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)> owner(
                snapshot, uasset_property_value_release);
            if (snapshot == nullptr || snapshot->document.nodes.empty()) {
                return fail(error, UASSET_ERROR_INTERNAL, "Converted snapshot is empty");
            }
            const DecodedValueNode& root = snapshot->document.nodes.front();
            if ((root.flags & libuasset::GValueFlagConverted) == 0U) {
                if (out_converted != nullptr)
                    *out_converted = owner.release();
                return UASSET_OK;
            }
            const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, *range);
            if (!parsed)
                return set_error(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream");
            }
            const TaggedPropertyTag& tagged = tags[ordinal];
            std::vector<std::uint8_t> encoded_value;
            const Status value_status = libuasset::value_detail::encode_converted_property_value(
                source, *destination, snapshot->document, resolver, encoded_value);
            if (!value_status)
                return set_error(error, value_status.error());
            ConvertedPropertyTag private_tag;
            const Status tag_status = libuasset::value_detail::build_converted_property_tag(
                source, *destination, tagged, private_tag);
            if (!tag_status)
                return set_error(error, tag_status.error());
            uasset_property_tag_desc descriptor{};
            std::vector<uasset_property_type_node> nodes;
            const uasset_status translated_status =
                translate_destination_tag(private_tag, descriptor, nodes);
            if (translated_status != UASSET_OK)
                return translated_status;
            const uasset_status replaced = uasset_package_replace_tagged_property(
                package, range->export_index, ordinal, &descriptor,
                encoded_value.empty() ? nullptr : encoded_value.data(), encoded_value.size(),
                error);
            if (replaced != UASSET_OK)
                return replaced;
            if (out_converted != nullptr)
                *out_converted = owner.release();
            return UASSET_OK;
        },
        GSection, "Unexpected property conversion write failure");
}
