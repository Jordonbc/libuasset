#include <libuasset/libuasset_world_composition.h>
#include <libuasset/libuasset_world_partition.h>
#include <libuasset/libuasset_world_levels.h>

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

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int string_equals(const lu_string* value, const char* expected) {
    const size_t length = strlen(expected);
    return value->data != NULL && value->length == length &&
           memcmp(value->data, expected, length) == 0;
}

static void test_ofpa_naming(void) {
    char key[26];
    memset(key, 'x', sizeof(key));
    CHECK(lu_ofpa_actor_key_base36("/Game/Map.Map:PersistentLevel.Actor_1", key, NULL) == LU_OK);
    CHECK(strcmp(key, "5K6U13DYS1L4SFVIB861F35D7") == 0);
    CHECK(lu_ofpa_actor_key_base36("", key, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_ofpa_actor_key_base36(NULL, key, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_ofpa_actor_key_base36("x", NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);

    lu_string path = {0};
    CHECK(lu_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                     "MyMap", LU_OFPA_PACKAGING_SCHEME_ORIGINAL, 0U, &path,
                                     NULL) == LU_OK);
    CHECK(string_equals(
        &path, "/Game/__ExternalActors__/Maps/MyMap/5K/6U/13DYS1L4SFVIB861F35D7"));
    lu_string_release(&path);

    CHECK(lu_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                     "MyMap", LU_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                     NULL) == LU_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7"));
    lu_string_release(&path);

    CHECK(lu_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                     "MyMap", LU_OFPA_PACKAGING_SCHEME_REDUCED, 1U, &path,
                                     NULL) == LU_OK);
    CHECK(string_equals(&path, "/Game/__ExternalObjects__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7"));
    lu_string_release(&path);
    CHECK(lu_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                     "", LU_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                     NULL) == LU_ERROR_INVALID_ARGUMENT);

    uint32_t scheme = 9U;
    CHECK(lu_ofpa_infer_packaging_scheme("13DYS1L4SFVIB861F35D7", &scheme, NULL) == LU_OK &&
          scheme == LU_OFPA_PACKAGING_SCHEME_ORIGINAL);
    CHECK(lu_ofpa_infer_packaging_scheme("U13DYS1L4SFVIB861F35D7", &scheme, NULL) == LU_OK &&
          scheme == LU_OFPA_PACKAGING_SCHEME_REDUCED);
    CHECK(lu_ofpa_infer_packaging_scheme("short", &scheme, NULL) == LU_ERROR_MALFORMED_STRUCTURE);

    CHECK(lu_ofpa_content_bundle_prefix("/Game/__ExternalActors__", "GUID-1", "Maps/Map",
                                        &path, NULL) == LU_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map"));
    lu_string_release(&path);
    CHECK(lu_ofpa_edl_prefix("/Game/__ExternalActors__", "GUID-2", "Maps", "Map", &path, NULL) ==
          LU_OK);
    CHECK(string_equals(&path, "/Game/__ExternalActors__/EDL/GUID-2/Maps/Map"));
    lu_string_release(&path);
}

static void test_cell_algorithms(void) {
    lu_string name = {0};
    CHECK(lu_world_partition_format_cell_name("Map", "MainGrid", 1, -2, 3, 1U, 0xAABBCCDDU, 1U,
                                              0x11223344U, &name, NULL) == LU_OK);
    CHECK(string_equals(&name, "Map_MainGrid_L3_X1_Y-2_DLAABBCCDD_CB11223344"));
    lu_string_release(&name);
    CHECK(lu_world_partition_format_cell_name("Map", "Grid", 0, 0, 0, 0U, 0U, 0U, 0U, &name,
                                              NULL) == LU_OK);
    CHECK(string_equals(&name, "Map_Grid_L0_X0_Y0"));
    lu_string_release(&name);

    uint32_t words[4] = {0U, 0U, 0U, 0U};
    CHECK(lu_world_partition_spatial_cell_guid("Grid", 1, -2, 3, 0xAABBCCDDU, 0x11223344U, 25600,
                                               words, NULL) == LU_OK);
    CHECK(words[0] == 0xB321B5E6U && words[1] == 0xADA05414U && words[2] == 0x982D4DC9U &&
          words[3] == 0x7AF2ADEEU);
    CHECK(lu_world_partition_spatial_cell_guid(NULL, 0, 0, 0, 0U, 0U, 0, words, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);

    const uint32_t guid_words[4] = {0x04030201U, 0x08070605U, 0x0C0B0A09U, 0x100F0E0DU};
    uint64_t hash = 0U;
    CHECK(lu_world_partition_guid_cityhash64(guid_words, &hash, NULL) == LU_OK);
    CHECK(hash == 0x4C37B8BD3A7AFCFCULL);
    CHECK(lu_world_partition_guid_cityhash64(NULL, &hash, NULL) == LU_ERROR_INVALID_ARGUMENT);

    const uint8_t arbitrary[16] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U,
                                   9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U};
    CHECK(lu_world_partition_cityhash64(arbitrary, sizeof(arbitrary), &hash, NULL) == LU_OK);
    CHECK(hash == 0x4C37B8BD3A7AFCFCULL);
    CHECK(lu_world_partition_cityhash64(NULL, 0U, &hash, NULL) == LU_OK);
    CHECK(hash == 0x9AE16A3B2F90404FULL);
    CHECK(lu_world_partition_cityhash64_with_seeds((const uint8_t*)"Actor", 5U, 123U, 456U,
                                                   &hash, NULL) == LU_OK);
    CHECK(hash == 0xEBDF6640BBCC264DULL);
    CHECK(lu_world_partition_cityhash64_with_seed(arbitrary, sizeof(arbitrary),
                                                  0x07FE25948822802AULL, &hash, NULL) == LU_OK);
    CHECK(hash == 0xD23D1291516935DEULL);
    CHECK(lu_level_instance_id_hash(arbitrary, sizeof(arbitrary), (const uint8_t*)"Actor", 5U,
                                    &hash, NULL) == LU_OK);
    CHECK(hash == 0xD23D1291516935DEULL);
}

static void test_actor_metadata(void) {
    lu_actor_metadata* metadata = NULL;
    CHECK(lu_actor_metadata_parse("AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw==", &metadata, NULL) ==
          LU_OK);
    CHECK(metadata != NULL);
    if (metadata != NULL) {
        CHECK(lu_actor_metadata_version_count(metadata) == 1U);
        lu_actor_metadata_version version;
        memset(&version, 0, sizeof(version));
        CHECK(lu_actor_metadata_get_version(metadata, 0U, &version, NULL) == LU_OK);
        CHECK(version.struct_size == (uint32_t)sizeof(version));
        CHECK(version.key_words[0] == 0x601D1886U && version.key_words[1] == 0xAC644F84U &&
              version.key_words[2] == 0xAA16D3DEU && version.key_words[3] == 0x0DEAC7D6U);
        CHECK(version.version == 273);
        const uint8_t* descriptor = NULL;
        size_t descriptor_size = 0U;
        CHECK(lu_actor_metadata_get_descriptor(metadata, &descriptor, &descriptor_size, NULL) ==
              LU_OK);
        CHECK(descriptor != NULL && descriptor_size == 4U &&
              memcmp(descriptor, "DESC", 4U) == 0);

        uint8_t opaque = 0U;
        lu_string reason = {0};
        CHECK(lu_world_partition_descriptor_classify(descriptor, descriptor_size, &version, 1U,
                                                     &opaque, &reason, NULL) == LU_OK);
        CHECK(opaque == 1U && reason.data != NULL && reason.length > 0U);
        lu_string_release(&reason);
        lu_actor_metadata_release(metadata);
    }

    CHECK(lu_actor_metadata_parse("AAAAAGFiYw==", &metadata, NULL) == LU_OK);
    if (metadata != NULL) {
        CHECK(lu_actor_metadata_version_count(metadata) == 0U);
        const uint8_t* descriptor = NULL;
        size_t descriptor_size = 0U;
        CHECK(lu_actor_metadata_get_descriptor(metadata, &descriptor, &descriptor_size, NULL) ==
              LU_OK);
        CHECK(descriptor_size == 3U && memcmp(descriptor, "abc", 3U) == 0);
        lu_actor_metadata_release(metadata);
    }

    CHECK(lu_actor_metadata_parse("AQAAAIYYHWCET2Ss3tMWqtbH6g0SAQAAREVTQw==", &metadata, NULL) ==
          LU_OK);
    if (metadata != NULL) {
        lu_actor_metadata_version version;
        memset(&version, 0, sizeof(version));
        CHECK(lu_actor_metadata_get_version(metadata, 0U, &version, NULL) == LU_OK);
        CHECK(version.version == 274);
        uint8_t opaque = 0U;
        CHECK(lu_world_partition_descriptor_classify(NULL, 0U, &version, 1U, &opaque, NULL,
                                                     NULL) == LU_ERROR_UNSUPPORTED_VERSION);
        lu_actor_metadata_release(metadata);
    }

    metadata = NULL;
    CHECK(lu_actor_metadata_parse("not-base64!", &metadata, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(metadata == NULL);
    CHECK(lu_actor_metadata_parse("AAAA", &metadata, NULL) == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(lu_actor_metadata_parse(NULL, &metadata, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_actor_metadata_version_count(NULL) == 0U);
    lu_actor_metadata_release(NULL);
}

static void test_world_level_helpers(void) {
    uint8_t actor_guid[32];
    for (uint32_t i = 0U; i < 32U; ++i)
        actor_guid[i] = (uint8_t)i;
    uint32_t words[8] = {0U};
    size_t consumed = 0U;
    CHECK(lu_actor_instance_guid_decode(0U, actor_guid, 32U, words, &consumed, NULL) == LU_OK);
    CHECK(consumed == 32U);
    /* Word 0 is LE bytes 0..3 = 0x03020100. */
    CHECK(words[0] == 0x03020100U && words[4] == 0x13121110U && words[7] == 0x1F1E1D1CU);
    CHECK(lu_actor_instance_guid_decode(0U, actor_guid, 31U, words, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);

    uint32_t level_words[4] = {0U};
    CHECK(lu_level_instance_actor_guid_decode(0U, actor_guid, 16U, level_words, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 16U && level_words[0] == 0x03020100U && level_words[3] == 0x0F0E0D0CU);
    CHECK(lu_level_instance_actor_guid_decode(0U, actor_guid, 15U, level_words, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);

    /* Count = 2, refs = -1 and 1. */
    uint8_t actors[12] = {2, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0};
    lu_level_actors_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_level_native_actors_decode(0U, actors, sizeof(actors), 0U, &info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 12U && info.actor_count == 2U && info.actors_offset == 4U);
    int32_t ref = 0;
    CHECK(lu_level_native_actor_ref(actors, sizeof(actors), 0U, 0U, &ref, NULL) == LU_OK &&
          ref == -1);
    CHECK(lu_level_native_actor_ref(actors, sizeof(actors), 0U, 1U, &ref, NULL) == LU_OK &&
          ref == 1);
    CHECK(lu_level_native_actor_ref(actors, sizeof(actors), 0U, 2U, &ref, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_level_native_actors_decode(0U, actors, sizeof(actors), 1U, &info, &consumed, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_level_native_actors_decode(0U, actors, 8U, 0U, &info, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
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
    pos += 20U; /* one LOD entry */
    le32(bytes + pos, 9U); /* z_order */
    pos += 4U;
    le32(bytes + pos, 1U); /* LOD package name count */
    pos += 4U;
    le32(bytes + pos, 4U); /* LOD name index */
    pos += 4U;
    le32(bytes + pos, 1U); /* LOD name number */
    pos += 4U;
    lu_world_composition_tile* tile = NULL;
    size_t consumed = 0U;
    CHECK(lu_world_composition_tile_decode(0U, bytes, pos, 3U, &tile, &consumed, NULL) == LU_OK);
    CHECK(consumed == pos && tile != NULL);
    if (tile != NULL) {
        lu_name_ref package_name;
        memset(&package_name, 0, sizeof(package_name));
        CHECK(lu_world_composition_tile_package_name(tile, &package_name, NULL) == LU_OK);
        CHECK(package_name.index == 1 && package_name.number == 0);
        lu_world_tile_info_data info;
        memset(&info, 0, sizeof(info));
        CHECK(lu_world_composition_tile_info(tile, &info, NULL) == LU_OK);
        CHECK(info.struct_size == (uint32_t)sizeof(info));
        CHECK(info.position_x == 1 && info.position_y == 2 && info.position_z == 3);
        CHECK(info.bounds[0] == 1.0f && info.bounds[5] == 6.0f);
        CHECK(info.layer_reserved0 == 5 && info.layer_reserved1_x == 6 &&
              info.layer_reserved1_y == 7 && info.layer_streaming_distance == 8);
        CHECK(info.layer_distance_streaming_enabled == 1U && info.hide_in_tile_view == 1U);
        CHECK(info.lod_count == 1U && info.z_order == 9 && info.has_3d_position == 1U);
        lu_string layer_name = {0};
        lu_string parent_name = {0};
        CHECK(lu_world_composition_tile_layer_name(tile, &layer_name, NULL) == LU_OK);
        CHECK(lu_world_composition_tile_parent_name(tile, &parent_name, NULL) == LU_OK);
        CHECK(string_equals(&layer_name, "L") && string_equals(&parent_name, "P"));
        lu_string_release(&layer_name);
        lu_string_release(&parent_name);
        lu_name_ref lod_name;
        CHECK(lu_world_composition_tile_lod_name(tile, 0U, &lod_name, NULL) == LU_OK);
        CHECK(lod_name.index == 4 && lod_name.number == 1);
        CHECK(lu_world_composition_tile_lod_name(tile, 1U, &lod_name, NULL) ==
              LU_ERROR_INVALID_ARGUMENT);
        lu_world_composition_tile_release(tile);
    }
    /* Truncated tile and legacy 2D position. */
    tile = NULL;
    CHECK(lu_world_composition_tile_decode(0U, bytes, 10U, 3U, &tile, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(tile == NULL);
    lu_world_composition_tile_release(NULL);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_ofpa_naming();
    test_cell_algorithms();
    test_actor_metadata();
    test_world_level_helpers();
    test_world_composition_tile();
    return GFailures == 0 ? 0 : 1;
}
