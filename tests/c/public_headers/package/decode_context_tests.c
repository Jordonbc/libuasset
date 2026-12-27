// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/decode_context.h>

#include <stdint.h>
#include <string.h>

int main(void) {
    uasset_decode_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    uint32_t missing = 99U;
    if (uasset_decode_context_find_missing(&context, &missing, NULL) != UASSET_OK ||
        missing != (uint32_t)UASSET_DECODE_CONTEXT_MISSING_FILE_VERSION_UE4) {
        return 1;
    }
    missing = 99U;
    if (uasset_decode_context_find_missing(NULL, &missing, NULL) != UASSET_ERROR_INVALID_ARGUMENT) {
        return 1;
    }
    uint8_t complete = 0U;
    uasset_decode_context untouched;
    memset(&untouched, 0x5A, sizeof(untouched));
    const uasset_decode_context before = untouched;
    if (uasset_package_resolve_decode_context(NULL, &untouched, &complete, NULL) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        memcmp(&untouched, &before, sizeof(untouched)) != 0) {
        return 1;
    }
    if (context.has_file_version_ue4 != 0U || context.has_editor_only_data != 0U) {
        return 1;
    }
    uasset_decode_context undersized;
    memset(&undersized, 0, sizeof(undersized));
    undersized.struct_size = 1U;
    if (uasset_decode_context_find_missing(&undersized, &missing, NULL) !=
            UASSET_ERROR_INVALID_ARGUMENT ||
        missing != 99U) {
        return 1;
    }
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
    if (uasset_decode_context_to_blueprint_format(&context, &format, NULL) !=
        UASSET_ERROR_SCHEMA_UNRESOLVED) {
        return 1;
    }
    if (uasset_package_blueprint_format(NULL, &format, NULL) != UASSET_ERROR_INVALID_ARGUMENT) {
        return 1;
    }
    return 0;
}
