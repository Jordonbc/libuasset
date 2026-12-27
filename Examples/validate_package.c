// SPDX-License-Identifier: MPL-2.0

/*
 * validate_package: open a package read-only, print its diagnostics, and run
 * package validation. Optionally verify the stored SavedHash.
 *
 * Exit status is 0 when the package opens and validates (warnings are allowed),
 * nonzero for usage errors, open failures (unsupported or malformed) and
 * validation failures.
 */

#include <libuasset/libuasset.h>

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char* severity_name(uasset_severity severity) {
    switch (severity) {
    case UASSET_SEVERITY_INFO:
        return "INFO";
    case UASSET_SEVERITY_WARNING:
        return "WARNING";
    case UASSET_SEVERITY_ERROR:
        return "ERROR";
    default:
        return "UNKNOWN";
    }
}

static const char* open_failure_kind(uasset_status status) {
    switch (status) {
    case UASSET_ERROR_UNSUPPORTED_VERSION:
    case UASSET_ERROR_UNSUPPORTED_COOKED:
    case UASSET_ERROR_UNSUPPORTED_SEGMENT:
    case UASSET_ERROR_UNSUPPORTED_UNVERSIONED:
    case UASSET_ERROR_UNSUPPORTED_CONTAINER:
    case UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT:
    case UASSET_ERROR_UNSUPPORTED_COMPRESSION:
    case UASSET_ERROR_UNSUPPORTED_OPERATION:
    case UASSET_ERROR_SCHEMA_UNRESOLVED:
        return "unsupported package format/layout";
    case UASSET_ERROR_MALFORMED_STRUCTURE:
    case UASSET_ERROR_MALFORMED_PROPERTY:
        return "malformed/rejected package";
    case UASSET_ERROR_HASH_MISMATCH:
        return "saved-hash mismatch";
    case UASSET_ERROR_IO:
        return "I/O error";
    case UASSET_ERROR_INVALID_ARGUMENT:
        return "invalid argument";
    default:
        return "rejected package";
    }
}

static void print_error(const char* context, uasset_status status, const uasset_error* error) {
    fprintf(stderr, "%s: %s (status %d)\n", context, uasset_status_name(status), (int)status);
    if (error->category[0] != '\0') {
        fprintf(stderr, "  category: %s\n", error->category);
    }
    if (error->message[0] != '\0') {
        fprintf(stderr, "  message: %s\n", error->message);
    }
    if (error->section[0] != '\0') {
        fprintf(stderr, "  section: %s\n", error->section);
    }
    if (error->path[0] != '\0') {
        fprintf(stderr, "  path: %s\n", error->path);
    }
    if (error->limit[0] != '\0') {
        fprintf(stderr, "  limit: %s\n", error->limit);
    }
    if (error->has_offset != 0U) {
        fprintf(stderr, "  offset: %" PRIu64 "\n", (uint64_t)error->offset);
    }
}

static void usage(const char* program) {
    fprintf(stderr, "Usage: %s <package.uasset|package.umap> [--verify-saved-hash]\n", program);
}

