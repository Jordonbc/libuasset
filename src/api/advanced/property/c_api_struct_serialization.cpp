// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/struct_serialization.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "property/native_struct_serializers.h"
#include "property/properties.h"
#include "property/tagged_stock_struct.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::property_detail::stock_struct_identity;

/** Error section for struct serialization classification. */
constexpr const char* GSection = "struct-serialization";
/** StructProperty root type name. */
constexpr std::string_view GStructPropertyName = "StructProperty";
/** Maximum accepted struct identity short-name length. */
constexpr std::size_t GMaxStructNameBytes = 128U;
/** Modern tag flag bit for binary or native struct serialization. */
constexpr std::uint8_t GBinaryOrNativeFlag = 0x08U;
/** Number of GUID 32-bit words in legacy StructGuid. */
constexpr std::size_t GGuidWordCount = 4U;
/** Number of bytes in each GUID word. */
constexpr std::size_t GGuidWordBytes = 4U;
/** Maximum modern struct type tree children: struct path and optional GUID. */
constexpr std::size_t GMaxStructTypeChildren = 2U;

/** Recognized core stock serialization category. */
enum class StockCategory : std::uint8_t { none, native, tagged_only };

/** Recognized stock struct identity and its documented serialization form. */
struct StockEntry {
    std::string_view name;
    StockCategory category;
};

/**
 * Exact short names currently dispatched as native/direct stock struct
 * serializers by the canonical property-value decoder, plus the documented
 * SoftObjectPath/Text direct forms. This table never guesses payload layout.
 */
