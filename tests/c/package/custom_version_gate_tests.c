// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>

#include <stdio.h>

#define REQUIRE(x)                                                                                 \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #x);                                             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    const uasset_custom_version_key world = {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
    const uasset_custom_version_key editor = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
    const int32_t world_latest = 1;
    const int32_t editor_negative = -1;
    const uint8_t sentinel_uint8 = 99U;
    uasset_error error;
    uasset_package* package = uasset_package_create(&error);
    REQUIRE(package != NULL);
    REQUIRE(uasset_package_declare_custom_version(package, world, world_latest, &error) ==
            UASSET_OK);
    REQUIRE(uasset_package_declare_custom_version(package, editor, editor_negative, &error) ==
            UASSET_OK);

    uint8_t at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(package, world, world_latest, &at_least,
                                                   &error) == UASSET_OK);
    REQUIRE(at_least == 1U);

    at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(package, world, world_latest + 1, &at_least,
                                                   &error) == UASSET_OK);
    REQUIRE(at_least == 0U);

    at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(package, editor, editor_negative, &at_least,
                                                   &error) == UASSET_OK);
    REQUIRE(at_least == 1U);
    at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(package, editor, 0, &at_least, &error) ==
            UASSET_OK);
    REQUIRE(at_least == 0U);

    at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(NULL, world, world_latest, &at_least, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(at_least == sentinel_uint8);
    REQUIRE(uasset_package_custom_version_at_least(package, world, world_latest, NULL, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package* absent_package = uasset_package_create(&error);
    REQUIRE(absent_package != NULL);
    at_least = sentinel_uint8;
    REQUIRE(uasset_package_custom_version_at_least(absent_package, world, 0, &at_least, &error) ==
            UASSET_OK);
    REQUIRE(at_least == 0U);
    uasset_package_release(absent_package);
    uasset_package_release(package);
    return 0;
}
