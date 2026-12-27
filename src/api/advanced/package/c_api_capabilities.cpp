// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/capabilities.h>

#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/property_values.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "capabilities";
constexpr std::uint32_t GSchemaMaxNodes = 65536U;

} // namespace

uint32_t uasset_abi_version(void) {
    return UASSET_ABI_VERSION;
}

const char* uasset_abi_version_string(void) {
    return "1";
}

uasset_status uasset_library_get_capabilities(uasset_capabilities* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Capabilities output is required", GSection);
            }
            const ParseLimits defaults{};
            uasset_capabilities result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.abi_version = UASSET_ABI_VERSION;
            result.file_format_version = UASSET_PACKAGE_INFO_VERSION;
            result.min_file_version_ue4 = libuasset::kOldestLoadableUE4Version;
            result.max_file_version_ue4 = libuasset::kMaxSupportedUE4Version;
            result.min_file_version_ue5 = 0;
            result.max_file_version_ue5 = libuasset::kMaxSupportedUE5Version;
            result.max_licensee_version = libuasset::kMaxSupportedLicenseeVersion;
            result.max_string_characters =
                static_cast<std::uint32_t>(defaults.max_string_characters);
            result.max_type_tree_nodes = static_cast<std::uint32_t>(defaults.max_type_tree_nodes);
            result.max_nesting_depth = static_cast<std::uint32_t>(defaults.max_nesting_depth);
            result.max_property_tags = static_cast<std::uint32_t>(defaults.max_property_tags);
            result.max_container_elements =
                static_cast<std::uint32_t>(defaults.max_container_elements);
            result.max_property_value_bytes = static_cast<std::uint32_t>(libuasset::GValueMaxBytes);
            result.max_property_nodes = static_cast<std::uint32_t>(defaults.max_value_nodes);
            result.max_schema_nodes = GSchemaMaxNodes;
            result.max_name_characters = static_cast<std::uint32_t>(defaults.max_name_characters);
            result.max_section_entries = static_cast<std::uint32_t>(defaults.max_section_entries);
            result.max_metadata_entries = static_cast<std::uint32_t>(defaults.max_metadata_entries);
            result.max_property_depth = static_cast<std::uint32_t>(defaults.max_value_depth);

            result.package_features =
                UASSET_CAP_PACKAGE_OPEN_MEMORY | UASSET_CAP_PACKAGE_OPEN_FILE |
                UASSET_CAP_PACKAGE_OPEN_STREAM | UASSET_CAP_PACKAGE_WRITE_MEMORY |
                UASSET_CAP_PACKAGE_WRITE_FILE | UASSET_CAP_PACKAGE_WRITE_STREAM |
                UASSET_CAP_PACKAGE_SAVED_HASH_VERIFY | UASSET_CAP_PACKAGE_PRIMARY_SPOT_AUTHORING |
                UASSET_CAP_PACKAGE_CUSTOM_VERSION_DECLARE | UASSET_CAP_PACKAGE_RAW_EXPORT_REPLACE |
                UASSET_CAP_PACKAGE_CONFIGURABLE_LIMITS | UASSET_CAP_PACKAGE_ORIGINAL_BYTES_VIEW |
                UASSET_CAP_PACKAGE_TAGGED_STRUCT_AUTHORING |
                UASSET_CAP_PACKAGE_PROVED_EXPORT_DISPLACEMENT |
                UASSET_CAP_PACKAGE_DEPENDENCY_AGGREGATION |
                UASSET_CAP_PACKAGE_CUSTOM_VERSION_REGISTER |
                UASSET_CAP_PACKAGE_ENGINE_VERSION_COMPATIBILITY | UASSET_CAP_PACKAGE_PATH_EQUALITY |
                UASSET_CAP_PACKAGE_TRAILER_PAYLOAD_CLASSIFICATION |
                UASSET_CAP_PACKAGE_BULK_RECORD_VALIDATION |
                UASSET_CAP_PACKAGE_EDITOR_BULK_CLASSIFICATION |
                UASSET_CAP_PACKAGE_WORLD_NATIVE_DECODE | UASSET_CAP_PACKAGE_WORLD_PARTITION_DECODE |
                UASSET_CAP_PACKAGE_WORLD_COMPOSITION_DECODE | UASSET_CAP_PACKAGE_ASSET_TYPE_DECODE |
                UASSET_CAP_PACKAGE_OBJECT_PAYLOAD_DECODE | UASSET_CAP_PACKAGE_OBJECT_GRAPH |
                UASSET_CAP_PACKAGE_SCHEMA_REGISTRY | UASSET_CAP_PACKAGE_SCHEMA_PROPERTY_MATCH |
                UASSET_CAP_PACKAGE_MAPPED_FILE_INPUT |
                UASSET_CAP_PACKAGE_UNKNOWN_RANGE_DESCRIPTORS | UASSET_CAP_PACKAGE_ERROR_SEVERITY |
                UASSET_CAP_PACKAGE_PROPERTY_LOOKUP | UASSET_CAP_PACKAGE_ENUM_OBJECT_REFLECTION |
                UASSET_CAP_PACKAGE_CLASS_SCHEMA_LAYOUTS |
                UASSET_CAP_PACKAGE_PROPERTY_DELTA_DEFAULTS |
                UASSET_CAP_PACKAGE_NATIVE_OBJECT_REGISTRY |
                UASSET_CAP_PACKAGE_LAZY_GUID_REMAP_CLASSIFY |
                UASSET_CAP_PACKAGE_WORLD_PARTITION_NATIVE | UASSET_CAP_PACKAGE_OFPA_VALIDATION |
                UASSET_CAP_PACKAGE_ASSET_TAGGED_LOOKUP |
                UASSET_CAP_PACKAGE_BULK_PLACEMENT_VALIDATION |
                UASSET_CAP_PACKAGE_LOCAL_BULK_PAYLOAD | UASSET_CAP_PACKAGE_METADATA_STRING_VIEWS |
                UASSET_CAP_PACKAGE_SECTION_INSPECTION | UASSET_CAP_PACKAGE_ALIGNMENT_INSPECTION |
                UASSET_CAP_PACKAGE_SEMANTIC_CONSISTENCY | UASSET_CAP_PACKAGE_DEPENDENCY_VALIDATION |
                UASSET_CAP_PACKAGE_VALIDATION_LAYERS |
                UASSET_CAP_PACKAGE_WORLD_OWNERSHIP_VALIDATION |
                UASSET_CAP_PACKAGE_DATA_TABLE_INSPECTION | UASSET_CAP_PACKAGE_SUMMARY_METADATA |
                UASSET_CAP_PACKAGE_EXPORT_PREFIX_DETECTION |
                UASSET_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS |
                UASSET_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY |
                UASSET_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION |
                UASSET_CAP_PACKAGE_EDITOR_BULK_VALIDATION |
                UASSET_CAP_PACKAGE_VALIDATION_SAVED_HASH |
                UASSET_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS |
                UASSET_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION |
                UASSET_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION |
                UASSET_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT |
                UASSET_CAP_PACKAGE_VALIDATION_MODES | UASSET_CAP_PACKAGE_WORLD_VALIDATION;
            result.section_features =
                UASSET_CAP_SECTION_NAMES | UASSET_CAP_SECTION_IMPORTS | UASSET_CAP_SECTION_EXPORTS |
                UASSET_CAP_SECTION_SOFT_OBJECT_PATHS | UASSET_CAP_SECTION_GATHERABLE_TEXT |
                UASSET_CAP_SECTION_PACKAGE_METADATA | UASSET_CAP_SECTION_DEPENDS |
                UASSET_CAP_SECTION_SOFT_PACKAGE_REFS | UASSET_CAP_SECTION_SEARCHABLE_NAMES |
                UASSET_CAP_SECTION_THUMBNAILS | UASSET_CAP_SECTION_ASSET_REGISTRY |
                UASSET_CAP_SECTION_WORLD_TILE_INFO | UASSET_CAP_SECTION_IMPORT_TYPE_HIERARCHIES |
                UASSET_CAP_SECTION_PRELOAD_DEPENDENCIES | UASSET_CAP_SECTION_OFFSET_TABLE |
                UASSET_CAP_SECTION_TRAILER_V1 | UASSET_CAP_SECTION_TRAILER_V2 |
                UASSET_CAP_SECTION_THUMBNAIL_PAYLOAD_VIEW |
                UASSET_CAP_SECTION_TRAILER_PAYLOAD_VIEW |
                UASSET_CAP_SECTION_TRAILER_COMPRESSED_VALIDATION |
                UASSET_CAP_SECTION_TRAILER_PAYLOAD_ENTRY |
                UASSET_CAP_SECTION_TRAILER_PAYLOAD_VALIDATION |
                UASSET_CAP_SECTION_COMPRESSED_BLOCK_VALIDATION;
            result.property_type_features =
                UASSET_CAP_PROPERTY_SCALARS | UASSET_CAP_PROPERTY_BOOL |
                UASSET_CAP_PROPERTY_BYTE_ENUM | UASSET_CAP_PROPERTY_NAME |
                UASSET_CAP_PROPERTY_FSTRING | UASSET_CAP_PROPERTY_COMPACT_STRINGS |
                UASSET_CAP_PROPERTY_TEXT | UASSET_CAP_PROPERTY_OBJECT_REFERENCES |
                UASSET_CAP_PROPERTY_WEAK_LAZY_INTERFACE | UASSET_CAP_PROPERTY_SOFT_PATHS |
                UASSET_CAP_PROPERTY_DELEGATES | UASSET_CAP_PROPERTY_FIELD_PATH |
                UASSET_CAP_PROPERTY_STRUCTS | UASSET_CAP_PROPERTY_ARRAY | UASSET_CAP_PROPERTY_SET |
                UASSET_CAP_PROPERTY_MAP | UASSET_CAP_PROPERTY_OPTIONAL |
                UASSET_CAP_PROPERTY_LEGACY_TAGS | UASSET_CAP_PROPERTY_OVERRIDE_RECORDS |
                UASSET_CAP_PROPERTY_UNKNOWN_PRESERVATION |
                UASSET_CAP_PROPERTY_TEXT_FORMATTING_OPTIONS | UASSET_CAP_PROPERTY_DELEGATE_FORMATS |
                UASSET_CAP_PROPERTY_FIELD_PATH_OWNER_GATE |
                UASSET_CAP_PROPERTY_HISTORICAL_REFERENCE_TAGS |
                UASSET_CAP_PROPERTY_VALUE_CONVERSION |
                UASSET_CAP_PROPERTY_ENUM_TYPE_TREE_VALIDATION |
                UASSET_CAP_PROPERTY_STRUCT_IDENTITY | UASSET_CAP_PROPERTY_SNAPSHOT_DIAGNOSTICS |
                UASSET_CAP_PROPERTY_LIST_DIAGNOSTICS | UASSET_CAP_PROPERTY_FTEXT_CALLER_HOOKS |
                UASSET_CAP_PROPERTY_DELEGATE_PAYLOAD_HOOKS |
                UASSET_CAP_PROPERTY_SEMANTIC_DUPLICATE_WARNINGS |
                UASSET_CAP_PROPERTY_ENUM_MEMBER_RESOLUTION |
                UASSET_CAP_PROPERTY_STRUCT_IDENTITY_MAPPING |
                UASSET_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS |
                UASSET_CAP_PROPERTY_ENUM_VALUE_RESOLUTION |
                UASSET_CAP_PROPERTY_MULTICAST_COMPACTION |
                UASSET_CAP_PROPERTY_ARRAY_INDEX_VALIDATION |
                UASSET_CAP_PROPERTY_EXPECTED_STRUCT_GUID | UASSET_CAP_PROPERTY_LWC_VALUE_WIDENING;
            result.struct_features =
                UASSET_CAP_STRUCT_NATIVE_MATH | UASSET_CAP_STRUCT_NATIVE_GEOMETRY |
                UASSET_CAP_STRUCT_NATIVE_CORE | UASSET_CAP_STRUCT_TAGGED_STREAM |
                UASSET_CAP_STRUCT_LWC_VARIANTS | UASSET_CAP_STRUCT_SCHEMA_LIST |
                UASSET_CAP_STRUCT_NATIVE_OBJECT_FIELDS | UASSET_CAP_STRUCT_BLUEPRINT_PIN_TYPE |
                UASSET_CAP_STRUCT_COMPRESSED_BUFFER | UASSET_CAP_STRUCT_BULK_RECORD |
                UASSET_CAP_STRUCT_NATIVE_EXTRA | UASSET_CAP_STRUCT_FTEXT_RECORDS |
                UASSET_CAP_STRUCT_REFERENCE_VALUES | UASSET_CAP_STRUCT_DELEGATE_RECORDS |
                UASSET_CAP_STRUCT_FIELD_PATH_RECORDS | UASSET_CAP_STRUCT_WORLD_LEVELS |
                UASSET_CAP_STRUCT_WORLD_PARTITION | UASSET_CAP_STRUCT_WORLD_COMPOSITION |
                UASSET_CAP_STRUCT_ASSET_TYPES | UASSET_CAP_STRUCT_BULK_EDITOR |
                UASSET_CAP_STRUCT_OBJECT_PAYLOAD | UASSET_CAP_STRUCT_OBJECT_GRAPH |
                UASSET_CAP_STRUCT_SCHEMA_REGISTRY | UASSET_CAP_STRUCT_COMPRESSED_BLOCK_TABLE |
                UASSET_CAP_STRUCT_IMMUTABLE_SCHEMA_DECODE | UASSET_CAP_STRUCT_BLUEPRINT_OBJECTS |
                UASSET_CAP_STRUCT_BLUEPRINT_GRAPH_VALIDATION |
                UASSET_CAP_STRUCT_BLUEPRINT_VARIANTS | UASSET_CAP_STRUCT_KISMET_FRAMING |
                UASSET_CAP_STRUCT_WORLD_PARTITION_NATIVE | UASSET_CAP_STRUCT_WORLD_PARTITION_OFPA |
                UASSET_CAP_STRUCT_ASSET_PREFIX_FIELDS | UASSET_CAP_STRUCT_CLASS_SCHEMA_LAYOUTS |
                UASSET_CAP_STRUCT_FRAME_TIMING | UASSET_CAP_STRUCT_STRING_WIRE_VALIDATION |
                UASSET_CAP_STRUCT_BINARY_PRIMITIVES | UASSET_CAP_STRUCT_ASSET_EXTENSION_READERS |
                UASSET_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS |
                UASSET_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS |
                UASSET_CAP_STRUCT_WORLD_ACTOR_MEMBERS | UASSET_CAP_STRUCT_TAGGED_STOCK_STRUCT |
                UASSET_CAP_STRUCT_TAGGED_NATIVE_EXTENDED |
                UASSET_CAP_STRUCT_ACTOR_PACKAGING_SCHEME |
                UASSET_CAP_STRUCT_LEVEL_INSTANCE_IDENTITY |
                UASSET_CAP_STRUCT_LEVEL_INSTANCE_VALIDATION |
                UASSET_CAP_STRUCT_WORLD_COMPOSITION_VALIDATION |
                UASSET_CAP_STRUCT_WORLD_RUNTIME_CELL_PROPERTIES |
                UASSET_CAP_STRUCT_WORLD_SPATIAL_HASH_CONFIG |
                UASSET_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT |
                UASSET_CAP_STRUCT_WORLD_PARTITION_REFLECTED |
                UASSET_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY |
                UASSET_CAP_STRUCT_RESOLVED_CLASS_SCHEMA |
                UASSET_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION;
            *out = result;
            if (error != nullptr) {
                uasset_error_clear(error);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected capability query failure");
}
