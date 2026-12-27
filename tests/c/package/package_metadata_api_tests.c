// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

#include <stdio.h>
#include <string.h>

#define REQUIRE(x)                                                                                 \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #x);                                             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static int expect_string(const uasset_string* value, const char* expected) {
    return value->data != NULL && value->length == strlen(expected) &&
           memcmp(value->data, expected, value->length) == 0;
}

int main(void) {
    uasset_error error;
    const uasset_custom_version_key key_a = {0x11112222U, 0x33334444U, 0x55556666U, 0x77778888U};
    const uasset_custom_version_key key_b = {0xAAAABBBBU, 0xCCCCDDDDU, 0xEEEEFFFFU, 0x01020304U};

    /* Custom version registration extension API (ENG-CV-010). */
    REQUIRE(uasset_custom_version_register(key_a, "TestCustomVersionKey", 2, 1, &error) ==
            UASSET_OK);
    REQUIRE(uasset_custom_version_register(key_a, "TestCustomVersionKey", 2, 1, NULL) == UASSET_OK);
    REQUIRE(uasset_custom_version_register(key_a, "OtherName", 2, 1, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_custom_version_register(key_a, "TestCustomVersionKey", 3, 1, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_custom_version_register(key_a, NULL, 2, 1, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_custom_version_register(key_a, "", 2, 1, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(error.no_output == 1U);

    uasset_package* package = uasset_package_create(&error);
    REQUIRE(package != NULL);
    uint8_t found = 0;
    int32_t version = -99;
    REQUIRE(uasset_package_declare_custom_version(package, key_a, 2, &error) == UASSET_OK);
    REQUIRE(uasset_package_declare_custom_version(package, key_a, 3, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_declare_custom_version(package, key_b, 2, &error) == UASSET_OK);
    {
        uasset_package* bounded = uasset_package_create(&error);
        REQUIRE(bounded != NULL);
        REQUIRE(uasset_package_declare_custom_version(bounded, key_a, 3, &error) ==
                UASSET_ERROR_UNSUPPORTED_VERSION);
        REQUIRE(error.no_output == 1U);
        REQUIRE(strstr(error.limit, "latest_supported=2") != NULL);
        REQUIRE(strstr(error.path, "TestCustomVersionKey") != NULL);
        uasset_package_release(bounded);
    }
    REQUIRE(uasset_package_find_custom_version(package, key_a, &found, &version, &error) ==
            UASSET_OK);
    REQUIRE(found == 1 && version == 2);

    uasset_custom_version_info version_info;
    uasset_string key_text = {0};
    uasset_string friendly = {0};
    uasset_string registered_name = {0};
    int found_registered_entry = 0;
    for (uint32_t i = 0; i < uasset_package_custom_version_count(package); ++i) {
        REQUIRE(uasset_package_get_custom_version(package, i, &version_info, &key_text, &friendly,
                                                  &registered_name, &error) == UASSET_OK);
        if (version_info.key_a == key_a.a && version_info.key_b == key_a.b &&
            version_info.key_c == key_a.c && version_info.key_d == key_a.d) {
            REQUIRE(version_info.is_registered == 1U);
            REQUIRE(expect_string(&registered_name, "TestCustomVersionKey"));
            found_registered_entry = 1;
        } else {
            REQUIRE(version_info.is_registered == 0U);
            REQUIRE(registered_name.data != NULL && registered_name.length == 0U);
        }
        uasset_string_release(&key_text);
        uasset_string_release(&friendly);
        uasset_string_release(&registered_name);
    }
    REQUIRE(found_registered_entry == 1);

    uint8_t* bytes = NULL;
    size_t byte_count = 0;
    REQUIRE(uasset_package_write_memory(package, NULL, &bytes, &byte_count, &error) == UASSET_OK);
    uasset_package_release(package);

    /* Registering key_b with a lower bound then loading the package rejects it. */
    REQUIRE(uasset_custom_version_register(key_b, "BoundedCustomVersionKey", 1, 1, &error) ==
            UASSET_OK);
    uasset_error open_error;
    uasset_package* reopened = uasset_package_open_memory(bytes, byte_count, NULL, &open_error);
    REQUIRE(reopened == NULL);
    REQUIRE(open_error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
    REQUIRE(open_error.no_output == 1U);
    REQUIRE(strstr(open_error.message, "BoundedCustomVersionKey") != NULL);
    REQUIRE(strstr(open_error.limit, "latest_supported=1") != NULL);
    REQUIRE(strstr(open_error.path, "BoundedCustomVersionKey") != NULL);
    uasset_buffer_release(bytes);

    /* Path equality is case-insensitive while stored paths remain unchanged. */
    uint8_t equal = 0;
    REQUIRE(uasset_object_paths_equal("/Game/Asset.Asset", "/game/asset.asset", &equal, &error) ==
            UASSET_OK);
    REQUIRE(equal == 1U);
    REQUIRE(uasset_object_paths_equal("/Game/Asset.Asset", "/Game/Asset.Sub", &equal, &error) ==
            UASSET_OK);
    REQUIRE(equal == 0U);
    REQUIRE(uasset_object_paths_equal(NULL, "a", &equal, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_object_paths_equal("a", "a", NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    /* REG-005: extra dependency flag descriptor. */
    uasset_string flags = {0};
    REQUIRE(uasset_asset_registry_describe_extra_dependency_flags(0U, &flags, &error) == UASSET_OK);
    REQUIRE(expect_string(&flags, "None"));
    uasset_string_release(&flags);
    REQUIRE(uasset_asset_registry_describe_extra_dependency_flags(3U, &flags, &error) == UASSET_OK);
    REQUIRE(expect_string(&flags, "Build, PropagateManage"));
    uasset_string_release(&flags);
    REQUIRE(uasset_asset_registry_describe_extra_dependency_flags(0x103U, &flags, &error) ==
            UASSET_OK);
    REQUIRE(expect_string(&flags, "Build, PropagateManage, UNKNOWN_0x00000100"));
    uasset_string_release(&flags);
    REQUIRE(uasset_asset_registry_describe_extra_dependency_flags(0U, NULL, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);

    /* VER-007: engine version compatibility predicate. */
    uasset_engine_version_info compat;
    uasset_engine_version_info engine;
    memset(&compat, 0, sizeof compat);
    memset(&engine, 0, sizeof engine);
    compat.struct_size = (uint32_t)sizeof compat;
    engine.struct_size = (uint32_t)sizeof engine;
    uint8_t compatible = 0;
    compat.major = 5;
    compat.minor = 8;
    compat.patch = 0;
    compat.changelist = 360000U;
    engine.major = 5;
    engine.minor = 8;
    engine.patch = 1;
    engine.changelist = 360001U;
    REQUIRE(uasset_engine_version_is_compatible(&compat, &engine, &compatible, &error) ==
            UASSET_OK);
    REQUIRE(compatible == 1U);
    engine.changelist = 359999U;
    REQUIRE(uasset_engine_version_is_compatible(&compat, &engine, &compatible, &error) ==
            UASSET_OK);
    REQUIRE(compatible == 0U);
    engine.changelist = 360001U;
    engine.minor = 9;
    REQUIRE(uasset_engine_version_is_compatible(&compat, &engine, &compatible, &error) ==
            UASSET_OK);
    REQUIRE(compatible == 0U);
    compat.major = 0;
    compat.minor = 0;
    compat.changelist = 0U;
    engine.major = 5;
    REQUIRE(uasset_engine_version_is_compatible(&compat, &engine, &compatible, &error) ==
            UASSET_OK);
    REQUIRE(compatible == 0U);
    memset(&engine, 0, sizeof engine);
    engine.struct_size = (uint32_t)sizeof engine;
    REQUIRE(uasset_engine_version_is_compatible(&compat, &engine, &compatible, &error) ==
            UASSET_OK);
    REQUIRE(compatible == 1U);
    REQUIRE(uasset_engine_version_is_compatible(NULL, &engine, &compatible, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);

    printf("[PASS] integration.c.package_metadata_api\n");
    return 0;
}