constexpr StockEntry GStockEntries[] = {{"Vector", StockCategory::native},
                                        {"FVector", StockCategory::native},
                                        {"Vector3d", StockCategory::native},
                                        {"FVector3d", StockCategory::native},
                                        {"Vector3f", StockCategory::native},
                                        {"FVector3f", StockCategory::native},
                                        {"Vector2D", StockCategory::native},
                                        {"FVector2D", StockCategory::native},
                                        {"Vector2d", StockCategory::native},
                                        {"FVector2d", StockCategory::native},
                                        {"Vector2f", StockCategory::native},
                                        {"FVector2f", StockCategory::native},
                                        {"Vector4", StockCategory::native},
                                        {"FVector4", StockCategory::native},
                                        {"Vector4d", StockCategory::native},
                                        {"FVector4d", StockCategory::native},
                                        {"Vector4f", StockCategory::native},
                                        {"FVector4f", StockCategory::native},
                                        {"Quat", StockCategory::native},
                                        {"FQuat", StockCategory::native},
                                        {"Quat4d", StockCategory::native},
                                        {"FQuat4d", StockCategory::native},
                                        {"Quat4f", StockCategory::native},
                                        {"FQuat4f", StockCategory::native},
                                        {"Rotator", StockCategory::native},
                                        {"FRotator", StockCategory::native},
                                        {"Rotator3d", StockCategory::native},
                                        {"FRotator3d", StockCategory::native},
                                        {"Rotator3f", StockCategory::native},
                                        {"FRotator3f", StockCategory::native},
                                        {"Matrix", StockCategory::native},
                                        {"FMatrix", StockCategory::native},
                                        {"Matrix44d", StockCategory::native},
                                        {"FMatrix44d", StockCategory::native},
                                        {"Matrix44f", StockCategory::native},
                                        {"FMatrix44f", StockCategory::native},
                                        {"Color", StockCategory::native},
                                        {"FColor", StockCategory::native},
                                        {"LinearColor", StockCategory::native},
                                        {"FLinearColor", StockCategory::native},
                                        {"Box", StockCategory::native},
                                        {"FBox", StockCategory::native},
                                        {"Box3d", StockCategory::native},
                                        {"FBox3d", StockCategory::native},
                                        {"Box3f", StockCategory::native},
                                        {"FBox3f", StockCategory::native},
                                        {"IntPoint", StockCategory::native},
                                        {"FIntPoint", StockCategory::native},
                                        {"IntVector", StockCategory::native},
                                        {"FIntVector", StockCategory::native},
                                        {"IntVector4", StockCategory::native},
                                        {"FIntVector4", StockCategory::native},
                                        {"Guid", StockCategory::native},
                                        {"FGuid", StockCategory::native},
                                        {"DateTime", StockCategory::native},
                                        {"FDateTime", StockCategory::native},
                                        {"Timespan", StockCategory::native},
                                        {"FTimespan", StockCategory::native},
                                        {"FrameNumber", StockCategory::native},
                                        {"FFrameNumber", StockCategory::native},
                                        {"Plane", StockCategory::native},
                                        {"FPlane", StockCategory::native},
                                        {"Plane4d", StockCategory::native},
                                        {"FPlane4d", StockCategory::native},
                                        {"Plane4f", StockCategory::native},
                                        {"FPlane4f", StockCategory::native},
                                        {"TwoVectors", StockCategory::native},
                                        {"FTwoVectors", StockCategory::native},
                                        {"Sphere", StockCategory::native},
                                        {"FSphere", StockCategory::native},
                                        {"Sphere3d", StockCategory::native},
                                        {"FSphere3d", StockCategory::native},
                                        {"Sphere3f", StockCategory::native},
                                        {"FSphere3f", StockCategory::native},
                                        {"Ray", StockCategory::native},
                                        {"FRay", StockCategory::native},
                                        {"Ray3d", StockCategory::native},
                                        {"FRay3d", StockCategory::native},
                                        {"Ray3f", StockCategory::native},
                                        {"FRay3f", StockCategory::native},
                                        {"SoftObjectPath", StockCategory::native},
                                        {"FSoftObjectPath", StockCategory::native},
                                        {"Text", StockCategory::native},
                                        {"FText", StockCategory::native},
                                        {"Transform", StockCategory::tagged_only},
                                        {"FTransform", StockCategory::tagged_only},
                                        {"Transform3f", StockCategory::tagged_only},
                                        {"FTransform3f", StockCategory::tagged_only},
                                        {"Box2D", StockCategory::tagged_only},
                                        {"FBox2D", StockCategory::tagged_only},
                                        {"Box2f", StockCategory::tagged_only},
                                        {"FBox2f", StockCategory::tagged_only},
                                        {"BoxSphereBounds", StockCategory::tagged_only},
                                        {"FBoxSphereBounds", StockCategory::tagged_only},
                                        {"BoxSphereBounds3f", StockCategory::tagged_only},
                                        {"FBoxSphereBounds3f", StockCategory::tagged_only},
                                        {"TopLevelAssetPath", StockCategory::tagged_only},
                                        {"FTopLevelAssetPath", StockCategory::tagged_only},
                                        {"FrameRate", StockCategory::tagged_only},
                                        {"FFrameRate", StockCategory::tagged_only},
                                        {"FrameTime", StockCategory::tagged_only},
                                        {"FFrameTime", StockCategory::tagged_only},
                                        {"QualifiedFrameTime", StockCategory::tagged_only},
                                        {"FQualifiedFrameTime", StockCategory::tagged_only},
                                        {"Timecode", StockCategory::tagged_only},
                                        {"FTimecode", StockCategory::tagged_only},
                                        {"RandomStream", StockCategory::tagged_only},
                                        {"FRandomStream", StockCategory::tagged_only},
                                        {"OrientedBox", StockCategory::tagged_only},
                                        {"FOrientedBox", StockCategory::tagged_only}};

/** Looks up a recognized stock struct short name. */
StockCategory stock_category(std::string_view name) noexcept {
    for (const StockEntry& entry : GStockEntries) {
        if (entry.name == name) {
            return entry.category;
        }
    }
    const libuasset::NativeStructSelectionInfo selected = libuasset::native_struct_selection(name);
    if (selected.selection == libuasset::NativeStructSelection::structured_serializer ||
        selected.selection == libuasset::NativeStructSelection::archive_serializer) {
        return StockCategory::native;
    }
    if (selected.selection == libuasset::NativeStructSelection::archive_fallthrough ||
        selected.selection == libuasset::NativeStructSelection::tagged_only) {
        return StockCategory::tagged_only;
    }
    return StockCategory::none;
}

