// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kBase36Characters = 25U;
constexpr std::size_t kBase36BufferBytes = 26U;

std::string base36_text(const char* buffer) {
    return std::string(buffer, std::strlen(buffer));
}

std::string guid_base36(const std::uint32_t words[4]) {
    char buffer[kBase36BufferBytes];
    std::memset(buffer, 0, sizeof(buffer));
    const uasset_status status = uasset_world_partition_guid_base36(words, buffer, nullptr);
    CHECK(status == UASSET_OK);
    if (status != UASSET_OK) {
        return {};
    }
    return base36_text(buffer);
}

void test_actor_path_md5_guid_and_base36() {
    {
        // Spec 20.1 §1.5: MD5 92360F3FEA91C456BAF5B9911FAEE6AC ->
        // GUID words 3F0F3692-56C491EA-91B9F5BA-ACE6AE1F -> 3QEBH505691Z3P9SLL1LLJ95R.
        const std::uint32_t expected_words[4] = {0x3F0F3692U, 0x56C491EAU, 0x91B9F5BAU,
                                                 0xACE6AE1FU};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/Map.Map:PersistentLevel.Actor_1", words,
                                          nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);

        char key[kBase36BufferBytes];
        std::memset(key, 0x5A, sizeof(key));
        CHECK(uasset_ofpa_actor_key_base36("/Game/Map.Map:PersistentLevel.Actor_1", key, nullptr) ==
              UASSET_OK);
        CHECK(base36_text(key) == "3QEBH505691Z3P9SLL1LLJ95R");
        CHECK(std::strlen(key) == kBase36Characters);
        CHECK(uasset_ofpa_actor_key_base36("/GAME/MAP.MAP:PERSISTENTLEVEL.ACTOR_1", key, nullptr) ==
              UASSET_OK);
        CHECK(base36_text(key) == "3QEBH505691Z3P9SLL1LLJ95R");
    }
    {
        // Spec 20.1 §1.5 table rows (GUID words and Base36).
        struct ActorVector {
            const char* path;
            std::uint32_t words[4];
            const char* base36;
        };
        const ActorVector vectors[] = {
            {"/Game/Maps/World.World:PersistentLevel.MyActor",
             {0x8B0C3F3FU, 0x8C2C3831U, 0x57F38668U, 0x50BD4070U},
             "88CMQ9UJI5YJQAOO20PYQKG34"},
            {"/Temp/UEDPIE_0_World.World:PersistentLevel.Actor_2",
             {0x655D0AC7U, 0xC37D3BE1U, 0x4EA07DB3U, 0x80E2D70EU},
             "6018UMRIH9O33Q5HYOPEAZ572"},
            {"/Game/Map.Map:PersistentLevel.Actor",
             {0x7C010948U, 0x2B29F7B5U, 0x0E61EDE5U, 0x5E940EFAU},
             "7CADJPJ5YI8SQYJTNH97MNRWA"},
        };
        for (const ActorVector& vector : vectors) {
            std::uint32_t words[4] = {0U, 0U, 0U, 0U};
            CHECK(uasset_ofpa_actor_path_guid(vector.path, words, nullptr) == UASSET_OK);
            CHECK(words[0] == vector.words[0] && words[1] == vector.words[1] &&
                  words[2] == vector.words[2] && words[3] == vector.words[3]);
            CHECK(guid_base36(words) == vector.base36);
        }
        // Empty-string vector: MD5 over the bare FString (length 1, NUL).
        const std::uint32_t empty_words[4] = {0xC35BB53EU, 0x833E77B2U, 0xCE1650A3U, 0xC257C7D1U};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("", words, nullptr) == UASSET_OK);
        CHECK(words[0] == empty_words[0] && words[1] == empty_words[1] &&
              words[2] == empty_words[2] && words[3] == empty_words[3]);
        CHECK(guid_base36(words) == "BKD4DNIJ2PCD8OGB94X0433DD");
        char empty_key[kBase36BufferBytes];
        CHECK(uasset_ofpa_actor_key_base36("", empty_key, nullptr) == UASSET_OK);
        CHECK(base36_text(empty_key) == "BKD4DNIJ2PCD8OGB94X0433DD");
    }
    {
        const std::uint32_t expected_words[4] = {0xE20C6464U, 0x2ECF3FD7U, 0x1B4A0F26U,
                                                 0xACD4D968U};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/UPPER.Case:Actor", words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);
        CHECK(guid_base36(words) == "DDRV6JAUDSXGN0ZCADJQMFC6G");
    }
    {
        const std::uint32_t expected_words[4] = {0x4CE48CBFU, 0x9D53AC37U, 0x040C0886U,
                                                 0x39CAD38EU};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/\xC3\xA9", words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);
        CHECK(guid_base36(words) == "4JVP86JEMGJTTS5L4QGA9K13I");
    }
    {
        const std::uint32_t zero_words[4] = {0U, 0U, 0U, 0U};
        CHECK(guid_base36(zero_words) == "0000000000000000000000000");
        const std::uint32_t max_words[4] = {0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU};
        CHECK(guid_base36(max_words) == "F5LXX1ZZ5PNORYNQGLHZMSP33");
        const std::uint32_t mixed_words[4] = {0x04030201U, 0x08070605U, 0x0C0B0A09U, 0x100F0E0DU};
        CHECK(guid_base36(mixed_words) == "08JT1NFLRF4W1N59PI386U5N1");
    }
}

