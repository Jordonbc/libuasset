// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/decode_context.h>

#include <cstdint>
#include <cstdio>

#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_format.h"
#include "package/package.h"

namespace {

/** Error section for Blueprint format resolution failures. */
constexpr const char* GSection = "blueprint";

/** Reports an error without allocating when returning through the C ABI. */
uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

/** Reports the first unresolved Blueprint stream without allocating. */
uasset_status missing_stream_error(uasset_error* error, const char* field) noexcept {
    if (error == nullptr) {
        return UASSET_ERROR_SCHEMA_UNRESOLVED;
    }
    char message[192] = {};
    std::snprintf(message, sizeof(message), "Blueprint format stream is missing: %s", field);
    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED, message);
}

/** Validates the shared decode context header and boolean flag. */
uasset_status validate_decode_context(const uasset_decode_context& context, uasset_error* error) {
    if (context.struct_size != 0U &&
        context.struct_size < static_cast<std::uint32_t>(sizeof(context))) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_decode_context struct_size is smaller than the structure");
    }
    if (context.swapped > 1U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_decode_context swapped must be 0 or 1");
    }
    return UASSET_OK;
}

/** Reads one required stream; presence flags must be 0 or 1 and present streams are required. */
uasset_status select_required_stream(std::uint8_t present, std::int32_t value, std::int32_t& out,
                                     const char* field, uasset_error* error) {
    if (present > 1U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Decode context presence flags must be 0 or 1");
    }
    if (present == 0U) {
        return missing_stream_error(error, field);
    }
    out = value;
    return UASSET_OK;
}

/** Derives a Blueprint format from a validated decode context; missing streams fail closed. */
uasset_status build_blueprint_format(const uasset_decode_context& context, uasset_error* error,
                                     uasset_blueprint_format& out) {
    uasset_blueprint_format result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.swapped = context.swapped;
    if (context.has_editor_only_data > 1U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Decode context presence flags must be 0 or 1");
    }
    result.has_editor_only_data = context.has_editor_only_data;

    struct StreamSpec {
        std::uint8_t present;
        std::int32_t value;
        const char* field;
        std::int32_t uasset_blueprint_format::* target;
    };
    const StreamSpec streams[] = {
        {context.has_file_version_ue4, context.file_version_ue4, "file_version_ue4",
         &uasset_blueprint_format::file_version_ue4},
        {context.has_blueprints_object_version, context.blueprints_object_version,
         "blueprints_object_version", &uasset_blueprint_format::blueprints_object_version},
        {context.has_framework_object_version, context.framework_object_version,
         "framework_object_version", &uasset_blueprint_format::framework_object_version},
        {context.has_release_object_version, context.release_object_version,
         "release_object_version", &uasset_blueprint_format::release_object_version},
        {context.has_ue5_main_stream_version, context.ue5_main_stream_version,
         "ue5_main_stream_version", &uasset_blueprint_format::ue5_main_stream_version},
        {context.has_ue5_release_stream_version, context.ue5_release_stream_version,
         "ue5_release_stream_version", &uasset_blueprint_format::ue5_release_stream_version},
    };
    for (const StreamSpec& stream : streams) {
        const uasset_status status = select_required_stream(
            stream.present, stream.value, result.*(stream.target), stream.field, error);
        if (status != UASSET_OK) {
            return status;
        }
    }
    out = result;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_decode_context_to_blueprint_format(const uasset_decode_context* context,
                                                        uasset_blueprint_format* out,
                                                        uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (context == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Decode context and Blueprint format output are required");
            }
            const uasset_status context_status = validate_decode_context(*context, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            uasset_blueprint_format result{};
            const uasset_status status = build_blueprint_format(*context, error, result);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint format resolution failure");
}

uasset_status uasset_package_blueprint_format(const uasset_package* package,
                                              uasset_blueprint_format* out, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and Blueprint format output are required");
            }
            uasset_decode_context context{};
            uint8_t complete = 0U;
            const uasset_status resolved =
                uasset_package_resolve_decode_context(package, &context, &complete, error);
            if (resolved != UASSET_OK) {
                return resolved;
            }
            uasset_blueprint_format result{};
            const uasset_status status = build_blueprint_format(context, error, result);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint format resolution failure");
}
