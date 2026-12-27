// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x)                                                                                 \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #x);                                             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

enum {
    kCustomVersionContainerOffset = 48,
    kCustomVersionCountSize = 4,
    kCustomVersionGuidSize = 16,
    kUnresolvedUpperRevision = 1000000,
    kNegativeRevision = -1,
    kBitsPerByte = 8,
    kByteMask = 0xFF
};

static void store_i32_le(uint8_t* out, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    for (unsigned int index = 0; index < kCustomVersionCountSize; ++index) {
        out[index] = (uint8_t)((raw >> (kBitsPerByte * index)) & kByteMask);
    }
}

int main(void) {
    /* Independent GUID words from the compatibility matrix. Plugin key is synthetic. */
    const uasset_custom_version_key world = {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
    const uasset_custom_version_key editor = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U};
    const uasset_custom_version_key plugin = {0xDECAFBADU, 0x12131415U, 0xABADBABEU, 0x87654321U};
    /* Optimized count + sorted GUID/int32 records, starting at byte 48 on the new target. */
    const uint8_t expected[] = {2,    0,    0,    0,    0xF4, 0x48, 0xD0, 0x1E, 0x68, 0x4C, 0x2E,
                                0x2F, 0xA4, 0x53, 0xD0, 0x89, 0x2D, 0x10, 0x8F, 0xF1, 0,    0,
                                0,    0,    0xAD, 0xFB, 0xCA, 0xDE, 0x15, 0x14, 0x13, 0x12, 0xBE,
                                0xBA, 0xAD, 0xAB, 0x21, 0x43, 0x65, 0x87, 0xFE, 0xFF, 0xFF, 0xFF};
    uasset_error error;
    uasset_package* p = uasset_package_create(&error);
    uint8_t found = 99;
    int32_t value = 99;
    REQUIRE(p != NULL);
    {
        uasset_package* unbounded = uasset_package_create(&error);
        REQUIRE(unbounded != NULL);
        REQUIRE(uasset_package_declare_custom_version(unbounded, editor, kNegativeRevision,
                                                      &error) == UASSET_OK);
        REQUIRE(uasset_package_find_custom_version(unbounded, editor, &found, &value, &error) ==
                UASSET_OK);
        REQUIRE(found == 1 && value == kNegativeRevision);
        uasset_package_release(unbounded);
    }
    {
        uasset_package* unbounded = uasset_package_create(&error);
        REQUIRE(unbounded != NULL);
        REQUIRE(uasset_package_declare_custom_version(unbounded, editor, kUnresolvedUpperRevision,
                                                      &error) == UASSET_OK);
        REQUIRE(uasset_package_find_custom_version(unbounded, editor, &found, &value, &error) ==
                UASSET_OK);
        REQUIRE(found == 1 && value == kUnresolvedUpperRevision);
        uasset_package_release(unbounded);
    }
    REQUIRE(uasset_package_find_custom_version(p, world, &found, &value, &error) == UASSET_OK);
    REQUIRE(found == 0 && value == 0);
    REQUIRE(uasset_package_find_custom_version(NULL, world, &found, &value, NULL) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_find_custom_version(p, world, NULL, &value, NULL) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_find_custom_version(p, world, &found, NULL, NULL) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_declare_custom_version(NULL, world, 1, NULL) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_declare_custom_version(p, world, -1, &error) ==
            UASSET_ERROR_MALFORMED_STRUCTURE);
    REQUIRE(error.has_custom_version == 1U);
    REQUIRE(error.has_custom_version_bound == 1U);
    REQUIRE(error.custom_version_key_words[0] == world.a);
    REQUIRE(error.custom_version_key_words[1] == world.b);
    REQUIRE(error.custom_version_key_words[2] == world.c);
    REQUIRE(error.custom_version_key_words[3] == world.d);
    REQUIRE(error.custom_version_stored == -1);
    REQUIRE(error.custom_version_bound == 0);
    REQUIRE(uasset_package_declare_custom_version(p, world, 2, &error) ==
            UASSET_ERROR_UNSUPPORTED_VERSION);
    REQUIRE(error.has_custom_version == 1U);
    REQUIRE(error.has_custom_version_bound == 1U);
    REQUIRE(error.custom_version_key_words[0] == world.a);
    REQUIRE(error.custom_version_stored == 2);
    REQUIRE(error.custom_version_bound == 1);
    REQUIRE(uasset_package_custom_version_count(p) == 0);
    REQUIRE(uasset_package_declare_custom_version(p, plugin, -2, NULL) == UASSET_OK);
    REQUIRE(uasset_package_declare_custom_version(p, world, 0, &error) == UASSET_OK);
    REQUIRE(error.code == UASSET_OK);
    REQUIRE(error.has_custom_version == 0U);
    REQUIRE(error.has_custom_version_bound == 0U);
    REQUIRE(error.custom_version_key_words[0] == 0U);
    REQUIRE(error.custom_version_stored == 0);
    REQUIRE(error.custom_version_bound == 0);
    REQUIRE(error.custom_version_reserved[0] == 0U);
    REQUIRE(uasset_package_declare_custom_version(p, world, 0, NULL) == UASSET_OK);
    REQUIRE(uasset_package_declare_custom_version(p, world, 1, NULL) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(uasset_package_custom_version_count(p) == 2);

    uint8_t *bytes = NULL, *rewritten = NULL;
    size_t length = 0, rewritten_length = 0;
    REQUIRE(uasset_package_write_memory(p, NULL, &bytes, &length, &error) == UASSET_OK);
    REQUIRE(length >= kCustomVersionContainerOffset + sizeof(expected));
    REQUIRE(memcmp(bytes + kCustomVersionContainerOffset, expected, sizeof(expected)) == 0);
    {
        uint8_t* malformed = (uint8_t*)malloc(length);
        REQUIRE(malformed != NULL);
        if (malformed != NULL) {
            memcpy(malformed, bytes, length);
            const size_t world_version_offset =
                kCustomVersionContainerOffset + kCustomVersionCountSize + kCustomVersionGuidSize;
            store_i32_le(malformed + world_version_offset, kNegativeRevision);
            uasset_error malformed_error;
            uasset_package* rejected =
                uasset_package_open_memory(malformed, length, NULL, &malformed_error);
            REQUIRE(rejected == NULL);
            REQUIRE(malformed_error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
            REQUIRE(malformed_error.no_output == 1U);
            REQUIRE(malformed_error.path[0] != '\0');
            REQUIRE(strstr(malformed_error.path, "WorldSettingVer") != NULL);
            REQUIRE(strstr(malformed_error.limit, "minimum=0") != NULL);
            REQUIRE(malformed_error.has_custom_version == 1U);
            REQUIRE(malformed_error.has_custom_version_bound == 1U);
            REQUIRE(malformed_error.custom_version_key_words[0] == world.a);
            REQUIRE(malformed_error.custom_version_key_words[1] == world.b);
            REQUIRE(malformed_error.custom_version_key_words[2] == world.c);
            REQUIRE(malformed_error.custom_version_key_words[3] == world.d);
            REQUIRE(malformed_error.custom_version_stored == kNegativeRevision);
            REQUIRE(malformed_error.custom_version_bound == 0);

            store_i32_le(malformed + world_version_offset, 2);
            uasset_error newer_error;
            uasset_package* newer_rejected =
                uasset_package_open_memory(malformed, length, NULL, &newer_error);
            REQUIRE(newer_rejected == NULL);
            REQUIRE(newer_error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
            REQUIRE(newer_error.has_custom_version == 1U);
            REQUIRE(newer_error.has_custom_version_bound == 1U);
            REQUIRE(newer_error.custom_version_key_words[0] == world.a);
            REQUIRE(newer_error.custom_version_key_words[3] == world.d);
            REQUIRE(newer_error.custom_version_stored == 2);
            REQUIRE(newer_error.custom_version_bound == 1);
            free(malformed);
        }
    }
    uasset_export_info ex = {0};
    uint32_t index = 0;
    ex.first_export_dependency = -1;
    REQUIRE(uasset_package_add_export(p, &ex, NULL, 0, &index, &error) == UASSET_OK);
    REQUIRE(uasset_package_declare_custom_version(p, world, 0, &error) ==
            UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_release(p);

    uasset_open_options open_options;
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1;
    p = uasset_package_open_memory(bytes, length, &open_options, &error);
    REQUIRE(p != NULL);
    REQUIRE(uasset_package_find_custom_version(p, world, &found, &value, &error) == UASSET_OK);
    REQUIRE(found == 1 && value == 0);
    REQUIRE(uasset_package_find_custom_version(p, plugin, &found, &value, &error) == UASSET_OK);
    REQUIRE(found == 1 && value == -2);
    REQUIRE(uasset_package_declare_custom_version(p, plugin, 7, &error) ==
            UASSET_ERROR_UNSUPPORTED_OPERATION);
    int saw_unknown = 0;
    for (uint32_t i = 0; i < uasset_package_diagnostic_count(p); ++i) {
        uasset_severity severity;
        uasset_string message = {0};
        REQUIRE(uasset_package_get_diagnostic(p, i, &severity, &message, &error) == UASSET_OK);
        REQUIRE(error.code == UASSET_OK);
        REQUIRE(error.has_custom_version == 0U);
        if (severity == UASSET_SEVERITY_WARNING &&
            strstr(message.data, "Unknown custom version GUID") != NULL) {
            ++saw_unknown;
            uasset_diagnostic_info info;
            memset(&info, 0x5A, sizeof(info));
            uasset_string category = {0};
            uasset_string section = {0};
            uasset_string detail_message = {0};
            uasset_error detail_error;
            memset(&detail_error, 0xAA, sizeof(detail_error));
            REQUIRE(uasset_package_get_diagnostic_detail(p, i, &info, &category, &section,
                                                         &detail_message,
                                                         &detail_error) == UASSET_OK);
            REQUIRE(info.struct_size == (uint32_t)sizeof(uasset_diagnostic_info));
            REQUIRE(info.severity == UASSET_SEVERITY_WARNING);
            REQUIRE(info.has_custom_version == 1U);
            REQUIRE(info.has_custom_version_bound == 0U);
            REQUIRE(info.custom_version_key_words[0] == plugin.a);
            REQUIRE(info.custom_version_key_words[1] == plugin.b);
            REQUIRE(info.custom_version_key_words[2] == plugin.c);
            REQUIRE(info.custom_version_key_words[3] == plugin.d);
            REQUIRE(info.custom_version_stored == -2);
            REQUIRE(info.custom_version_bound == 0);
            REQUIRE(info.custom_version_reserved[0] == 0U && info.custom_version_reserved[1] == 0U);
            uasset_string_release(&category);
            uasset_string_release(&section);
            uasset_string_release(&detail_message);
        }
        uasset_string_release(&message);
    }
    REQUIRE(saw_unknown == 1);
    REQUIRE(uasset_package_write_memory(p, NULL, &rewritten, &rewritten_length, &error) ==
            UASSET_OK);
    REQUIRE(length == rewritten_length && memcmp(bytes, rewritten, length) == 0);
    uasset_buffer_release(rewritten);
    uasset_buffer_release(bytes);
    uasset_package_release(p);
    return 0;
}
