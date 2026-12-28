// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_package_options.h"

#include "api/common/c_api_internal.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace libuasset::c_api_detail {

bool parse_open_options(const uasset_open_options* options, OpenOptions& out,
                        const char** out_error) {
    if (options == nullptr) {
        out.validation_mode = ValidationMode::lenient;
        return true;
    }
    if (options->struct_size != 0U && options->struct_size < sizeof(uasset_open_options)) {
        if (out_error != nullptr) {
            *out_error = "uasset_open_options.struct_size is too small";
        }
        return false;
    }
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    out.require_compatible_engine = false;
    out.target_engine = EngineVersion{};
    out.validation_mode = ValidationMode::lenient;
    if (!parse_validation_mode_value(options->validation_mode, out.validation_mode)) {
        if (out_error != nullptr) {
            *out_error =
                "uasset_open_options.validation_mode is not a valid uasset_validation_mode";
        }
        return false;
    }
    for (std::size_t index = 0U; index < sizeof(options->reserved3); ++index) {
        if (options->reserved3[index] != 0U) {
            if (out_error != nullptr) {
                *out_error = "uasset_open_options reserved padding must be zero";
            }
            return false;
        }
    }
    if (options->require_compatible_engine == 0U) {
        return true;
    }
    if (options->reserved[0] != 0U || options->reserved[1] != 0U || options->reserved2 != 0U) {
        if (out_error != nullptr) {
            *out_error = "uasset_open_options reserved padding must be zero";
        }
        return false;
    }
    out.require_compatible_engine = true;
    out.target_engine.major = options->target_engine_major;
    out.target_engine.minor = options->target_engine_minor;
    out.target_engine.patch = options->target_engine_patch;
    out.target_engine.changelist = options->target_engine_changelist;
    if (options->target_engine_branch != nullptr) {
        ValueResult<FString> branch = FString::from_utf8(options->target_engine_branch);
        if (!branch) {
            if (out_error != nullptr) {
                *out_error = "uasset_open_options.target_engine_branch is not valid UTF-8";
            }
            return false;
        }
        out.target_engine.branch = std::move(*branch);
    }
    return true;
}

bool parse_write_options(const uasset_write_options* options, WriteOptions& out,
                         const char** out_error) {
    if (options == nullptr) {
        return true;
    }
    if (options->struct_size != 0 && options->struct_size < sizeof(uasset_write_options)) {
        if (out_error != nullptr) {
            *out_error = "uasset_write_options.struct_size is too small";
        }
        return false;
    }
    for (std::size_t index = 0U; index < sizeof(options->reserved); ++index) {
        if (options->reserved[index] != 0U) {
            if (out_error != nullptr) {
                *out_error = "uasset_write_options reserved padding must be zero";
            }
            return false;
        }
    }
    out.verify_after_write = options->verify_after_write != 0U;
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    out.allow_opaque_export_relocation = options->allow_opaque_export_relocation != 0U;
    return true;
}

ValueResult<std::filesystem::path> path_from_utf8(const char* path_utf8) {
    if (path_utf8 == nullptr || path_utf8[0] == '\0') {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Path must be a non-empty UTF-8 string"));
    }
    const std::size_t length = std::strlen(path_utf8);
#if defined(_WIN32)
    const int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path_utf8,
                                                static_cast<int>(length), nullptr, 0);
    if (wide_length <= 0) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument, "Path is not valid UTF-8"));
    }
    std::wstring wide(static_cast<std::size_t>(wide_length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path_utf8, static_cast<int>(length),
                            wide.data(), wide_length) <= 0) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument, "Path is not valid UTF-8"));
    }
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(std::string(path_utf8, length));
#endif
}

} // namespace libuasset::c_api_detail
