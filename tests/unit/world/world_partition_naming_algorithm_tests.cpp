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
        const std::uint32_t expected_words[4] = {0x5DEDD828U, 0xD1CB7C43U, 0x1403E2D0U,
                                                 0xA58CB0EBU};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/Map.Map:PersistentLevel.Actor_1", words,
                                          nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);

        char key[kBase36BufferBytes];
        std::memset(key, 0x5A, sizeof(key));
        CHECK(uasset_ofpa_actor_key_base36("/Game/Map.Map:PersistentLevel.Actor_1", key, nullptr) ==
              UASSET_OK);
        CHECK(base36_text(key) == "5K6U13DYS1L4SFVIB861F35D7");
        CHECK(std::strlen(key) == kBase36Characters);
        CHECK(uasset_ofpa_actor_key_base36("/GAME/MAP.MAP:PERSISTENTLEVEL.ACTOR_1", key, nullptr) ==
              UASSET_OK);
        CHECK(base36_text(key) == "5K6U13DYS1L4SFVIB861F35D7");
    }
    {
        const std::uint32_t expected_words[4] = {0xE71443E3U, 0x69510CC3U, 0xBC879821U,
                                                 0x219C6A24U};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/UPPER.Case:Actor", words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);
        CHECK(guid_base36(words) == "DOHUVAPG6SE4Z2F5PPYL3KNC4");
    }
    {
        const std::uint32_t expected_words[4] = {0x3F6796A6U, 0xBA578950U, 0xEB4983C5U,
                                                 0xEBF4A54FU};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_ofpa_actor_path_guid("/Game/\xC3\xA9", words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);
        CHECK(guid_base36(words) == "3R4T0I3U1DHYQTB4Y879M52DR");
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
    CHECK(key == "5K6U13DYS1L4SFVIB861F35D7");

    uasset_string path = {nullptr, 0U};
    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "Map", UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL, 0U, &path,
                                         nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/Maps/Map/5K/6U/13DYS1L4SFVIB861F35D7");
    uasset_string_release(&path);

    CHECK(uasset_ofpa_actor_package_path("/Game/Map.Map:PersistentLevel.Actor_1", "/Game/", "Maps/",
                                         "Map", UASSET_OFPA_PACKAGING_SCHEME_REDUCED, 0U, &path,
                                         nullptr) == UASSET_OK);
    CHECK(path.data != nullptr &&
          std::string(path.data, path.length) ==
              "/Game/__ExternalActors__/Maps/Map/5/K6/U13DYS1L4SFVIB861F35D7");
    uasset_string_release(&path);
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
        const std::uint32_t expected_words[4] = {0xB321B5E6U, 0xADA05414U, 0x982D4DC9U,
                                                 0x7AF2ADEEU};
        std::uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_world_partition_spatial_cell_guid("Grid", 1, -2, 3, 0xAABBCCDDU, 0x11223344U,
                                                       25600, words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[1] == expected_words[1] &&
              words[2] == expected_words[2] && words[3] == expected_words[3]);
        CHECK(uasset_world_partition_spatial_cell_guid("GRID", 1, -2, 3, 0xAABBCCDDU, 0x11223344U,
                                                       25600, words, nullptr) == UASSET_OK);
        CHECK(words[0] == expected_words[0] && words[3] == expected_words[3]);
        CHECK(uasset_world_partition_spatial_cell_guid("MainGrid", 0, 0, 0, 0U, 0U, 0, words,
                                                       nullptr) == UASSET_OK);
        CHECK(words[0] == 0x00FD0F2AU && words[1] == 0xE821EF74U && words[2] == 0x768D2D68U &&
              words[3] == 0xA0C3DF5AU);
    }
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
        CHECK(uasset_ofpa_actor_path_guid("", words, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(words, sentinel, sizeof(words)) == 0);
        CHECK(uasset_ofpa_actor_path_guid("/Game/Actor", nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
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
    test_cityhash64_vectors();
    test_argument_fail_closed_outputs();
    if (GFailures == 0) {
        std::printf("[PASS] unit.world_partition_naming_algorithm\n");
        return 0;
    }
    std::fprintf(stderr, "%d world partition naming algorithm check(s) failed\n", GFailures);
    return 1;
}
