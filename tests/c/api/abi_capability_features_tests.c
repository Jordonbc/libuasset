// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/capabilities.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

/** Verifies each required single-bit feature is present and unique within its mask. */
static void check_feature_bits(uint64_t features, const uint64_t* bits, size_t count,
                               const char* field_name) {
    for (size_t index = 0U; index < count; ++index) {
        const uint64_t bit = bits[index];
        if (bit == 0U || (bit & (bit - 1U)) != 0U) {
            fprintf(stderr, "%s entry %zu is not one nonzero feature bit\n", field_name, index);
            ++GFailures;
        } else if ((features & bit) != bit) {
            fprintf(stderr, "%s is missing feature bit %zu\n", field_name, index);
            ++GFailures;
        }
        for (size_t prior = 0U; prior < index; ++prior) {
            if (bit == bits[prior]) {
                fprintf(stderr, "%s duplicates feature bit %zu and %zu\n", field_name, prior,
                        index);
                ++GFailures;
            }
        }
    }
}

int main(void) {
    CHECK(UASSET_ABI_VERSION == 1U);
    CHECK(UASSET_PACKAGE_INFO_VERSION == 1U);

    CHECK(UASSET_CAP_PACKAGE_DATA_TABLE_INSPECTION == (1ULL << 50));
    CHECK(UASSET_CAP_PACKAGE_SUMMARY_METADATA == (1ULL << 51));
    CHECK(UASSET_CAP_PACKAGE_EXPORT_PREFIX_DETECTION == (1ULL << 52));
    CHECK(UASSET_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS == (1ULL << 53));
    CHECK(UASSET_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY == (1ULL << 54));
    CHECK(UASSET_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION == (1ULL << 55));
    CHECK(UASSET_CAP_PACKAGE_EDITOR_BULK_VALIDATION == (1ULL << 56));
    CHECK(UASSET_CAP_PACKAGE_VALIDATION_SAVED_HASH == (1ULL << 57));
    CHECK(UASSET_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS == (1ULL << 58));
    CHECK(UASSET_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION == (1ULL << 59));
    CHECK(UASSET_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION == (1ULL << 60));
    CHECK(UASSET_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT == (1ULL << 61));
    CHECK(UASSET_CAP_PACKAGE_VALIDATION_MODES == (1ULL << 62));
    CHECK(UASSET_CAP_PACKAGE_WORLD_VALIDATION == (1ULL << 63));
    CHECK(UASSET_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS == (1ULL << 37));
    CHECK(UASSET_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS == (1ULL << 38));
    CHECK(UASSET_CAP_STRUCT_WORLD_ACTOR_MEMBERS == (1ULL << 39));
    CHECK(UASSET_CAP_STRUCT_TAGGED_STOCK_STRUCT == (1ULL << 40));
    CHECK(UASSET_CAP_STRUCT_TAGGED_NATIVE_EXTENDED == (1ULL << 41));
    CHECK(UASSET_CAP_STRUCT_ACTOR_PACKAGING_SCHEME == (1ULL << 42));
    CHECK(UASSET_CAP_STRUCT_LEVEL_INSTANCE_IDENTITY == (1ULL << 43));
    CHECK(UASSET_CAP_STRUCT_LEVEL_INSTANCE_VALIDATION == (1ULL << 44));
    CHECK(UASSET_CAP_STRUCT_WORLD_COMPOSITION_VALIDATION == (1ULL << 45));
    CHECK(UASSET_CAP_STRUCT_WORLD_RUNTIME_CELL_PROPERTIES == (1ULL << 46));
    CHECK(UASSET_CAP_STRUCT_WORLD_SPATIAL_HASH_CONFIG == (1ULL << 47));
    CHECK(UASSET_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT == (1ULL << 48));
    CHECK(UASSET_CAP_STRUCT_WORLD_PARTITION_REFLECTED == (1ULL << 49));
    CHECK(UASSET_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY == (1ULL << 50));
    CHECK(UASSET_CAP_STRUCT_RESOLVED_CLASS_SCHEMA == (1ULL << 51));
    CHECK(UASSET_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION == (1ULL << 52));
    CHECK(UASSET_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS == (1ULL << 34));
    CHECK(UASSET_CAP_PROPERTY_ENUM_VALUE_RESOLUTION == (1ULL << 35));
    CHECK(UASSET_CAP_PROPERTY_MULTICAST_COMPACTION == (1ULL << 36));
    CHECK(UASSET_CAP_PROPERTY_ARRAY_INDEX_VALIDATION == (1ULL << 37));
    CHECK(UASSET_CAP_PROPERTY_EXPECTED_STRUCT_GUID == (1ULL << 38));
    CHECK(UASSET_CAP_PROPERTY_LWC_VALUE_WIDENING == (1ULL << 39));

    const uint64_t package_bits[] = {
        UASSET_CAP_PACKAGE_SECTION_INSPECTION,
        UASSET_CAP_PACKAGE_ALIGNMENT_INSPECTION,
        UASSET_CAP_PACKAGE_SEMANTIC_CONSISTENCY,
        UASSET_CAP_PACKAGE_DEPENDENCY_VALIDATION,
        UASSET_CAP_PACKAGE_VALIDATION_LAYERS,
        UASSET_CAP_PACKAGE_WORLD_OWNERSHIP_VALIDATION,
        UASSET_CAP_PACKAGE_DATA_TABLE_INSPECTION,
        UASSET_CAP_PACKAGE_SUMMARY_METADATA,
        UASSET_CAP_PACKAGE_EXPORT_PREFIX_DETECTION,
        UASSET_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS,
        UASSET_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY,
        UASSET_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION,
        UASSET_CAP_PACKAGE_EDITOR_BULK_VALIDATION,
        UASSET_CAP_PACKAGE_VALIDATION_SAVED_HASH,
        UASSET_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS,
        UASSET_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION,
        UASSET_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION,
        UASSET_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT,
        UASSET_CAP_PACKAGE_VALIDATION_MODES,
        UASSET_CAP_PACKAGE_WORLD_VALIDATION,
    };
    const uint64_t struct_bits[] = {
        UASSET_CAP_STRUCT_FRAME_TIMING,
        UASSET_CAP_STRUCT_STRING_WIRE_VALIDATION,
        UASSET_CAP_STRUCT_BINARY_PRIMITIVES,
        UASSET_CAP_STRUCT_ASSET_EXTENSION_READERS,
        UASSET_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS,
        UASSET_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS,
        UASSET_CAP_STRUCT_WORLD_ACTOR_MEMBERS,
        UASSET_CAP_STRUCT_TAGGED_STOCK_STRUCT,
        UASSET_CAP_STRUCT_TAGGED_NATIVE_EXTENDED,
        UASSET_CAP_STRUCT_ACTOR_PACKAGING_SCHEME,
        UASSET_CAP_STRUCT_LEVEL_INSTANCE_IDENTITY,
        UASSET_CAP_STRUCT_LEVEL_INSTANCE_VALIDATION,
        UASSET_CAP_STRUCT_WORLD_COMPOSITION_VALIDATION,
        UASSET_CAP_STRUCT_WORLD_RUNTIME_CELL_PROPERTIES,
        UASSET_CAP_STRUCT_WORLD_SPATIAL_HASH_CONFIG,
        UASSET_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT,
        UASSET_CAP_STRUCT_WORLD_PARTITION_REFLECTED,
        UASSET_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY,
        UASSET_CAP_STRUCT_RESOLVED_CLASS_SCHEMA,
        UASSET_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION,
    };
    const uint64_t property_bits[] = {
        UASSET_CAP_PROPERTY_ENUM_MEMBER_RESOLUTION,
        UASSET_CAP_PROPERTY_STRUCT_IDENTITY_MAPPING,
        UASSET_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS,
        UASSET_CAP_PROPERTY_ENUM_VALUE_RESOLUTION,
        UASSET_CAP_PROPERTY_MULTICAST_COMPACTION,
        UASSET_CAP_PROPERTY_ARRAY_INDEX_VALIDATION,
        UASSET_CAP_PROPERTY_EXPECTED_STRUCT_GUID,
        UASSET_CAP_PROPERTY_LWC_VALUE_WIDENING,
    };

    uasset_capabilities caps;
    memset(&caps, 0x5A, sizeof(caps));
    uasset_error error;
    memset(&error, 0x5A, sizeof(error));
    CHECK(uasset_library_get_capabilities(&caps, &error) == UASSET_OK);
    CHECK(caps.struct_size == sizeof(caps));
    CHECK(caps.abi_version == UASSET_ABI_VERSION);
    CHECK(caps.file_format_version == UASSET_PACKAGE_INFO_VERSION);
    CHECK(caps.max_name_characters == 1024U);
    CHECK(caps.max_section_entries == (1U << 24));
    CHECK(caps.max_metadata_entries == (1U << 20));
    CHECK(caps.max_property_depth == 64U);
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO);

    check_feature_bits(caps.package_features, package_bits,
                       sizeof(package_bits) / sizeof(package_bits[0]), "package_features");
    check_feature_bits(caps.struct_features, struct_bits,
                       sizeof(struct_bits) / sizeof(struct_bits[0]), "struct_features");
    check_feature_bits(caps.property_type_features, property_bits,
                       sizeof(property_bits) / sizeof(property_bits[0]), "property_type_features");

    if (GFailures == 0) {
        printf("[PASS] integration.c.abi_capability_features\n");
        return 0;
    }
    fprintf(stderr, "%d capability feature check(s) failed\n", GFailures);
    return 1;
}
