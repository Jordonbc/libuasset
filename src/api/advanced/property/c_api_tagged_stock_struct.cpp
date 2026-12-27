// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged_stock_struct.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/tagged_stock_struct.h"

namespace {

using libuasset::Package;
using libuasset::TaggedPropertyTag;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::tagged_error;
using libuasset::property_detail::stock_struct_named;

constexpr const char* GSection = "tagged-stock-struct";

struct StockNameEntry {
    std::uint32_t kind;
    const char* name;
    std::uint8_t dedicated_reader;
};

constexpr StockNameEntry GStockNames[] = {
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM, "Transform", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM, "FTransform", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM3F, "Transform3f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM3F, "FTransform3f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2D, "Box2D", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2D, "FBox2D", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2F, "Box2f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2F, "FBox2f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS, "BoxSphereBounds", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS, "FBoxSphereBounds", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS3F, "BoxSphereBounds3f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS3F, "FBoxSphereBounds3f", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TOP_LEVEL_ASSET_PATH, "TopLevelAssetPath", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TOP_LEVEL_ASSET_PATH, "FTopLevelAssetPath", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_RATE, "FrameRate", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_RATE, "FFrameRate", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_TIME, "FrameTime", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_TIME, "FFrameTime", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_QUALIFIED_FRAME_TIME, "QualifiedFrameTime", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_QUALIFIED_FRAME_TIME, "FQualifiedFrameTime", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TIMECODE, "Timecode", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TIMECODE, "FTimecode", 1U},
    {UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM, "RandomStream", 0U},
    {UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM, "FRandomStream", 0U},
    {UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX, "OrientedBox", 0U},
    {UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX, "FOrientedBox", 0U}};

/** Returns the matched stock entry, or NULL. */
const StockNameEntry* find_stock(const Package& package, const TaggedPropertyTag& tag) {
    for (const StockNameEntry& entry : GStockNames) {
        if (stock_struct_named(package.names, tag, entry.name)) {
            return &entry;
        }
    }
    return nullptr;
}

/** Copies the stored struct identity reference. */
uasset_name_ref stored_identity(const TaggedPropertyTag& tag) noexcept {
    libuasset::NameRef reference{};
    if (tag.modern && !tag.type_tree.empty() && !tag.type_tree.front().children.empty()) {
        reference = tag.type_tree.front().children.front().name;
    } else if (!tag.modern && tag.has_legacy_struct_name) {
        reference = tag.legacy_struct_name;
    }
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

} // namespace

uasset_status uasset_package_classify_tagged_stock_struct(const uasset_package* package,
                                                          const uasset_tagged_stream_range* stream,
                                                          std::uint32_t property_ordinal,
                                                          uasset_tagged_stock_struct_info* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || stream == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, stream and classification output are required",
                                    GSection);
            }
            libuasset::ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *stream);
            if (!parsed) {
                return libuasset::c_api_detail::set_error(error, parsed.error());
            }
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property ordinal is outside the tagged stream", GSection);
            }
            const TaggedPropertyTag& tag = tags[property_ordinal];
            if (tag.root_type_name != "StructProperty") {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Selected property is not a StructProperty", GSection);
            }
            const StockNameEntry* entry = find_stock(package->package, tag);
            if (entry == nullptr) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Selected StructProperty is not a documented tagged-only "
                                    "CoreUObject stock struct",
                                    GSection);
            }
            uasset_tagged_stock_struct_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.kind = entry->kind;
            result.stored_identity = stored_identity(tag);
            result.modern_identity = tag.modern ? 1U : 0U;
            result.legacy_tag = tag.modern ? 0U : 1U;
            result.dedicated_reader_available = entry->dedicated_reader;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected tagged stock struct classification failure");
}