void test_actor_package_path_splits() {
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_ofpa_actor_path_guid("/Game/Map.Map:PersistentLevel.Actor_1", words, nullptr) ==
          UASSET_OK);
    const std::string key = guid_base36(words);
    CHECK(key == "3QEBH505691Z3P9SLL1LLJ95R");

    uasset_string path = {nullptr, 0U};
    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "Map", UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 0U, &path,
                                         nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/Maps/Map/3Q/EB/H505691Z3P9SLL1LLJ95R");
    uasset_string_release(&path);

    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "Map", UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                         nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/Maps/Map/3/QE/BH505691Z3P9SLL1LLJ95R");
    uasset_string_release(&path);

    // Spec 20.1 §1.5 remaining rows (Original and Reduced splits).
    struct PathVector {
        const char* actor_path;
        const char* original_suffix;
        const char* reduced_suffix;
    };
    const PathVector vectors[] = {
        {"/Game/Maps/World.World:PersistentLevel.MyActor", "/88/CM/Q9UJI5YJQAOO20PYQKG34",
         "/8/8C/MQ9UJI5YJQAOO20PYQKG34"},
        {"/Temp/UEDPIE_0_World.World:PersistentLevel.Actor_2", "/60/18/UMRIH9O33Q5HYOPEAZ572",
         "/6/01/8UMRIH9O33Q5HYOPEAZ572"},
        {"/Game/Map.Map:PersistentLevel.Actor", "/7C/AD/JPJ5YI8SQYJTNH97MNRWA",
         "/7/CA/DJPJ5YI8SQYJTNH97MNRWA"},
    };
    for (const PathVector& vector : vectors) {
        CHECK(uasset_ofpa_actor_package_path(vector.actor_path, "/Game/", "Maps/", "Map",
                                             UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 0U, &path,
                                             nullptr) == UASSET_OK);
        CHECK(path.data != nullptr &&
              std::string(path.data, path.length) ==
                  std::string("/Game/__ExternalActors__/Maps/Map") + vector.original_suffix);
        uasset_string_release(&path);
        CHECK(uasset_ofpa_actor_package_path(vector.actor_path, "/Game/", "Maps/", "Map",
                                             UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                             nullptr) == UASSET_OK);
        CHECK(path.data != nullptr &&
              std::string(path.data, path.length) ==
                  std::string("/Game/__ExternalActors__/Maps/Map") + vector.reduced_suffix);
        uasset_string_release(&path);
    }
}

