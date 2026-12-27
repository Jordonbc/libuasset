// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/texture_readers.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/texture_native.h"
#include "package/bulk_data.h"
#include "package/editor_bulk_data.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::EditorBulkBranch;
using libuasset::EditorBulkPlacement;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for dedicated texture readers. */
constexpr const char* kTextureSection = "texture-readers";
/** FEditorBulkData prefix size when OffsetInFile is present (48 + 8). */
constexpr std::uint64_t kEditorBulkOffsetPrefixBytes = 56U;
/** Trailer lookup index reported when no entry matched or none was attempted. */
constexpr std::int64_t kNoTrailerEntryIndex = -1;
/** Tagged property name holding editor-only FTextureSource source data. */
constexpr const char* kSourcePropertyName = "Source";
/** Tagged root type required for an FTextureSource struct property. */
constexpr const char* kStructPropertyTypeName = "StructProperty";
/** Accepted serialized struct FName spellings for FTextureSource. */
constexpr const char* kTextureSourceStructName = "FTextureSource";
constexpr const char* kTextureSourceStructNameShort = "TextureSource";
/** Documented texture import metadata property name. */
constexpr const char* kAssetImportDataPropertyName = "AssetImportData";
/** Documented texture lighting GUID property name. */
constexpr const char* kLightingGuidPropertyName = "LightingGuid";

/** True when a name reference resolves to one of the texture source struct names. */
bool is_texture_source_struct_name(const libuasset::Package& package,
                                   const libuasset::NameRef& reference) {
    const ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return false;
    }
    return *resolved == kTextureSourceStructName || *resolved == kTextureSourceStructNameShort;
}

/** Extracts the struct type FName reference from a tagged StructProperty. */
bool tagged_struct_name_reference(const uasset_tagged_property_list* list, std::uint32_t ordinal,
                                  const uasset_tagged_property_info& info,
                                  libuasset::NameRef& out) {
    if (info.modern != 0U) {
        if (uasset_tagged_property_list_type_node_count(list, ordinal) < 2U) {
            return false;
        }
        uasset_tagged_type_node_info node;
        std::memset(&node, 0, sizeof(node));
        if (uasset_tagged_property_list_get_type_node(list, ordinal, 1U, &node, nullptr) !=
            UASSET_OK) {
            return false;
        }
        out = libuasset::NameRef{node.name.index, node.name.number};
        return true;
    }
    if (info.has_legacy_struct_name == 0U) {
        return false;
    }
    out = libuasset::NameRef{info.legacy_struct_name.index, info.legacy_struct_name.number};
    return true;
}

/** True when a tagged property is the documented StructProperty FTextureSource schema. */
bool is_texture_source_schema(const libuasset::Package& package,
                              const uasset_tagged_property_list* list, std::uint32_t ordinal,
                              const uasset_tagged_property_info& info) {
    const ValueResult<std::string> root = libuasset::resolve_name_ref(
        package, libuasset::NameRef{info.root_type.index, info.root_type.number});
    if (!root || *root != kStructPropertyTypeName) {
        return false;
    }
    libuasset::NameRef struct_name{0, 0};
    if (!tagged_struct_name_reference(list, ordinal, info, struct_name)) {
        return false;
    }
    return is_texture_source_struct_name(package, struct_name);
}

/** True when a classified placement is a documented, structurally valid branch. */
bool editor_bulk_placement_is_valid(const EditorBulkPlacement& placement) noexcept {
    if (placement.branch == EditorBulkBranch::unknown ||
        placement.conflicting_trailer_virtualized) {
        return false;
    }
    const bool legacy_reference =
        (placement.flags & libuasset::editor_bulk_flags::kReferencesLegacyFile) != 0U;
    const bool legacy_compressed =
        (placement.flags & libuasset::editor_bulk_flags::kLegacyFileIsCompressed) != 0U;
    if (legacy_compressed && !legacy_reference) {
        return false;
    }
    const std::uint32_t sidecar = libuasset::editor_bulk_flags::kHasPayloadSidecarFile;
    const std::uint32_t conflicting_sidecar =
        libuasset::editor_bulk_flags::kStoredInPackageTrailer |
        libuasset::editor_bulk_flags::kIsVirtualized | libuasset::editor_bulk_flags::kIsCooked;
    return (placement.flags & sidecar) == 0U || (placement.flags & conflicting_sidecar) == 0U;
}