/** Copies a legacy GUID into A, B, C, D little-endian byte order. */
void copy_legacy_guid(const libuasset::Guid& guid,
                      std::uint8_t (&out)[GGuidWordCount * GGuidWordBytes]) noexcept {
    const std::uint32_t words[GGuidWordCount] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
        for (std::size_t byte = 0U; byte < GGuidWordBytes; ++byte) {
            out[word * GGuidWordBytes + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

/** Records one resolved struct name and enforces its nonempty bound. */
Status resolve_struct_name(const Package& package, const NameRef& reference,
                           const std::string& parsed_text, std::string& out) {
    if (!parsed_text.empty()) {
        out = parsed_text;
    } else {
        const ValueResult<std::string> resolved = package.names.resolve_utf8(reference);
        if (!resolved) {
            return std::unexpected(libuasset::make_error(ErrorCategory::schema_unresolved,
                                                         "StructProperty struct name is unresolved",
                                                         GSection));
        }
        out = *resolved;
    }
    if (out.empty()) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                     "StructProperty struct identity is empty",
                                                     GSection));
    }
    if (out.size() > GMaxStructNameBytes) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                     "StructProperty identity exceeds its bound",
                                                     GSection));
    }
    return {};
}

/** Validates and extracts modern or legacy StructProperty identity metadata. */
Status extract_identity(const Package& package, const TaggedPropertyTag& tag,
                        uasset_struct_serialization_info& info, StockCategory& category) {
    category = StockCategory::none;
    if (tag.modern) {
        if (tag.type_tree.empty()) {
            return std::unexpected(libuasset::make_error(ErrorCategory::schema_unresolved,
                                                         "Modern StructProperty has no type tree",
                                                         GSection));
        }
        const TypeNameNode& root = tag.type_tree.front();
        if (root.children.empty()) {
            return std::unexpected(libuasset::make_error(ErrorCategory::schema_unresolved,
                                                         "StructProperty has no struct type child",
                                                         GSection));
        }
        if (root.children.size() > GMaxStructTypeChildren) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::malformed_property,
                "StructProperty type tree has too many direct children", GSection));
        }
        const TypeNameNode& struct_node = root.children.front();
        std::string struct_name;
        const Status name_status =
            resolve_struct_name(package, struct_node.name, struct_node.name_text, struct_name);
        if (!name_status) {
            return name_status;
        }
        info.has_struct_name = 1U;
        info.struct_name = {struct_node.name.index, struct_node.name.number};
        if (root.children.size() == GMaxStructTypeChildren) {
            const TypeNameNode& guid_node = root.children[1];
            std::string guid_name;
            const Status guid_status =
                resolve_struct_name(package, guid_node.name, guid_node.name_text, guid_name);
            if (!guid_status) {
                return guid_status;
            }
            info.has_modern_guid = 1U;
            info.modern_guid_name = {guid_node.name.index, guid_node.name.number};
        }
        const std::string_view stock_name = stock_struct_identity(tag);
        if (!stock_name.empty()) {
            info.core_stock_identity = 1U;
            category = stock_category(stock_name);
        }
        return {};
    }
    if (!tag.has_legacy_struct_name) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::schema_unresolved,
                                  "Legacy StructProperty has no StructName extra", GSection));
    }
    const ValueResult<std::string> legacy_text = package.names.resolve_utf8(tag.legacy_struct_name);
    if (!legacy_text) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::schema_unresolved,
                                  "Legacy StructProperty StructName is unresolved", GSection));
    }
    if (legacy_text->empty()) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                     "Legacy StructProperty identity is empty",
                                                     GSection));
    }
    if (legacy_text->size() > GMaxStructNameBytes) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::malformed_property,
                                  "Legacy StructProperty identity exceeds its bound", GSection));
    }
    info.has_struct_name = 1U;
    info.struct_name = {tag.legacy_struct_name.index, tag.legacy_struct_name.number};
    if (tag.has_legacy_struct_guid) {
        info.has_legacy_struct_guid = 1U;
        copy_legacy_guid(tag.legacy_struct_guid, info.legacy_struct_guid);
    }
    info.core_stock_identity = 1U;
    category = stock_category(*legacy_text);
    return {};
}