void test_packaging_scheme_policy() {
    std::uint32_t scheme = 9U;
    // Default Reduced when gate >= 16 and no stored property.
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 16, 0U, &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 100, 0U, &scheme, nullptr) ==
              UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    // Older or absent gate loads Original.
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 15, 0U, &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL);
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 0U, 0, 0U, &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL);
    // Stored value wins when present (new packages may persist either scheme).
    CHECK(uasset_ofpa_resolve_packaging_scheme(1U, UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 1U, 20,
                                               0U, &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL);
    CHECK(uasset_ofpa_resolve_packaging_scheme(1U, UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, 0, 0U,
                                               &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    // Conversion forces Reduced regardless of stored/old gate.
    CHECK(uasset_ofpa_resolve_packaging_scheme(1U, UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 1U, 10,
                                               1U, &scheme, nullptr) == UASSET_OK &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    // Invalid stored value or output fails closed.
    const std::uint32_t sentinel = scheme;
    CHECK(uasset_ofpa_resolve_packaging_scheme(1U, 2U, 1U, 20, 0U, &scheme, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          scheme == sentinel);
    CHECK(uasset_ofpa_resolve_packaging_scheme(0U, 0U, 1U, 20, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_spatial_cell_name_and_guid() {
    {
        uasset_string name = {nullptr, 0U};
        CHECK(uasset_world_partition_format_cell_name("World", "Grid", -1, 0, -3, 1U, 0xAU, 1U,
                                                      0xFFFFFFFFU, &name, nullptr) == UASSET_OK);
        CHECK(name.data != nullptr &&
              std::string(name.data, name.length) == "World_Grid_L-3_X-1_Y0_DLA_CBFFFFFFFF");
        uasset_string_release(&name);
        CHECK(uasset_world_partition_format_cell_name("Map", "MainGrid", 1, -2, 3, 1U, 0xAABBCCDDU,
                                                      1U, 0x11223344U, &name,
                                                      nullptr) == UASSET_OK);
        CHECK(name.data != nullptr && std::string(name.data, name.length) ==
                                          "Map_MainGrid_L3_X1_Y-2_DLAABBCCDD_CB11223344");
        uasset_string_release(&name);
        CHECK(uasset_world_partition_format_cell_name("Map", "Grid", 0, 0, 0, 0U, 0U, 0U, 0U, &name,
                                                      nullptr) == UASSET_OK);
        CHECK(name.data != nullptr && std::string(name.data, name.length) == "Map_Grid_L0_X0_Y0");
        uasset_string_release(&name);
    }
    {
        // Spec 20.1 §1.5 SH1..SH4 vectors.
        struct CellGuidVector {
            const char* grid;
            std::int64_t x, y, z;
            std::uint32_t data_layer, content_bundle;
            std::int32_t cell_size;
            std::uint32_t words[4];
        };
        const CellGuidVector vectors[] = {
            {"MainGrid",
             0,
             0,
             0,
             0U,
             0U,
             12800,
             {0xA27D2996U, 0x3D72508FU, 0xD0A72A2DU, 0x90609857U}},
            {"GridA",
             -3,
             7,
             1,
             0x0000ABCDU,
             0x12345678U,
             25600,
             {0xD69AAD78U, 0x21A5FCF8U, 0xBE5FEA73U, 0xFAA0C7DFU}},
            {"MainGrid",
             2147483648LL,
             -1,
             -2,
             0U,
             0U,
             3200,
             {0x876C8112U, 0xFB6A4226U, 0x46B87616U, 0x6CEE9601U}},
            {"GridA",
             1000,
             -2000,
             3,
             0x000000FFU,
             0U,
             512,
             {0x0E5FE54EU, 0xBE6D99A6U, 0x396E177EU, 0x2790524FU}},
        };
        for (const CellGuidVector& vector : vectors) {
            std::uint32_t words[4] = {0U, 0U, 0U, 0U};
            CHECK(uasset_world_partition_spatial_cell_guid(
                      vector.grid, vector.x, vector.y, vector.z, vector.data_layer,
                      vector.content_bundle, vector.cell_size, words, nullptr) == UASSET_OK);
            CHECK(words[0] == vector.words[0] && words[1] == vector.words[1] &&
                  words[2] == vector.words[2] && words[3] == vector.words[3]);
        }
        // Grid name is lowercased before hashing; Base36 of the SH1/SH4 results.
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_world_partition_spatial_cell_guid("maingrid", 0, 0, 0, 0U, 0U, 12800, words,
                                                       nullptr) == UASSET_OK);
        CHECK(words[0] == 0xA27D2996U && words[3] == 0x90609857U);
        CHECK(guid_base36(words) == "9MB6GB3X47LVFNKYCM3H9EJPZ");
        CHECK(uasset_world_partition_spatial_cell_guid("GRIDA", 1000, -2000, 3, 0x000000FFU, 0U,
                                                       512, words, nullptr) == UASSET_OK);
        CHECK(words[0] == 0x0E5FE54EU && words[3] == 0x2790524FU);
        CHECK(guid_base36(words) == "0UMWR5FIG5FDZ92U9KOX4QX5B");
    }
    {
        // Spec 20.1 §1.5 coordinate and cell-name fixtures.
        uasset_string name = {nullptr, 0U};
        CHECK(uasset_world_partition_format_cell_name("TestWorld", "MainGrid", 0, 0, 0, 0U, 0U, 0U,
                                                      0U, &name, nullptr) == UASSET_OK);
        CHECK(name.data != nullptr &&
              std::string(name.data, name.length) == "TestWorld_MainGrid_L0_X0_Y0");
        uasset_string_release(&name);
        CHECK(uasset_world_partition_format_cell_name("TestWorld", "GridA", -3, 7, 1, 1U,
                                                      0x0000ABCDU, 1U, 0xA1B2C3D4U, &name,
                                                      nullptr) == UASSET_OK);
        CHECK(name.data != nullptr &&
              std::string(name.data, name.length) == "TestWorld_GridA_L1_X-3_Y7_DLABCD_CBA1B2C3D4");
        uasset_string_release(&name);
        CHECK(uasset_world_partition_format_cell_name("World", "MainGrid", 2147483648LL, -1, -2, 0U,
                                                      0U, 0U, 0U, &name, nullptr) == UASSET_OK);
        CHECK(name.data != nullptr &&
              std::string(name.data, name.length) == "World_MainGrid_L-2_X2147483648_Y-1");
        uasset_string_release(&name);
    }
}

void test_runtime_hash_set_cell_guid() {
    // Spec 20.1 §1.5 RH1/RH2 vectors.
    const std::uint32_t zero_guid[4] = {0U, 0U, 0U, 0U};
    const std::uint32_t bundle_guid[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_world_partition_runtime_cell_guid("Cell_0_0", 0U, zero_guid, "MainGrid", 0, 25600,
                                                   words, nullptr) == UASSET_OK);
    CHECK(words[0] == 0x72C725D0U && words[1] == 0x9A80FC27U && words[2] == 0xFB952E2DU &&
          words[3] == 0x08CAED03U);
    CHECK(uasset_world_partition_runtime_cell_guid("Cell_1_2", 0xDEADBEEFU, bundle_guid, "MainGrid",
                                                   1, 51200, words, nullptr) == UASSET_OK);
    CHECK(words[0] == 0x59F9E8A2U && words[1] == 0xFF27F702U && words[2] == 0x66B884B7U &&
          words[3] == 0x38AF02C2U);
    // Argument validation and case folding of FString fields.
    CHECK(uasset_world_partition_runtime_cell_guid(nullptr, 0U, zero_guid, "MainGrid", 0, 25600,
                                                   words,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_world_partition_runtime_cell_guid("Cell_0_0", 0U, nullptr, "MainGrid", 0, 25600,
                                                   words,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    // CellNameID and partition Name are hashed with stored casing (no folding).
    CHECK(uasset_world_partition_runtime_cell_guid("cell_0_0", 0U, zero_guid, "MainGrid", 0, 25600,
                                                   words, nullptr) == UASSET_OK);
    CHECK(words[0] != 0x72C725D0U);
}

void test_content_bundle_and_edl_paths() {
    const char* actor = "/Game/Map.Map:PersistentLevel.Actor_1";
    uasset_string path = {nullptr, 0U};
    CHECK(uasset_ofpa_content_bundle_actor_path("/Game/__ExternalActors__", "GUID-1", "Maps/Map",
                                                actor, UASSET_OFPA_PACKAGING_SCHEME_REDUCED, &path,
                                                nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map/3/QE/BH505691Z3P9SLL1LLJ95R");
    uasset_string_release(&path);
    CHECK(uasset_ofpa_content_bundle_actor_path("/Game/__ExternalActors__", "GUID-1", "Maps/Map",
                                                actor, UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, &path,
                                                nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map/3Q/EB/H505691Z3P9SLL1LLJ95R");
    uasset_string_release(&path);
    CHECK(uasset_ofpa_edl_actor_path("/Game/__ExternalActors__", "GUID-2", "Maps", "Map", actor,
                                     UASSET_OFPA_PACKAGING_SCHEME_REDUCED, &path,
                                     nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/EDL/GUID-2/Maps/Map/3/QE/BH505691Z3P9SLL1LLJ95R");
    uasset_string_release(&path);
    // Empty segments and invalid scheme fail closed.
    CHECK(uasset_ofpa_content_bundle_actor_path("/Game/__ExternalActors__", "", "Maps/Map", actor,
                                                UASSET_OFPA_PACKAGING_SCHEME_REDUCED, &path,
                                                nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_ofpa_edl_actor_path("/Game/__ExternalActors__", "GUID-2", "", "Map", actor,
                                     UASSET_OFPA_PACKAGING_SCHEME_REDUCED, &path,
                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_ofpa_edl_actor_path("/Game/__ExternalActors__", "GUID-2", "Maps", "Map", actor, 7U,
                                     &path, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    // Content-bundle compact hash: GetTypeHash(FGuid) low 32 bits, zero for invalid GUID.
    const std::uint32_t guid_words[4] = {0x04030201U, 0x08070605U, 0x0C0B0A09U, 0x100F0E0DU};
    std::uint32_t hash = 1U;
    CHECK(uasset_world_partition_guid_type_hash(guid_words, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0x3A7AFCFCU);
    const std::uint32_t zero_guid[4] = {0U, 0U, 0U, 0U};
    hash = 1U;
    CHECK(uasset_world_partition_guid_type_hash(zero_guid, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0U);
    CHECK(uasset_world_partition_guid_type_hash(nullptr, &hash, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_cityhash64_vectors() {
    std::uint64_t hash = 0U;
    CHECK(uasset_world_partition_cityhash64(nullptr, 0U, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0x9AE16A3B2F90404FULL);
    const std::uint8_t empty_input[1] = {0U};
    CHECK(uasset_world_partition_cityhash64(empty_input, 0U, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0x9AE16A3B2F90404FULL);

    const std::uint32_t guid_words[4] = {0x04030201U, 0x08070605U, 0x0C0B0A09U, 0x100F0E0DU};
    const std::uint8_t guid_bytes[16] = {1U, 2U,  3U,  4U,  5U,  6U,  7U,  8U,
                                         9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U};
    CHECK(uasset_world_partition_guid_cityhash64(guid_words, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0x4C37B8BD3A7AFCFCULL);
    const std::uint32_t content_bundle_hash = static_cast<std::uint32_t>(hash & 0xFFFFFFFFU);
    CHECK(content_bundle_hash == 0x3A7AFCFCU);

    const std::uint8_t seeded_input[] = {'A', 'c', 't', 'o', 'r'};
    CHECK(uasset_world_partition_cityhash64_with_seeds(seeded_input, sizeof(seeded_input), 123U,
                                                       456U, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0xEBDF6640BBCC264DULL);
    CHECK(uasset_world_partition_cityhash64_with_seed(
              guid_bytes, sizeof(guid_bytes), 0x07FE25948822802AULL, &hash, nullptr) == UASSET_OK);
    CHECK(hash == 0xD23D1291516935DEULL);
}

void test_argument_fail_closed_outputs() {
    {
        std::uint32_t words[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
        const std::uint32_t sentinel[4] = {words[0], words[1], words[2], words[3]};
        CHECK(uasset_ofpa_actor_path_guid(nullptr, words, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(words, sentinel, sizeof(words)) == 0);
        CHECK(uasset_ofpa_actor_path_guid("", words, nullptr) == UASSET_OK);
        CHECK(uasset_ofpa_actor_path_guid("/Game/Actor", nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        for (std::size_t i = 0U; i < 4U; ++i) {
            words[i] = sentinel[i];
        }
        CHECK(uasset_ofpa_actor_path_guid("\xFF", words, nullptr) != UASSET_OK);
        CHECK(std::memcmp(words, sentinel, sizeof(words)) == 0);
    }
    {
        char buffer[kBase36BufferBytes];
        std::memset(buffer, 'x', sizeof(buffer));
        const std::uint32_t words[4] = {1U, 2U, 3U, 4U};
        CHECK(uasset_world_partition_guid_base36(nullptr, buffer, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(buffer[0] == 'x');
        CHECK(uasset_world_partition_guid_base36(words, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_world_partition_guid_base36(words, buffer, nullptr) == UASSET_OK);
        CHECK(base36_text(buffer).size() == kBase36Characters);
    }
    {
        char sentinel_text[] = "keep";
        uasset_string name = {sentinel_text, 4U};
        CHECK(uasset_world_partition_format_cell_name(nullptr, "Grid", 0, 0, 0, 0U, 0U, 0U, 0U,
                                                      &name,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(name.data == sentinel_text && name.length == 4U);
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_world_partition_spatial_cell_guid(nullptr, 0, 0, 0, 0U, 0U, 0, words,
                                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

} // namespace

int main() {
    test_actor_path_md5_guid_and_base36();
    test_packaging_scheme_policy();
    test_actor_package_path_splits();
    test_spatial_cell_name_and_guid();
    test_runtime_hash_set_cell_guid();
    test_content_bundle_and_edl_paths();
    test_cityhash64_vectors();
    test_argument_fail_closed_outputs();
    if (GFailures == 0) {
        std::printf("[PASS] unit.world_partition_naming_algorithm\n");
        return 0;
    }
    std::fprintf(stderr, "%d world partition naming algorithm check(s) failed\n", GFailures);
    return 1;
}