/** Computes the absolute stream position immediately after a Source bulk prefix. */
std::uint64_t source_bulk_stream_position(const libuasset::ExportEntry& entry,
                                          std::uint64_t source_value_offset) noexcept {
    std::uint64_t prefix_start = source_value_offset;
    if (entry.serial_offset >= 0) {
        const std::uint64_t serial_offset = static_cast<std::uint64_t>(entry.serial_offset);
        if (serial_offset <= std::numeric_limits<std::uint64_t>::max() - source_value_offset) {
            prefix_start = serial_offset + source_value_offset;
        }
    }
    if (prefix_start <= std::numeric_limits<std::uint64_t>::max() - kEditorBulkOffsetPrefixBytes) {
        return prefix_start + kEditorBulkOffsetPrefixBytes;
    }
    return prefix_start;
}

} // namespace

uasset_status uasset_texture_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                           uasset_texture_native_info* out, size_t* out_consumed,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", kTextureSection);
            }
            const std::span<const std::uint8_t> bytes =
                size != 0U ? std::span<const std::uint8_t>(data, size)
                           : std::span<const std::uint8_t>{};
            ValueResult<libuasset::TextureNativePrefix> decoded =
                libuasset::decode_texture_native_prefix(swapped != 0U, bytes);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_texture_native_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.global_strip_flags = decoded->strip.global_flags;
            result.class_strip_flags = decoded->strip.class_flags;
            result.editor_only_strip_flag = decoded->strip.editor_only;
            result.audio_visual_strip_flag = decoded->strip.audio_visual;
            result.needed_for_cooking_strip_flag = decoded->strip.needed_for_cooking;
            result.unknown_global_bits = decoded->strip.unknown_global;
            result.has_unknown_global_bits = decoded->strip.has_unknown_global;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            result.opaque_tail_size = decoded->opaque_tail_size;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        kTextureSection, "Unexpected texture prefix decode failure");
}

uasset_status uasset_texture2d_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t exposed_to_cooked_path,
                                             uasset_texture2d_native_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", kTextureSection);
            }
            const std::span<const std::uint8_t> bytes =
                size != 0U ? std::span<const std::uint8_t>(data, size)
                           : std::span<const std::uint8_t>{};
            ValueResult<libuasset::Texture2DNativePrefix> decoded =
                libuasset::decode_texture2d_native_prefix(swapped != 0U, bytes,
                                                          exposed_to_cooked_path != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_texture2d_native_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.global_strip_flags = decoded->strip.global_flags;
            result.class_strip_flags = decoded->strip.class_flags;
            result.editor_only_strip_flag = decoded->strip.editor_only;
            result.audio_visual_strip_flag = decoded->strip.audio_visual;
            result.needed_for_cooking_strip_flag = decoded->strip.needed_for_cooking;
            result.unknown_global_bits = decoded->strip.unknown_global;
            result.has_unknown_global_bits = decoded->strip.has_unknown_global;
            result.b_cooked = decoded->b_cooked;
            result.has_cooked_branch = decoded->has_cooked_branch;
            result.has_serialize_mip_data = decoded->has_serialize_mip_data;
            result.serialize_mip_data = decoded->serialize_mip_data;
            result.cooked_platform_block_offset = decoded->cooked_platform_block_offset;
            result.cooked_platform_block_size = decoded->cooked_platform_block_size;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            result.opaque_tail_size = decoded->opaque_tail_size;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        kTextureSection, "Unexpected texture2d prefix decode failure");
}

uasset_status uasset_texture2d_native_validate_uncooked(const uasset_texture2d_native_info* info,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Texture2D info is required", kTextureSection);
            }
            libuasset::Texture2DNativePrefix decoded;
            decoded.b_cooked = info->b_cooked;
            decoded.has_cooked_branch = info->has_cooked_branch;
            const libuasset::Status uncooked = libuasset::validate_texture2d_uncooked(decoded);
            if (!uncooked) {
                return set_error(error, uncooked.error());
            }
            return UASSET_OK;
        },
        kTextureSection, "Unexpected texture2d uncooked validation failure");
}

