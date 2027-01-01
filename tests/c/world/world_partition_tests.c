// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_validation.h>

#include <stdio.h>
#include <string.h>

static void le32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void f32(uint8_t* out, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, 4U);
    le32(out, bits);
}
static void be32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (24U - 8U * i));
}
static void bf32(uint8_t* out, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, 4U);
    be32(out, bits);
}
static uint32_t float_bits(float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, 4U);
    return bits;
}

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t length = strlen(expected);
    return value->data != NULL && value->length == length &&
           memcmp(value->data, expected, length) == 0;
}

static void test_ofpa_naming(void) {
    char key[26];
    memset(key, 'x', sizeof(key));
    CHECK(uasset_ofpa_actor_key_base36("/Game/Map.Map:PersistentLevel.Actor_1", key, NULL) ==
          UASSET_OK);
    CHECK(strcmp(key, "3QEBH505691Z3P9SLL1LLJ95R") == 0);
    CHECK(uasset_ofpa_actor_key_base36("", key, NULL) == UASSET_OK);
    CHECK(strcmp(key, "BKD4DNIJ2PCD8OGB94X0433DD") == 0);
    CHECK(uasset_ofpa_actor_key_base36(NULL, key, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_ofpa_actor_key_base36("x", NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_string path = {0};
    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "MyMap", UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 0U, &path,
                                         NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/Maps/MyMap/3Q/EB/H505691Z3P9SLL1LLJ95R"));
    uasset_string_release(&path);

    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "MyMap", UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                         NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/Maps/MyMap/3/QE/BH505691Z3P9SLL1LLJ95R"));
    uasset_string_release(&path);

    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "MyMap", UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 1U, &path,
                                         NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalObjects__/Maps/MyMap/3/QE/BH505691Z3P9SLL1LLJ95R"));
    uasset_string_release(&path);
    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "", UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                         NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    uint32_t scheme = 9U;
    CHECK(uasset_ofpa_infer_packaging_scheme("H505691Z3P9SLL1LLJ95R", &scheme, NULL) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL);
    CHECK(uasset_ofpa_infer_packaging_scheme("BH505691Z3P9SLL1LLJ95R", &scheme, NULL) ==
              UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    CHECK(uasset_ofpa_infer_packaging_scheme("short", &scheme, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    CHECK(uasset_ofpa_content_bundle_prefix("/Game/__ExternalActors__", "GUID-1", "Maps/Map", &path,
                                            NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map"));
    uasset_string_release(&path);
    CHECK(uasset_ofpa_edl_prefix("/Game/__ExternalActors__", "GUID-2", "Maps", "Map", &path,
                                 NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/EDL/GUID-2/Maps/Map"));
    uasset_string_release(&path);

    CHECK(uasset_ofpa_content_bundle_actor_path("/Game/__ExternalActors__", "GUID-1", "Maps/Map",
                                                "/Game/Map.Map:PersistentLevel.Actor_1",
                                                UASSET_OFPA_PACKAGING_SCHEME_REDUCED, &path,
                                                NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map/3/QE/"
                               "BH505691Z3P9SLL1LLJ95R"));
    uasset_string_release(&path);
    CHECK(uasset_ofpa_edl_actor_path("/Game/__ExternalActors__", "GUID-2", "Maps", "Map",
                                     "/Game/Map.Map:PersistentLevel.Actor_1",
                                     UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, &path,
                                     NULL) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/EDL/GUID-2/Maps/Map/3Q/EB/"
                               "H505691Z3P9SLL1LLJ95R"));
    uasset_string_release(&path);
}

static void test_cell_algorithms(void) {
    uasset_string name = {0};
    CHECK(uasset_world_partition_format_cell_name("Map", "MainGrid", 1, -2, 3, 1U, 0xAABBCCDDU, 1U,
                                                  0x11223344U, &name, NULL) == UASSET_OK);
    CHECK(string_equals(&name, "Map_MainGrid_L3_X1_Y-2_DLAABBCCDD_CB11223344"));
    uasset_string_release(&name);
    CHECK(uasset_world_partition_format_cell_name("Map", "Grid", 0, 0, 0, 0U, 0U, 0U, 0U, &name,
                                                  NULL) == UASSET_OK);
    CHECK(string_equals(&name, "Map_Grid_L0_X0_Y0"));
    uasset_string_release(&name);

    uint32_t words[4] = {0U, 0U, 0U, 0U};
    /* Spec 20.1 §1.5 SH1. */
    CHECK(uasset_world_partition_spatial_cell_guid("MainGrid", 0, 0, 0, 0U, 0U, 12800, words,
                                                   NULL) == UASSET_OK);
    CHECK(words[0] == 0xA27D2996U && words[1] == 0x3D72508FU && words[2] == 0xD0A72A2DU &&
          words[3] == 0x90609857U);
    CHECK(uasset_world_partition_spatial_cell_guid(NULL, 0, 0, 0, 0U, 0U, 0, words, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const uint32_t zero_guid[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_world_partition_runtime_cell_guid("Cell_0_0", 0U, zero_guid, "MainGrid", 0, 25600,
                                                   words, NULL) == UASSET_OK);
    CHECK(words[0] == 0x72C725D0U && words[1] == 0x9A80FC27U && words[2] == 0xFB952E2DU &&
          words[3] == 0x08CAED03U);

    const uint32_t guid_words[4] = {0x04030201U, 0x08070605U, 0x0C0B0A09U, 0x100F0E0DU};
    uint64_t hash = 0U;
    CHECK(uasset_world_partition_guid_cityhash64(guid_words, &hash, NULL) == UASSET_OK);
    CHECK(hash == 0x4C37B8BD3A7AFCFCULL);
    uint32_t compact = 0U;
    CHECK(uasset_world_partition_guid_type_hash(guid_words, &compact, NULL) == UASSET_OK);
    CHECK(compact == 0x3A7AFCFCU);
    CHECK(uasset_world_partition_guid_type_hash(zero_guid, &compact, NULL) == UASSET_OK &&
          compact == 0U);
    CHECK(uasset_world_partition_guid_cityhash64(NULL, &hash, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const uint8_t arbitrary[16] = {1U, 2U,  3U,  4U,  5U,  6U,  7U,  8U,
                                   9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U};
    CHECK(uasset_world_partition_cityhash64(arbitrary, sizeof(arbitrary), &hash, NULL) ==
          UASSET_OK);
    CHECK(hash == 0x4C37B8BD3A7AFCFCULL);
    CHECK(uasset_world_partition_cityhash64(NULL, 0U, &hash, NULL) == UASSET_OK);
    CHECK(hash == 0x9AE16A3B2F90404FULL);
    CHECK(uasset_world_partition_cityhash64_with_seeds((const uint8_t*)"Actor", 5U, 123U, 456U,
                                                       &hash, NULL) == UASSET_OK);
    CHECK(hash == 0xEBDF6640BBCC264DULL);
    CHECK(uasset_world_partition_cityhash64_with_seed(
              arbitrary, sizeof(arbitrary), 0x07FE25948822802AULL, &hash, NULL) == UASSET_OK);
    CHECK(hash == 0xD23D1291516935DEULL);
    CHECK(uasset_level_instance_id_hash(arbitrary, sizeof(arbitrary), (const uint8_t*)"Actor", 5U,
                                        &hash, NULL) == UASSET_OK);
    CHECK(hash == 0xD23D1291516935DEULL);
}

static void test_actor_metadata(void) {
    uasset_actor_metadata* metadata = NULL;
    CHECK(uasset_actor_metadata_parse("AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw==", &metadata,
                                      NULL) == UASSET_OK);
    CHECK(metadata != NULL);
    if (metadata != NULL) {
        CHECK(uasset_actor_metadata_version_count(metadata) == 1U);
        uasset_actor_metadata_version version;
        memset(&version, 0, sizeof(version));
        CHECK(uasset_actor_metadata_get_version(metadata, 0U, &version, NULL) == UASSET_OK);
        CHECK(version.struct_size == (uint32_t)sizeof(version));
        CHECK(version.key_words[0] == 0x601D1886U && version.key_words[1] == 0xAC644F84U &&
              version.key_words[2] == 0xAA16D3DEU && version.key_words[3] == 0x0DEAC7D6U);
        CHECK(version.version == 273);
        const uint8_t* descriptor = NULL;
        size_t descriptor_size = 0U;
        CHECK(uasset_actor_metadata_get_descriptor(metadata, &descriptor, &descriptor_size, NULL) ==
              UASSET_OK);
        CHECK(descriptor != NULL && descriptor_size == 4U && memcmp(descriptor, "DESC", 4U) == 0);

        uint8_t opaque = 0U;
        uasset_string reason = {0};
        CHECK(uasset_world_partition_descriptor_classify(descriptor, descriptor_size, &version, 1U,
                                                         &opaque, &reason, NULL) == UASSET_OK);
        CHECK(opaque == 1U && reason.data != NULL && reason.length > 0U);
        uasset_string_release(&reason);

        opaque = 0U;
        uasset_string handle_reason = {0};
        CHECK(uasset_actor_metadata_classify_descriptor(metadata, &opaque, &handle_reason, NULL) ==
              UASSET_OK);
        CHECK(opaque == 1U && handle_reason.data != NULL && handle_reason.length > 0U);
        uasset_string_release(&handle_reason);
        CHECK(uasset_actor_metadata_classify_descriptor(NULL, &opaque, NULL, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_actor_metadata_classify_descriptor(metadata, NULL, NULL, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_actor_metadata_release(metadata);
    }

    CHECK(uasset_actor_metadata_parse("AAAAAGFiYw==", &metadata, NULL) == UASSET_OK);
    if (metadata != NULL) {
        CHECK(uasset_actor_metadata_version_count(metadata) == 0U);
        const uint8_t* descriptor = NULL;
        size_t descriptor_size = 0U;
        CHECK(uasset_actor_metadata_get_descriptor(metadata, &descriptor, &descriptor_size, NULL) ==
              UASSET_OK);
        CHECK(descriptor_size == 3U && memcmp(descriptor, "abc", 3U) == 0);
        uasset_actor_metadata_release(metadata);
    }

    CHECK(uasset_actor_metadata_parse("AQAAAIYYHWCET2Ss3tMWqtbH6g0SAQAAREVTQw==", &metadata,
                                      NULL) == UASSET_OK);
    if (metadata != NULL) {
        uasset_actor_metadata_version version;
        memset(&version, 0, sizeof(version));
        CHECK(uasset_actor_metadata_get_version(metadata, 0U, &version, NULL) == UASSET_OK);
        CHECK(version.version == 274);
        uint8_t opaque = 0U;
        CHECK(uasset_world_partition_descriptor_classify(NULL, 0U, &version, 1U, &opaque, NULL,
                                                         NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
        uasset_actor_metadata_release(metadata);
    }

    metadata = NULL;
    CHECK(uasset_actor_metadata_parse("not-base64!", &metadata, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(metadata == NULL);
    CHECK(uasset_actor_metadata_parse("AAAA", &metadata, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_actor_metadata_parse(NULL, &metadata, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_actor_metadata_version_count(NULL) == 0U);
    uasset_actor_metadata_release(NULL);
}

static void test_world_level_helpers(void) {
    uint8_t actor_guid[32];
    for (uint32_t i = 0U; i < 32U; ++i)
        actor_guid[i] = (uint8_t)i;
    uint32_t words[8] = {0U};
    size_t consumed = 0U;
    CHECK(uasset_actor_instance_guid_decode(0U, actor_guid, 32U, words, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 32U);
    /* Word 0 is LE bytes 0..3 = 0x03020100. */
    CHECK(words[0] == 0x03020100U && words[4] == 0x13121110U && words[7] == 0x1F1E1D1CU);
    CHECK(uasset_actor_instance_guid_decode(0U, actor_guid, 31U, words, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uint32_t level_words[4] = {0U};
    CHECK(uasset_level_instance_actor_guid_decode(0U, actor_guid, 16U, level_words, &consumed,
                                                  NULL) == UASSET_OK);
    CHECK(consumed == 16U && level_words[0] == 0x03020100U && level_words[3] == 0x0F0E0D0CU);
    CHECK(uasset_level_instance_actor_guid_decode(0U, actor_guid, 15U, level_words, &consumed,
                                                  NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);

    /* Count = 2, refs = -1 and 1. */
    uint8_t actors[12] = {2, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0};
    uasset_level_actors_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_level_native_actors_decode(0U, actors, sizeof(actors), 0U, &info, &consumed,
                                            NULL) == UASSET_OK);
    CHECK(consumed == 12U && info.actor_count == 2U && info.actors_offset == 4U);
    int32_t ref = 0;
    CHECK(uasset_level_native_actor_ref(actors, sizeof(actors), 0U, 0U, &ref, NULL) == UASSET_OK &&
          ref == -1);
    CHECK(uasset_level_native_actor_ref(actors, sizeof(actors), 0U, 1U, &ref, NULL) == UASSET_OK &&
          ref == 1);
    CHECK(uasset_level_native_actor_ref(actors, sizeof(actors), 0U, 2U, &ref, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_level_native_actors_decode(0U, actors, sizeof(actors), 1U, &info, &consumed,
                                            NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_level_native_actors_decode(0U, actors, 8U, 0U, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_world_composition_tile(void) {
    uint8_t bytes[160] = {0};
    size_t pos = 0U;
    le32(bytes + pos, 1U); /* PackageName index */
    le32(bytes + pos + 4U, 0U);
    pos += 8U;
    le32(bytes + pos, 1U); /* position x */
    pos += 4U;
    le32(bytes + pos, 2U); /* position y */
    pos += 4U;
    le32(bytes + pos, 3U); /* position z */
    pos += 4U;
    for (uint32_t i = 0U; i < 6U; ++i) {
        f32(bytes + pos, (float)(i + 1U));
        pos += 4U;
    }
    le32(bytes + pos, 2U); /* layer FString "L" len+NUL */
    pos += 4U;
    bytes[pos++] = 'L';
    bytes[pos++] = 0U;
    le32(bytes + pos, 5U); /* layer reserved0 */
    pos += 4U;
    le32(bytes + pos, 6U); /* reserved1_x */
    pos += 4U;
    le32(bytes + pos, 7U); /* reserved1_y */
    pos += 4U;
    le32(bytes + pos, 8U); /* streaming distance */
    pos += 4U;
    le32(bytes + pos, 1U); /* distance streaming bool32 */
    pos += 4U;
    le32(bytes + pos, 1U); /* hide in tile view */
    pos += 4U;
    le32(bytes + pos, 2U); /* parent FString "P" */
    pos += 4U;
    bytes[pos++] = 'P';
    bytes[pos++] = 0U;
    le32(bytes + pos, 1U); /* LOD info count */
    pos += 4U;
    pos += 20U;            /* one LOD entry */
    le32(bytes + pos, 9U); /* z_order */
    pos += 4U;
    le32(bytes + pos, 1U); /* LOD package name count */
    pos += 4U;
    le32(bytes + pos, 4U); /* LOD name index */
    pos += 4U;
    le32(bytes + pos, 1U); /* LOD name number */
    pos += 4U;
    uasset_world_composition_tile* tile = NULL;
    size_t consumed = 0U;
    CHECK(uasset_world_composition_tile_decode(0U, bytes, pos, 3U, &tile, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == pos && tile != NULL);
    if (tile != NULL) {
        uasset_name_ref package_name;
        memset(&package_name, 0, sizeof(package_name));
        CHECK(uasset_world_composition_tile_package_name(tile, &package_name, NULL) == UASSET_OK);
        CHECK(package_name.index == 1 && package_name.number == 0);
        uasset_world_tile_info_data info;
        memset(&info, 0, sizeof(info));
        CHECK(uasset_world_composition_tile_info(tile, &info, NULL) == UASSET_OK);
        CHECK(info.struct_size == (uint32_t)sizeof(info));
        CHECK(info.position_x == 1 && info.position_y == 2 && info.position_z == 3);
        CHECK(info.bounds[0] == 1.0f && info.bounds[5] == 6.0f);
        CHECK(info.layer_reserved0 == 5 && info.layer_reserved1_x == 6 &&
              info.layer_reserved1_y == 7 && info.layer_streaming_distance == 8);
        CHECK(info.layer_distance_streaming_enabled == 1U && info.hide_in_tile_view == 1U);
        CHECK(info.lod_count == 1U && info.z_order == 9 && info.has_3d_position == 1U);
        uasset_string layer_name = {0};
        uasset_string parent_name = {0};
        CHECK(uasset_world_composition_tile_layer_name(tile, &layer_name, NULL) == UASSET_OK);
        CHECK(uasset_world_composition_tile_parent_name(tile, &parent_name, NULL) == UASSET_OK);
        CHECK(string_equals(&layer_name, "L") && string_equals(&parent_name, "P"));
        uasset_string_release(&layer_name);
        uasset_string_release(&parent_name);
        uasset_name_ref lod_name;
        CHECK(uasset_world_composition_tile_lod_name(tile, 0U, &lod_name, NULL) == UASSET_OK);
        CHECK(lod_name.index == 4 && lod_name.number == 1);
        CHECK(uasset_world_composition_tile_lod_name(tile, 1U, &lod_name, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_tile_lod_info lod_info;
        memset(&lod_info, 0, sizeof(lod_info));
        CHECK(uasset_world_composition_tile_get_lod_info(tile, 0U, &lod_info, NULL) == UASSET_OK);
        CHECK(lod_info.struct_size == sizeof(lod_info) &&
              lod_info.relative_streaming_distance == 0 && float_bits(lod_info.reserved0) == 0U &&
              float_bits(lod_info.reserved1) == 0U && lod_info.reserved2 == 0 &&
              lod_info.reserved3 == 0);
        CHECK(uasset_world_composition_tile_get_lod_info(tile, 1U, &lod_info, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_composition_tile_release(tile);
    }
    /* Truncated tile, unknown gate flags and legacy 2D position. */
    tile = NULL;
    consumed = 99U;
    CHECK(uasset_world_composition_tile_decode(0U, bytes, 10U, 3U, &tile, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          tile == NULL && consumed == 99U);
    CHECK(uasset_world_composition_tile_decode(0U, bytes, pos, 4U, &tile, &consumed, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          tile == NULL && consumed == 99U);

    /* Byte-swapped tile with explicit LOD entry contents. */
    uint8_t swapped[160] = {0};
    size_t spos = 0U;
    be32(swapped + spos, 1U);
    be32(swapped + spos + 4U, 0U);
    spos += 8U;
    be32(swapped + spos, 1U);
    spos += 4U;
    be32(swapped + spos, (uint32_t)-2);
    spos += 4U;
    be32(swapped + spos, 3U);
    spos += 4U;
    for (uint32_t i = 0U; i < 6U; ++i) {
        bf32(swapped + spos, (float)(i + 1U));
        spos += 4U;
    }
    be32(swapped + spos, 2U);
    spos += 4U;
    swapped[spos++] = 'L';
    swapped[spos++] = 0U;
    be32(swapped + spos, 5U);
    spos += 4U;
    be32(swapped + spos, 6U);
    spos += 4U;
    be32(swapped + spos, 7U);
    spos += 4U;
    be32(swapped + spos, 8U);
    spos += 4U;
    be32(swapped + spos, 1U);
    spos += 4U;
    be32(swapped + spos, 1U);
    spos += 4U;
    be32(swapped + spos, 2U);
    spos += 4U;
    swapped[spos++] = 'P';
    swapped[spos++] = 0U;
    be32(swapped + spos, 2U);
    spos += 4U;
    be32(swapped + spos, 0x11223344U);
    spos += 4U;
    const uint32_t lod0_words[4] = {0x01020304U, 0x05060708U, 0x090A0B0CU, 0x0D0E0F10U};
    for (size_t i = 0U; i < 4U; ++i) {
        be32(swapped + spos, lod0_words[i]);
        spos += 4U;
    }
    be32(swapped + spos, (uint32_t)-7);
    spos += 4U;
    const uint32_t lod1_words[4] = {1U, 2U, 3U, 4U};
    for (size_t i = 0U; i < 4U; ++i) {
        be32(swapped + spos, lod1_words[i]);
        spos += 4U;
    }
    be32(swapped + spos, 9U);
    spos += 4U;
    be32(swapped + spos, 1U);
    spos += 4U;
    be32(swapped + spos, 4U);
    spos += 4U;
    be32(swapped + spos, 1U);
    spos += 4U;
    uasset_world_composition_tile* swapped_tile = NULL;
    CHECK(uasset_world_composition_tile_decode(1U, swapped, spos, 3U, &swapped_tile, &consumed,
                                               NULL) == UASSET_OK);
    CHECK(consumed == spos && swapped_tile != NULL);
    if (swapped_tile != NULL) {
        uasset_world_tile_info_data info;
        memset(&info, 0, sizeof(info));
        CHECK(uasset_world_composition_tile_info(swapped_tile, &info, NULL) == UASSET_OK);
        CHECK(info.position_x == 1 && info.position_y == -2 && info.position_z == 3 &&
              info.bounds[0] == 1.0f && info.bounds[5] == 6.0f && info.lod_count == 2U &&
              info.z_order == 9);
        uasset_world_tile_lod_info entry;
        memset(&entry, 0, sizeof(entry));
        CHECK(uasset_world_composition_tile_get_lod_info(swapped_tile, 0U, &entry, NULL) ==
              UASSET_OK);
        CHECK(entry.relative_streaming_distance == 0x11223344 &&
              float_bits(entry.reserved0) == 0x01020304U &&
              float_bits(entry.reserved1) == 0x05060708U &&
              entry.reserved2 == (int32_t)0x090A0B0CU && entry.reserved3 == (int32_t)0x0D0E0F10U);
        CHECK(uasset_world_composition_tile_get_lod_info(swapped_tile, 1U, &entry, NULL) ==
              UASSET_OK);
        CHECK(entry.relative_streaming_distance == -7 && float_bits(entry.reserved0) == 1U &&
              float_bits(entry.reserved1) == 2U && entry.reserved2 == 3 && entry.reserved3 == 4);
        uasset_world_composition_tile* sentinel = swapped_tile;
        CHECK(uasset_world_composition_tile_decode(1U, swapped, spos - 5U, 3U, &swapped_tile,
                                                   &consumed,
                                                   NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              swapped_tile == sentinel);
        CHECK(uasset_world_composition_tile_decode(1U, swapped, spos, 3U, NULL, &consumed, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_composition_tile_release(swapped_tile);
    }
    /* Legacy 2D position with hide/parent gate absent. */
    tile = NULL;
    uint8_t legacy[96] = {0};
    size_t lpos = 0U;
    le32(legacy + lpos, 1U);
    le32(legacy + lpos + 4U, 0U);
    lpos += 8U;
    le32(legacy + lpos, 4U); /* X */
    lpos += 4U;
    le32(legacy + lpos, 5U); /* Y */
    lpos += 4U;
    for (uint32_t i = 0U; i < 6U; ++i) {
        f32(legacy + lpos, (float)(i + 1U));
        lpos += 4U;
    }
    le32(legacy + lpos, 2U); /* layer "L" */
    lpos += 4U;
    legacy[lpos++] = 'L';
    legacy[lpos++] = 0U;
    le32(legacy + lpos, 11U);
    lpos += 4U;
    le32(legacy + lpos, 22U);
    lpos += 4U;
    le32(legacy + lpos, 33U);
    lpos += 4U;
    le32(legacy + lpos, 44U);
    lpos += 4U;
    le32(legacy + lpos, 0U); /* distance streaming false */
    lpos += 4U;
    le32(legacy + lpos, 0U); /* LOD count */
    lpos += 4U;
    le32(legacy + lpos, 12U); /* z order */
    lpos += 4U;
    le32(legacy + lpos, 0U); /* LOD package names count */
    lpos += 4U;
    CHECK(uasset_world_composition_tile_decode(0U, legacy, lpos, 0U, &tile, &consumed, NULL) ==
          UASSET_OK);
    CHECK(tile != NULL && consumed == lpos);
    if (tile != NULL) {
        uasset_world_tile_info_data info;
        memset(&info, 0, sizeof(info));
        CHECK(uasset_world_composition_tile_info(tile, &info, NULL) == UASSET_OK);
        CHECK(info.position_x == 4 && info.position_y == 5 && info.position_z == 0 &&
              info.has_3d_position == 0U && info.hide_in_tile_view == 0U &&
              info.layer_distance_streaming_enabled == 0U && info.lod_count == 0U &&
              info.z_order == 12);
        uasset_string parent = {0};
        CHECK(uasset_world_composition_tile_parent_name(tile, &parent, NULL) == UASSET_OK &&
              parent.data != NULL && parent.length == 0U);
        uasset_string_release(&parent);
        uasset_world_composition_tile_release(tile);
    }

    /* Persisted Tiles array: int32 count followed by FWorldCompositionTile records. */
    uint8_t tile_array[4U + 160U + 160U] = {0};
    size_t apos = 0U;
    le32(tile_array + apos, 2U);
    apos += 4U;
    memcpy(tile_array + apos, bytes, pos);
    apos += pos;
    memcpy(tile_array + apos, bytes, pos);
    apos += pos;
    uasset_world_composition_tiles* tiles = NULL;
    size_t array_consumed = 77U;
    CHECK(uasset_world_composition_tiles_decode(0U, tile_array, apos, 3U, &tiles, &array_consumed,
                                                NULL) == UASSET_OK);
    CHECK(tiles != NULL && array_consumed == apos &&
          uasset_world_composition_tiles_count(tiles) == 2U);
    CHECK(uasset_world_composition_tiles_count(NULL) == 0U);
    if (tiles != NULL) {
        uasset_world_composition_tile* second = NULL;
        CHECK(uasset_world_composition_tiles_get_tile(tiles, 1U, &second, NULL) == UASSET_OK);
        if (second != NULL) {
            uasset_world_tile_info_data second_info;
            memset(&second_info, 0, sizeof(second_info));
            CHECK(uasset_world_composition_tile_info(second, &second_info, NULL) == UASSET_OK);
            CHECK(second_info.position_x == 1 && second_info.position_y == 2 &&
                  second_info.position_z == 3 && second_info.z_order == 9 &&
                  second_info.lod_count == 1U);
            uasset_world_composition_tile_release(second);
        }
        CHECK(uasset_world_composition_tiles_get_tile(tiles, 2U, &second, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_world_composition_tiles_get_tile(tiles, 0U, NULL, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_world_composition_tiles_get_tile(NULL, 0U, &second, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_world_composition_tiles* sentinel_tiles = tiles;
        array_consumed = 55U;
        CHECK(uasset_world_composition_tiles_decode(0U, tile_array, apos - 1U, 3U, &sentinel_tiles,
                                                    &array_consumed,
                                                    NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              sentinel_tiles == tiles && array_consumed == 55U);
        CHECK(uasset_world_composition_tiles_decode(0U, tile_array, apos, 4U, &sentinel_tiles,
                                                    &array_consumed,
                                                    NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
              sentinel_tiles == tiles && array_consumed == 55U);
        uint8_t negative_count[4] = {0};
        le32(negative_count, (uint32_t)-1);
        CHECK(uasset_world_composition_tiles_decode(0U, negative_count, sizeof(negative_count), 3U,
                                                    &sentinel_tiles, &array_consumed,
                                                    NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
              sentinel_tiles == tiles);
        uasset_world_composition_tiles_release(tiles);
    }
    uasset_world_composition_tiles_release(NULL);

    /* Byte-swapped array count followed by one swapped tile. */
    uint8_t swapped_array[4U + 160U] = {0};
    size_t sa_pos = 0U;
    be32(swapped_array + sa_pos, 1U);
    sa_pos += 4U;
    memcpy(swapped_array + sa_pos, swapped, spos);
    sa_pos += spos;
    tiles = NULL;
    array_consumed = 0U;
    CHECK(uasset_world_composition_tiles_decode(1U, swapped_array, sa_pos, 3U, &tiles,
                                                &array_consumed, NULL) == UASSET_OK);
    CHECK(tiles != NULL && array_consumed == sa_pos &&
          uasset_world_composition_tiles_count(tiles) == 1U);
    if (tiles != NULL) {
        uasset_world_composition_tile* only = NULL;
        CHECK(uasset_world_composition_tiles_get_tile(tiles, 0U, &only, NULL) == UASSET_OK);
        if (only != NULL) {
            uasset_world_tile_info_data info;
            memset(&info, 0, sizeof(info));
            CHECK(uasset_world_composition_tile_info(only, &info, NULL) == UASSET_OK);
            CHECK(info.position_x == 1 && info.position_y == -2 && info.position_z == 3 &&
                  info.lod_count == 2U && info.z_order == 9);
            uasset_world_composition_tile_release(only);
        }
        uasset_world_composition_tiles_release(tiles);
    }
    CHECK(uasset_world_composition_tiles_decode(0U, tile_array, apos, 3U, NULL, &array_consumed,
                                                NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_composition_tiles_decode(0U, tile_array, apos, 3U, &tiles, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_composition_tiles_decode(0U, NULL, 4U, 3U, &tiles, &array_consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_composition_tile_release(NULL);
}

static void test_scheme_and_level_instance_identity(void) {
    uint32_t scheme = 9U;
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 16, 0U, &scheme, NULL) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 15, 0U, &scheme, NULL) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL);
    CHECK(uasset_ofpa_resolve_packaging_scheme(1U, UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 1U, 99,
                                               1U, &scheme, NULL) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 16, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const uint32_t container[4] = {1U, 2U, 3U, 4U};
    const uint8_t container_bytes[16] = {1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U,
                                         3U, 0U, 0U, 0U, 4U, 0U, 0U, 0U};
    const uint8_t actor[] = {'A', 'c', 't', 'o', 'r'};
    const uint8_t pkg[] = {'P', 'k', 'g'};
    uint64_t non_game = 0U;
    uint64_t game = 0U;
    CHECK(uasset_level_instance_id_hash_policy(container_bytes, sizeof(container_bytes), actor,
                                               sizeof(actor), pkg, sizeof(pkg), 0U, &non_game,
                                               NULL) == UASSET_OK);
    CHECK(uasset_level_instance_id_hash_policy(container_bytes, sizeof(container_bytes), actor,
                                               sizeof(actor), pkg, sizeof(pkg), 1U, &game,
                                               NULL) == UASSET_OK);
    CHECK(non_game != game);
    uasset_level_instance_id left;
    uasset_level_instance_id right;
    memset(&left, 0, sizeof(left));
    memset(&right, 0, sizeof(right));
    uasset_name_ref actor_name = {10, 1};
    uasset_name_ref short_name = {20, 2};
    CHECK(uasset_level_instance_id_build(container, actor, sizeof(actor), pkg, sizeof(pkg),
                                         actor_name, short_name, 1U, &left, NULL) == UASSET_OK);
    CHECK(uasset_level_instance_id_build(container, actor, sizeof(actor), pkg, sizeof(pkg),
                                         actor_name, short_name, 1U, &right, NULL) == UASSET_OK);
    uint8_t equal = 0U;
    CHECK(uasset_level_instance_id_equals(&left, &right, &equal, NULL) == UASSET_OK && equal == 1U);
    CHECK(left.hash == game && left.has_hash == 1U && left.is_game_world == 1U);
    right.hash += 1U;
    CHECK(uasset_level_instance_id_equals(&left, &right, &equal, NULL) == UASSET_OK && equal == 0U);
    right = left;
    right.container_id_words[2] += 1U;
    CHECK(uasset_level_instance_id_equals(&left, &right, &equal, NULL) == UASSET_OK && equal == 0U);
    right = left;
    right.actor_name.number += 1;
    CHECK(uasset_level_instance_id_equals(&left, &right, &equal, NULL) == UASSET_OK && equal == 0U);
    right = left;
    right.package_short_name.index += 1;
    CHECK(uasset_level_instance_id_equals(&left, &right, &equal, NULL) == UASSET_OK && equal == 0U);
    CHECK(uasset_level_instance_id_equals(NULL, &right, &equal, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_level_instance_validation_report* report = NULL;
    CHECK(uasset_package_validate_level_instance_guids(NULL, &report, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_level_instance_validation_report_release(NULL);
    uasset_world_composition_validation validation;
    memset(&validation, 0, sizeof(validation));
    CHECK(uasset_package_validate_world_composition_consistency(NULL, &validation, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_ofpa_naming();
    test_cell_algorithms();
    test_actor_metadata();
    test_world_level_helpers();
    test_world_composition_tile();
    test_scheme_and_level_instance_identity();
    return GFailures == 0 ? 0 : 1;
}