int main(int argc, char** argv) {
    const char* package_path = NULL;
    int verify_saved_hash = 0;
    int arg_index = 0;
    uasset_open_options open_options;
    uasset_error error;
    uasset_package* package = NULL;
    uasset_package_metadata metadata;
    uasset_status status;
    uint32_t diagnostic_count = 0U;
    uint32_t warning_count = 0U;
    int result = 1;

    for (arg_index = 1; arg_index < argc; ++arg_index) {
        const char* arg = argv[arg_index];
        if (strcmp(arg, "--verify-saved-hash") == 0) {
            if (verify_saved_hash != 0) {
                usage(argc > 0 ? argv[0] : "validate_package");
                return 2;
            }
            verify_saved_hash = 1;
        } else if (arg[0] == '-' || package_path != NULL) {
            usage(argc > 0 ? argv[0] : "validate_package");
            return 2;
        } else {
            package_path = arg;
        }
    }
    if (package_path == NULL) {
        usage(argc > 0 ? argv[0] : "validate_package");
        return 2;
    }

    /* Default (lenient) open options keep semantic anomalies as warnings. */
    uasset_open_options_init(&open_options);
    uasset_error_clear(&error);
    package = uasset_package_open_file(package_path, &open_options, &error);
    if (package == NULL) {
        const uasset_status code = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        fprintf(stderr, "Failed to open package (%s): %s\n", open_failure_kind(code),
                uasset_status_name(code));
        if (error.category[0] != '\0') {
            fprintf(stderr, "  category: %s\n", error.category);
        }
        if (error.message[0] != '\0') {
            fprintf(stderr, "  message: %s\n", error.message);
        }
        if (error.section[0] != '\0') {
            fprintf(stderr, "  section: %s\n", error.section);
        }
        if (error.path[0] != '\0') {
            fprintf(stderr, "  path: %s\n", error.path);
        }
        if (error.limit[0] != '\0') {
            fprintf(stderr, "  limit: %s\n", error.limit);
        }
        if (error.has_offset != 0U) {
            fprintf(stderr, "  offset: %" PRIu64 "\n", (uint64_t)error.offset);
        }
        return 1;
    }

    memset(&metadata, 0, sizeof(metadata));
    status = uasset_package_get_metadata(package, &metadata, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read package metadata", status, &error);
        uasset_package_release(package);
        return 1;
    }
    printf("Package: %s\n",
           metadata.package_name.data != NULL ? metadata.package_name.data : "(none)");
    uasset_string_release(&metadata.package_name);

    diagnostic_count = uasset_package_diagnostic_count(package);
    printf("Diagnostics: %" PRIu32 "\n", diagnostic_count);
    {
        uint32_t i = 0U;
        for (i = 0U; i < diagnostic_count; ++i) {
            uasset_severity severity = UASSET_SEVERITY_INFO;
            uasset_string message = {0};
            status = uasset_package_get_diagnostic(package, i, &severity, &message, &error);
            if (status != UASSET_OK) {
                print_error("Failed to read diagnostic", status, &error);
                uasset_string_release(&message);
                uasset_package_release(package);
                return 1;
            }
            printf("  [%" PRIu32 "] %s: %s\n", i, severity_name(severity),
                   message.data != NULL ? message.data : "");
            if (severity == UASSET_SEVERITY_WARNING) {
                ++warning_count;
            }
            uasset_string_release(&message);
        }
    }

    uasset_error_clear(&error);
    status = uasset_package_validate(package, verify_saved_hash != 0 ? 1U : 0U, &error);
    if (status != UASSET_OK) {
        fprintf(stderr, "Validation failed: %s\n", uasset_status_name(status));
        if (error.category[0] != '\0') {
            fprintf(stderr, "  category: %s\n", error.category);
        }
        if (error.message[0] != '\0') {
            fprintf(stderr, "  message: %s\n", error.message);
        }
        if (error.section[0] != '\0') {
            fprintf(stderr, "  section: %s\n", error.section);
        }
        if (error.path[0] != '\0') {
            fprintf(stderr, "  path: %s\n", error.path);
        }
        if (error.limit[0] != '\0') {
            fprintf(stderr, "  limit: %s\n", error.limit);
        }
        if (error.has_offset != 0U) {
            fprintf(stderr, "  offset: %" PRIu64 "\n", (uint64_t)error.offset);
        }
        uasset_package_release(package);
        return 1;
    }

    if (warning_count > 0U) {
        printf("Validation: valid with %" PRIu32 " warning(s)%s\n", warning_count,
               verify_saved_hash != 0 ? " (SavedHash verified)" : "");
    } else {
        printf("Validation: valid%s\n", verify_saved_hash != 0 ? " (SavedHash verified)" : "");
    }
    result = 0;

    uasset_package_release(package);
    return result;
}