uasset_status uasset_package_inspect_texture_export(const uasset_package* package,
                                                    uint32_t export_index,
                                                    uint8_t exposed_to_cooked_path,
                                                    uasset_texture_export_inspection* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", kTextureSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", kTextureSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (classification.family != UASSET_ASSET_FAMILY_TEXTURE &&
                classification.family != UASSET_ASSET_FAMILY_TEXTURE2D) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a documented UTexture/UTexture2D",
                                    kTextureSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", kTextureSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            bool source_present = false;
            bool source_bulk_schema = false;
            std::uint64_t source_value_offset = 0U;
            std::uint64_t source_value_size = 0U;
            bool asset_import_data_present = false;
            std::uint64_t asset_import_data_value_offset = 0U;
            std::uint64_t asset_import_data_value_size = 0U;
            bool lighting_guid_present = false;
            std::uint64_t lighting_guid_value_offset = 0U;
            std::uint64_t lighting_guid_value_size = 0U;
            const std::uint32_t property_count = uasset_tagged_property_list_count(list);
            for (std::uint32_t ordinal = 0U; ordinal < property_count; ++ordinal) {
                uasset_tagged_property_info info;
                std::memset(&info, 0, sizeof(info));
                const uasset_status property_status =
                    uasset_tagged_property_list_get(list, ordinal, &info, error);
                if (property_status != UASSET_OK) {
                    uasset_tagged_property_list_release(list);
                    return property_status;
                }
                const ValueResult<std::string> name = libuasset::resolve_name_ref(
                    source, libuasset::NameRef{info.name.index, info.name.number});
                if (!name) {
                    continue;
                }
                if (*name == kSourcePropertyName) {
                    source_present = true;
                    source_bulk_schema = is_texture_source_schema(source, list, ordinal, info);
                    if (info.has_value_bytes != 0U) {
                        source_value_offset = info.value_offset;
                        source_value_size = info.value_size;
                    }
                } else if (*name == kAssetImportDataPropertyName) {
                    asset_import_data_present = true;
                    if (info.has_value_bytes != 0U) {
                        asset_import_data_value_offset = info.value_offset;
                        asset_import_data_value_size = info.value_size;
                    }
                } else if (*name == kLightingGuidPropertyName) {
                    lighting_guid_present = true;
                    if (info.has_value_bytes != 0U) {
                        lighting_guid_value_offset = info.value_offset;
                        lighting_guid_value_size = info.value_size;
                    }
                }
            }
            uasset_tagged_property_list_release(list);
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Texture native tail offset exceeds export payload",
                                    kTextureSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            uasset_texture_export_inspection result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.source_bulk_trailer_entry_index = kNoTrailerEntryIndex;
            result.family = classification.family;
            result.has_property_frame = 1U;
            result.is_texture2d = classification.family == UASSET_ASSET_FAMILY_TEXTURE2D ? 1U : 0U;
            result.tagged_property_count = property_count;
            result.tagged_stream_offset = frame.stream.offset;
            result.tagged_stream_length = frame.stream.length;
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = static_cast<std::uint64_t>(tail.size());
            result.has_source_property = source_present ? 1U : 0U;
            result.has_asset_import_data_property = asset_import_data_present ? 1U : 0U;
            result.has_lighting_guid_property = lighting_guid_present ? 1U : 0U;
            result.source_value_offset = source_value_offset;
            result.source_value_size = source_value_size;
            result.asset_import_data_value_offset = asset_import_data_value_offset;
            result.asset_import_data_value_size = asset_import_data_value_size;
            result.lighting_guid_value_offset = lighting_guid_value_offset;
            result.lighting_guid_value_size = lighting_guid_value_size;
            if (source_bulk_schema && source_value_size != 0U &&
                source_value_offset <= payload.size() &&
                source_value_size <= payload.size() - source_value_offset) {
                const std::span<const std::uint8_t> source_span =
                    payload.subspan(static_cast<std::size_t>(source_value_offset),
                                    static_cast<std::size_t>(source_value_size));
                const std::uint64_t stream_position =
                    source_bulk_stream_position(entry, source_value_offset);
                EditorBulkPlacement placement;
                const ValueResult<std::size_t> classified = libuasset::classify_editor_bulk(
                    source_span, source.byte_swapped, stream_position, placement);
                if (classified && *classified == source_value_size &&
                    editor_bulk_placement_is_valid(placement)) {
                    result.has_source_bulk_prefix = 1U;
                    result.source_bulk_branch = static_cast<std::uint32_t>(placement.branch);
                    result.source_bulk_flags = placement.flags;
                    result.has_source_bulk_offset_in_file = placement.has_offset_in_file ? 1U : 0U;
                    result.source_bulk_offset_in_file = placement.offset_in_file;
                    result.source_bulk_payload_size = placement.payload_size;
                    result.source_bulk_requires_trailer_lookup =
                        placement.requires_trailer_lookup ? 1U : 0U;
                    std::memcpy(result.source_bulk_payload_content_id,
                                placement.payload_content_id.data(),
                                sizeof(result.source_bulk_payload_content_id));
                    if (placement.requires_trailer_lookup) {
                        std::uint8_t found = 0U;
                        std::uint32_t trailer_index = 0U;
                        const uasset_status lookup_status =
                            uasset_package_find_trailer_payload_by_id(
                                package, placement.payload_content_id.data(), &found,
                                &trailer_index, nullptr);
                        if (lookup_status == UASSET_OK && found != 0U) {
                            result.has_source_bulk_trailer_entry = 1U;
                            result.source_bulk_trailer_entry_index =
                                static_cast<std::int64_t>(trailer_index);
                        }
                    }
                }
            }
            if (result.is_texture2d != 0U) {
                ValueResult<libuasset::Texture2DNativePrefix> decoded =
                    libuasset::decode_texture2d_native_prefix(source.byte_swapped, tail,
                                                              exposed_to_cooked_path != 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                result.has_texture_prefix = 1U;
                result.global_strip_flags = decoded->strip.global_flags;
                result.class_strip_flags = decoded->strip.class_flags;
                result.editor_only_strip_flag = decoded->strip.editor_only;
                result.audio_visual_strip_flag = decoded->strip.audio_visual;
                result.needed_for_cooking_strip_flag = decoded->strip.needed_for_cooking;
                result.unknown_global_bits = decoded->strip.unknown_global;
                result.has_unknown_global_bits = decoded->strip.has_unknown_global;
                result.b_cooked = decoded->b_cooked;
                result.has_cooked_branch = decoded->has_cooked_branch;
                result.has_serialize_mip_data = decoded->has_serialize_mip_data;
                result.serialize_mip_data = decoded->serialize_mip_data;
                result.prefix_consumed_size = static_cast<std::uint64_t>(decoded->consumed);
                result.platform_block_offset =
                    frame.native_tail_offset + decoded->cooked_platform_block_offset;
                result.platform_block_size = decoded->cooked_platform_block_size;
                result.opaque_tail_offset = frame.native_tail_offset + decoded->opaque_tail_offset;
                result.opaque_tail_size = decoded->opaque_tail_size;
            } else {
                ValueResult<libuasset::TextureNativePrefix> decoded =
                    libuasset::decode_texture_native_prefix(source.byte_swapped, tail);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                result.has_texture_prefix = 1U;
                result.global_strip_flags = decoded->strip.global_flags;
                result.class_strip_flags = decoded->strip.class_flags;
                result.editor_only_strip_flag = decoded->strip.editor_only;
                result.audio_visual_strip_flag = decoded->strip.audio_visual;
                result.needed_for_cooking_strip_flag = decoded->strip.needed_for_cooking;
                result.unknown_global_bits = decoded->strip.unknown_global;
                result.has_unknown_global_bits = decoded->strip.has_unknown_global;
                result.prefix_consumed_size = static_cast<std::uint64_t>(decoded->consumed);
                result.opaque_tail_offset = frame.native_tail_offset + decoded->opaque_tail_offset;
                result.opaque_tail_size = decoded->opaque_tail_size;
            }
            result.has_opaque_native_tail = result.opaque_tail_size != 0U ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        kTextureSection, "Unexpected texture export inspection failure");
}
