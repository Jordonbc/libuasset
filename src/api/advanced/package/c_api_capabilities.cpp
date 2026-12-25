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

uint32_t lu_abi_version(void) {
    return LU_ABI_VERSION;
}

const char* lu_abi_version_string(void) {
    return "1";
}

lu_status lu_library_get_capabilities(lu_capabilities* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Capabilities output is required", GSection);
            }
            const ParseLimits defaults{};
            lu_capabilities result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.abi_version = LU_ABI_VERSION;
            result.file_format_version = LU_PACKAGE_INFO_VERSION;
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
                LU_CAP_PACKAGE_OPEN_MEMORY | LU_CAP_PACKAGE_OPEN_FILE | LU_CAP_PACKAGE_OPEN_STREAM |
                LU_CAP_PACKAGE_WRITE_MEMORY | LU_CAP_PACKAGE_WRITE_FILE |
                LU_CAP_PACKAGE_WRITE_STREAM | LU_CAP_PACKAGE_SAVED_HASH_VERIFY |
                LU_CAP_PACKAGE_PRIMARY_SPOT_AUTHORING | LU_CAP_PACKAGE_CUSTOM_VERSION_DECLARE |
                LU_CAP_PACKAGE_RAW_EXPORT_REPLACE | LU_CAP_PACKAGE_CONFIGURABLE_LIMITS |
                LU_CAP_PACKAGE_ORIGINAL_BYTES_VIEW | LU_CAP_PACKAGE_TAGGED_STRUCT_AUTHORING |
                LU_CAP_PACKAGE_PROVED_EXPORT_DISPLACEMENT | LU_CAP_PACKAGE_DEPENDENCY_AGGREGATION |
                LU_CAP_PACKAGE_CUSTOM_VERSION_REGISTER |
                LU_CAP_PACKAGE_ENGINE_VERSION_COMPATIBILITY | LU_CAP_PACKAGE_PATH_EQUALITY |
                LU_CAP_PACKAGE_TRAILER_PAYLOAD_CLASSIFICATION |
                LU_CAP_PACKAGE_BULK_RECORD_VALIDATION | LU_CAP_PACKAGE_EDITOR_BULK_CLASSIFICATION |
                LU_CAP_PACKAGE_WORLD_NATIVE_DECODE | LU_CAP_PACKAGE_WORLD_PARTITION_DECODE |
                LU_CAP_PACKAGE_WORLD_COMPOSITION_DECODE | LU_CAP_PACKAGE_ASSET_TYPE_DECODE |
                LU_CAP_PACKAGE_OBJECT_PAYLOAD_DECODE | LU_CAP_PACKAGE_OBJECT_GRAPH |
                LU_CAP_PACKAGE_SCHEMA_REGISTRY | LU_CAP_PACKAGE_SCHEMA_PROPERTY_MATCH |
                LU_CAP_PACKAGE_MAPPED_FILE_INPUT | LU_CAP_PACKAGE_UNKNOWN_RANGE_DESCRIPTORS |
                LU_CAP_PACKAGE_ERROR_SEVERITY | LU_CAP_PACKAGE_PROPERTY_LOOKUP |
                LU_CAP_PACKAGE_ENUM_OBJECT_REFLECTION | LU_CAP_PACKAGE_CLASS_SCHEMA_LAYOUTS |
                LU_CAP_PACKAGE_PROPERTY_DELTA_DEFAULTS | LU_CAP_PACKAGE_NATIVE_OBJECT_REGISTRY |
                LU_CAP_PACKAGE_LAZY_GUID_REMAP_CLASSIFY | LU_CAP_PACKAGE_WORLD_PARTITION_NATIVE |
                LU_CAP_PACKAGE_OFPA_VALIDATION | LU_CAP_PACKAGE_ASSET_TAGGED_LOOKUP |
                LU_CAP_PACKAGE_BULK_PLACEMENT_VALIDATION | LU_CAP_PACKAGE_LOCAL_BULK_PAYLOAD |
                LU_CAP_PACKAGE_METADATA_STRING_VIEWS | LU_CAP_PACKAGE_SECTION_INSPECTION |
                LU_CAP_PACKAGE_ALIGNMENT_INSPECTION | LU_CAP_PACKAGE_SEMANTIC_CONSISTENCY |
                LU_CAP_PACKAGE_DEPENDENCY_VALIDATION | LU_CAP_PACKAGE_VALIDATION_LAYERS |
                LU_CAP_PACKAGE_WORLD_OWNERSHIP_VALIDATION | LU_CAP_PACKAGE_DATA_TABLE_INSPECTION |
                LU_CAP_PACKAGE_SUMMARY_METADATA | LU_CAP_PACKAGE_EXPORT_PREFIX_DETECTION |
                LU_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS |
                LU_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY |
                LU_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION |
                LU_CAP_PACKAGE_EDITOR_BULK_VALIDATION | LU_CAP_PACKAGE_VALIDATION_SAVED_HASH |
                LU_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS |
                LU_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION |
                LU_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION |
                LU_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT | LU_CAP_PACKAGE_VALIDATION_MODES |
                LU_CAP_PACKAGE_WORLD_VALIDATION;
            result.section_features =
                LU_CAP_SECTION_NAMES | LU_CAP_SECTION_IMPORTS | LU_CAP_SECTION_EXPORTS |
                LU_CAP_SECTION_SOFT_OBJECT_PATHS | LU_CAP_SECTION_GATHERABLE_TEXT |
                LU_CAP_SECTION_PACKAGE_METADATA | LU_CAP_SECTION_DEPENDS |
                LU_CAP_SECTION_SOFT_PACKAGE_REFS | LU_CAP_SECTION_SEARCHABLE_NAMES |
                LU_CAP_SECTION_THUMBNAILS | LU_CAP_SECTION_ASSET_REGISTRY |
                LU_CAP_SECTION_WORLD_TILE_INFO | LU_CAP_SECTION_IMPORT_TYPE_HIERARCHIES |
                LU_CAP_SECTION_PRELOAD_DEPENDENCIES | LU_CAP_SECTION_OFFSET_TABLE |
                LU_CAP_SECTION_TRAILER_V1 | LU_CAP_SECTION_TRAILER_V2 |
                LU_CAP_SECTION_THUMBNAIL_PAYLOAD_VIEW | LU_CAP_SECTION_TRAILER_PAYLOAD_VIEW |
                LU_CAP_SECTION_TRAILER_COMPRESSED_VALIDATION |
                LU_CAP_SECTION_TRAILER_PAYLOAD_ENTRY | LU_CAP_SECTION_TRAILER_PAYLOAD_VALIDATION |
                LU_CAP_SECTION_COMPRESSED_BLOCK_VALIDATION;
            result.property_type_features =
                LU_CAP_PROPERTY_SCALARS | LU_CAP_PROPERTY_BOOL | LU_CAP_PROPERTY_BYTE_ENUM |
                LU_CAP_PROPERTY_NAME | LU_CAP_PROPERTY_FSTRING | LU_CAP_PROPERTY_COMPACT_STRINGS |
                LU_CAP_PROPERTY_TEXT | LU_CAP_PROPERTY_OBJECT_REFERENCES |
                LU_CAP_PROPERTY_WEAK_LAZY_INTERFACE | LU_CAP_PROPERTY_SOFT_PATHS |
                LU_CAP_PROPERTY_DELEGATES | LU_CAP_PROPERTY_FIELD_PATH | LU_CAP_PROPERTY_STRUCTS |
                LU_CAP_PROPERTY_ARRAY | LU_CAP_PROPERTY_SET | LU_CAP_PROPERTY_MAP |
                LU_CAP_PROPERTY_OPTIONAL | LU_CAP_PROPERTY_LEGACY_TAGS |
                LU_CAP_PROPERTY_OVERRIDE_RECORDS | LU_CAP_PROPERTY_UNKNOWN_PRESERVATION |
                LU_CAP_PROPERTY_TEXT_FORMATTING_OPTIONS | LU_CAP_PROPERTY_DELEGATE_FORMATS |
                LU_CAP_PROPERTY_FIELD_PATH_OWNER_GATE | LU_CAP_PROPERTY_HISTORICAL_REFERENCE_TAGS |
                LU_CAP_PROPERTY_VALUE_CONVERSION | LU_CAP_PROPERTY_ENUM_TYPE_TREE_VALIDATION |
                LU_CAP_PROPERTY_STRUCT_IDENTITY | LU_CAP_PROPERTY_SNAPSHOT_DIAGNOSTICS |
                LU_CAP_PROPERTY_LIST_DIAGNOSTICS | LU_CAP_PROPERTY_FTEXT_CALLER_HOOKS |
                LU_CAP_PROPERTY_DELEGATE_PAYLOAD_HOOKS |
                LU_CAP_PROPERTY_SEMANTIC_DUPLICATE_WARNINGS |
                LU_CAP_PROPERTY_ENUM_MEMBER_RESOLUTION | LU_CAP_PROPERTY_STRUCT_IDENTITY_MAPPING |
                LU_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS |
                LU_CAP_PROPERTY_ENUM_VALUE_RESOLUTION | LU_CAP_PROPERTY_MULTICAST_COMPACTION |
                LU_CAP_PROPERTY_ARRAY_INDEX_VALIDATION | LU_CAP_PROPERTY_EXPECTED_STRUCT_GUID |
                LU_CAP_PROPERTY_LWC_VALUE_WIDENING;
            result.struct_features =
                LU_CAP_STRUCT_NATIVE_MATH | LU_CAP_STRUCT_NATIVE_GEOMETRY |
                LU_CAP_STRUCT_NATIVE_CORE | LU_CAP_STRUCT_TAGGED_STREAM |
                LU_CAP_STRUCT_LWC_VARIANTS | LU_CAP_STRUCT_SCHEMA_LIST |
                LU_CAP_STRUCT_NATIVE_OBJECT_FIELDS | LU_CAP_STRUCT_BLUEPRINT_PIN_TYPE |
                LU_CAP_STRUCT_COMPRESSED_BUFFER | LU_CAP_STRUCT_BULK_RECORD |
                LU_CAP_STRUCT_NATIVE_EXTRA | LU_CAP_STRUCT_FTEXT_RECORDS |
                LU_CAP_STRUCT_REFERENCE_VALUES | LU_CAP_STRUCT_DELEGATE_RECORDS |
                LU_CAP_STRUCT_FIELD_PATH_RECORDS | LU_CAP_STRUCT_WORLD_LEVELS |
                LU_CAP_STRUCT_WORLD_PARTITION | LU_CAP_STRUCT_WORLD_COMPOSITION |
                LU_CAP_STRUCT_ASSET_TYPES | LU_CAP_STRUCT_BULK_EDITOR |
                LU_CAP_STRUCT_OBJECT_PAYLOAD | LU_CAP_STRUCT_OBJECT_GRAPH |
                LU_CAP_STRUCT_SCHEMA_REGISTRY | LU_CAP_STRUCT_COMPRESSED_BLOCK_TABLE |
                LU_CAP_STRUCT_IMMUTABLE_SCHEMA_DECODE | LU_CAP_STRUCT_BLUEPRINT_OBJECTS |
                LU_CAP_STRUCT_BLUEPRINT_GRAPH_VALIDATION | LU_CAP_STRUCT_BLUEPRINT_VARIANTS |
                LU_CAP_STRUCT_KISMET_FRAMING | LU_CAP_STRUCT_WORLD_PARTITION_NATIVE |
                LU_CAP_STRUCT_WORLD_PARTITION_OFPA | LU_CAP_STRUCT_ASSET_PREFIX_FIELDS |
                LU_CAP_STRUCT_CLASS_SCHEMA_LAYOUTS | LU_CAP_STRUCT_FRAME_TIMING |
                LU_CAP_STRUCT_STRING_WIRE_VALIDATION | LU_CAP_STRUCT_BINARY_PRIMITIVES |
                LU_CAP_STRUCT_ASSET_EXTENSION_READERS | LU_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS |
                LU_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS | LU_CAP_STRUCT_WORLD_ACTOR_MEMBERS |
                LU_CAP_STRUCT_TAGGED_STOCK_STRUCT | LU_CAP_STRUCT_TAGGED_NATIVE_EXTENDED |
                LU_CAP_STRUCT_ACTOR_PACKAGING_SCHEME | LU_CAP_STRUCT_LEVEL_INSTANCE_IDENTITY |
                LU_CAP_STRUCT_LEVEL_INSTANCE_VALIDATION |
                LU_CAP_STRUCT_WORLD_COMPOSITION_VALIDATION |
                LU_CAP_STRUCT_WORLD_RUNTIME_CELL_PROPERTIES |
                LU_CAP_STRUCT_WORLD_SPATIAL_HASH_CONFIG | LU_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT |
                LU_CAP_STRUCT_WORLD_PARTITION_REFLECTED |
                LU_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY |
                LU_CAP_STRUCT_RESOLVED_CLASS_SCHEMA | LU_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION;
            *out = result;
            if (error != nullptr) {
                lu_error_clear(error);
            }
            return LU_OK;
        },
        GSection, "Unexpected capability query failure");
}
