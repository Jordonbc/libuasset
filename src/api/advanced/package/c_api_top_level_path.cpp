#include <libuasset/advanced/package/top_level_path.h>
#include <libuasset/advanced/package/name_types.h>

#include <string_view>

#include "api/common/c_api_tagged_internal.h"
#include "property/name_property_codec.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "top-level-asset-path-property";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_status report_framing(uasset_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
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

/** Collect only exact reflected property names. A valid unknown field is
 * intentionally uninterpreted. A skipped known property still counts toward
 * duplicate detection, even though it supplies no value. */
uasset_status read_members(const Package& package, const ParsedTaggedExport& nested, size_t offset,
                       uasset_top_level_path_value& result, uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator)
            break;
        if (tag.name.number != 0)
            continue;
        const bool package_name = tag.name_text == "PackageName";
        if (!package_name && tag.name_text != "AssetName")
            continue;
        const uint32_t member =
            package_name ? UASSET_TOP_LEVEL_PATH_PACKAGE_NAME : UASSET_TOP_LEVEL_PATH_ASSET_NAME;
        if ((seen & member) != 0 || array_indexed(tag))
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate or array-indexed asset path member");
        seen |= member;
        if (!plain_name_property(tag))
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Unsupported asset path member flags or framing");
        if (tag.skipped_serialize)
            continue;
        if (!tag.has_value_bytes)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY, "Asset path member has no value");
        const size_t start = offset + static_cast<size_t>(tag.value_offset);
        const auto value =
            read_bare_name_property(package, nested.payload.subspan(start, tag.value_size));
        if (!value)
            return report_framing(error, value.error());
        if (value->number < 0)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Asset path member has an invalid name suffix");
        uasset_name_ref& target = package_name ? result.package_name : result.asset_name;
        target = {value->index, value->number};
        result.present |= member;
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_get_top_level_asset_path_property(uasset_package* package,
                                                       const uasset_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       uasset_top_level_path_value* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");

            const auto parsed = parse_tagged_export(package->package, *outer);
            if (!parsed)
                return report_framing(error, parsed.error());
            const auto& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Asset path ordinal is out of range");
            const TaggedPropertyTag& tag = tags[ordinal];
            if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes ||
                tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag) ||
                !stock_struct_named(package->package.names, tag, "TopLevelAssetPath"))
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Selected property is not a supported stock tagged asset path");
            if (tag.array_index < 0)
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Asset path array index is negative");

            const uasset_tagged_stream_range range{outer->offset + tag.value_offset, tag.value_size,
                                               outer->export_index, 0};
            const auto nested = parse_tagged_export(package->package, range);
            if (!nested)
                return report_framing(error, nested.error());
            if (!understood_struct_framing(nested->stream))
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Unknown nested asset path property flags");

            uasset_top_level_path_value result{};
            const uasset_status status = read_members(package->package, *nested,
                                                  static_cast<size_t>(range.offset), result, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected tagged asset path read failure");
}
