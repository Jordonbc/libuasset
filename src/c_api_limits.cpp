#include "libuasset/libuasset_limits.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "parse_limits.h"
#include "public_parse_limits.h"

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::ValueResult;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::parse_open_options;
using libuasset::c_api_detail::path_from_utf8;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "limits";

/** Wraps a loaded package into a newly allocated public handle. */
lu_package* allocate_handle(ValueResult<libuasset::Package> loaded, lu_error* error) {
    if (!loaded) {
        set_error(error, loaded.error());
        return nullptr;
    }
    try {
        std::unique_ptr<lu_package> handle = std::make_unique<lu_package>();
        handle->package = std::move(*loaded);
        return handle.release();
    } catch (const std::bad_alloc&) {
        set_bounded_error(error, LU_ERROR_INTERNAL, "Failed to allocate package handle", GSection);
        return nullptr;
    } catch (const std::length_error&) {
        set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                          GSection);
        return nullptr;
    } catch (...) {
        set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected package handle allocation failure",
                          GSection);
        return nullptr;
    }
}

} // namespace

void lu_parse_limits_init(lu_parse_limits* limits) {
    if (limits == nullptr) {
        return;
    }
    const ParseLimits defaults{};
    std::memset(limits, 0, sizeof(*limits));
    limits->struct_size = sizeof(*limits);
    limits->max_string_characters = defaults.max_string_characters;
    limits->max_name_characters = defaults.max_name_characters;
    limits->max_type_tree_nodes = defaults.max_type_tree_nodes;
    limits->max_nesting_depth = defaults.max_nesting_depth;
    limits->max_container_elements = defaults.max_container_elements;
    limits->max_property_tags = defaults.max_property_tags;
    limits->max_section_entries = defaults.max_section_entries;
    limits->max_metadata_entries = defaults.max_metadata_entries;
    limits->max_value_nodes = defaults.max_value_nodes;
    limits->max_value_depth = defaults.max_value_depth;
}

lu_package* lu_package_open_memory_with_limits(const uint8_t* data, size_t size,
                                               const lu_open_options* options,
                                               const lu_parse_limits* limits,
                                               lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (data == nullptr && size != 0U) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Memory buffer is NULL with nonzero size", GSection);
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error : "lu_open_options is invalid",
                          GSection);
        return nullptr;
    }
    ParseLimits parsed;
    if (!libuasset::parse_public_parse_limits(limits, parsed)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_parse_limits is malformed or out of range", GSection);
        return nullptr;
    }
    open_options.limits = parsed;
    if (open_options.source_name.empty()) {
        open_options.source_name = "<memory>";
    }
    std::span<const std::uint8_t> bytes;
    if (size != 0U) {
        bytes = std::span<const std::uint8_t>(data, size);
    }
    return allocate_handle(libuasset::load_package_from_memory(bytes, open_options), error);
} catch (const std::bad_alloc&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Failed to allocate package handle", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds", GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected memory package load failure",
                      GSection);
    return nullptr;
}

lu_package* lu_package_open_file_with_limits(const char* path_utf8,
                                             const lu_open_options* options,
                                             const lu_parse_limits* limits,
                                             lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    const char* option_error = nullptr;
    if (!parse_open_options(options, open_options, &option_error)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          option_error != nullptr ? option_error : "lu_open_options is invalid",
                          GSection);
        return nullptr;
    }
    ParseLimits parsed;
    if (!libuasset::parse_public_parse_limits(limits, parsed)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_parse_limits is malformed or out of range", GSection);
        return nullptr;
    }
    open_options.limits = parsed;
    if (path_utf8 != nullptr) {
        open_options.source_name = path_utf8;
    }
    return allocate_handle(libuasset::load_package_from_file(*path, open_options), error);
} catch (const std::bad_alloc&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Failed to allocate package handle", GSection);
    return nullptr;
} catch (const std::length_error&) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds", GSection);
    return nullptr;
} catch (...) {
    set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected file package load failure", GSection);
    return nullptr;
}