/** Fills classification metadata and commits output only after success. */
uasset_status classify_impl(const Package& package, const uasset_tagged_stream_range& range,
                            std::uint32_t property_ordinal, bool caller_immutable,
                            uasset_struct_serialization_info* out, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    if (tag.root_type_name != GStructPropertyName) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Selected property is not a StructProperty", GSection);
    }
    if (!tag.has_value_bytes && !tag.skipped_serialize) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "StructProperty tag has no value region", GSection);
    }

    uasset_struct_serialization_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.tag_offset = static_cast<std::uint64_t>(range.offset) + tag.tag_offset;
    info.tag_size = tag.tag_size;
    if (tag.has_value_bytes) {
        info.value_offset = static_cast<std::uint64_t>(range.offset) + tag.value_offset;
        info.value_size = tag.value_size;
    }
    info.declared_size = tag.size;
    info.array_index = tag.has_array_index ? tag.array_index : 0;
    info.has_array_index = tag.has_array_index ? 1U : 0U;
    info.has_value_bytes = tag.has_value_bytes ? 1U : 0U;
    info.modern = tag.modern ? 1U : 0U;
    info.tag_flags = tag.flags;
    info.has_binary_or_native_serialize = tag.has_binary_or_native_serialize ? 1U : 0U;
    info.has_unknown_flags = tag.has_unknown_flags ? 1U : 0U;
    info.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
    info.immutable_schema_gate_open =
        (!tag.modern || (tag.flags & GBinaryOrNativeFlag) != 0U) ? 1U : 0U;

    StockCategory category = StockCategory::none;
    const Status identity = extract_identity(package, tag, info, category);
    if (!identity) {
        return set_error(error, identity.error());
    }
    info.known_native_serializer =
        category == StockCategory::native && package.summary.versions.ue4_at_least(
                                                 libuasset::ue4_version::kNativeImmutableStructs)
            ? 1U
            : 0U;
    info.known_tagged_only = category == StockCategory::tagged_only ? 1U : 0U;

    if (tag.has_unknown_flags) {
        info.mode = UASSET_STRUCT_SERIALIZATION_UNKNOWN;
        info.schema_required = 1U;
    } else if (!tag.modern) {
        if (info.known_native_serializer != 0U) {
            info.mode = UASSET_STRUCT_SERIALIZATION_NATIVE;
        } else if (info.known_tagged_only != 0U) {
            info.mode = UASSET_STRUCT_SERIALIZATION_TAGGED;
        } else if (caller_immutable && info.immutable_schema_gate_open != 0U) {
            info.mode = UASSET_STRUCT_SERIALIZATION_BINARY;
            info.schema_required = 1U;
            info.selected_from_caller_schema = 1U;
        } else {
            info.mode = UASSET_STRUCT_SERIALIZATION_UNKNOWN;
            info.schema_required = 1U;
        }
    } else if (!tag.has_binary_or_native_serialize) {
        info.mode = UASSET_STRUCT_SERIALIZATION_TAGGED;
    } else if (info.known_native_serializer != 0U) {
        info.mode = UASSET_STRUCT_SERIALIZATION_NATIVE;
    } else if (caller_immutable && info.immutable_schema_gate_open != 0U) {
        info.mode = UASSET_STRUCT_SERIALIZATION_BINARY;
        info.schema_required = 1U;
        info.selected_from_caller_schema = 1U;
    } else {
        info.mode = UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY;
        info.schema_required = 1U;
    }

    *out = info;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_classify_struct_property(const uasset_package* package,
                                                      const uasset_tagged_stream_range* range,
                                                      uint32_t property_ordinal,
                                                      uint8_t caller_declares_immutable_schema,
                                                      uasset_struct_serialization_info* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            return classify_impl(package->package, *range, property_ordinal,
                                 caller_declares_immutable_schema != 0U, out, error);
        },
        GSection, "Unexpected struct serialization classification failure");
}
