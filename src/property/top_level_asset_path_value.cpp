// SPDX-License-Identifier: MPL-2.0

#include "property/top_level_asset_path_value.h"

#include <cstddef>

#include "property/name_property_codec.h"
#include "property/tagged_stock_struct.h"

namespace libuasset::property_detail {
namespace {

constexpr const char* GSection = "top-level-asset-path-property";

Error framing_error(Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return source;
}

/** True when a modern or legacy child tag is array-indexed. */
bool array_indexed(const TaggedPropertyTag& tag) noexcept {
    return tag.modern ? tag.has_array_index : tag.array_index != 0;
}

/** True when a modern or legacy child tag names one plain NameProperty. */
bool plain_name_property(const TaggedPropertyTag& tag) noexcept {
    if (tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag))
        return false;
    if (!tag.modern)
        return tag.root_type_name == "NameProperty";
    if (tag.type_tree.size() != 1U)
        return false;
    const TypeNameNode& type = tag.type_tree.front();
    return type.name.number == 0 && type.name_text == "NameProperty" && type.children.empty();
}

/** Collects only exact reflected property names. A valid unknown field stays
 * uninterpreted. A skipped known property still counts toward duplicate
 * detection even though it supplies no value. */
Status read_members(const Package& package, const TaggedPropertyStream& nested,
                    std::span<const std::uint8_t> payload, std::size_t offset,
                    DecodedTopLevelAssetPath& result) {
    std::uint32_t seen = 0U;
    for (const TaggedPropertyTag& tag : nested.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool package_name = tag.name_text == "PackageName";
        if (!package_name && tag.name_text != "AssetName")
            continue;
        const std::uint32_t member =
            package_name ? GTopLevelAssetPathPackageName : GTopLevelAssetPathAssetName;
        if ((seen & member) != 0U || array_indexed(tag))
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Duplicate or array-indexed asset path member",
                                              GSection));
        seen |= member;
        if (!plain_name_property(tag))
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Unsupported asset path member flags or framing",
                                              GSection));
        if (tag.skipped_serialize)
            continue;
        if (!tag.has_value_bytes)
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Asset path member has no value", GSection));
        const std::size_t start = offset + static_cast<std::size_t>(tag.value_offset);
        const ValueResult<NameRef> value =
            read_bare_name_property(package, payload.subspan(start, tag.value_size));
        if (!value)
            return std::unexpected(framing_error(value.error()));
        if (value->number < 0)
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Asset path member has an invalid name suffix",
                                              GSection));
        NameRef& target = package_name ? result.package_name : result.asset_name;
        target = {value->index, value->number};
        result.present |= member;
    }
    return {};
}

} // namespace

ValueResult<DecodedTopLevelAssetPath> read_top_level_asset_path_property(const Package& package,
                                                                         PropertyStreamRange range,
                                                                         std::uint32_t ordinal) {
    const ValueResult<ParsedPropertyStreamView> outer =
        parse_property_stream_range(package, range);
    if (!outer)
        return std::unexpected(framing_error(outer.error()));
    const std::vector<TaggedPropertyTag>& tags = outer->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Asset path ordinal is out of range", GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (!understood_struct_framing(outer->stream) || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
        !stock_struct_named(package.names, tag, "TopLevelAssetPath"))
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Selected property is not a supported stock tagged asset path", GSection));
    if (tag.array_index < 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Asset path array index is negative", GSection));

    PropertyStreamRange nested_range{range.offset + tag.value_offset, tag.value_size,
                                     range.export_index, 0U};
    const ValueResult<ParsedPropertyStreamView> nested =
        parse_property_stream_range(package, nested_range);
    if (!nested)
        return std::unexpected(framing_error(nested.error()));
    if (!understood_struct_framing(nested->stream))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unknown nested asset path property flags", GSection));

    DecodedTopLevelAssetPath result{};
    const Status status = read_members(package, nested->stream, nested->payload,
                                       static_cast<std::size_t>(nested_range.offset), result);
    if (!status)
        return std::unexpected(status.error());
    return result;
}

} // namespace libuasset::property_detail
