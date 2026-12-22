#include "libuasset/libuasset_limits.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "parse_limits.h"

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::ValueResult;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::parse_open_options;
using libuasset::c_api_detail::path_from_utf8;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "limits";

/** Converts one public unsigned limit into an internal bounded size. */
bool convert_limit(std::uint64_t value, std::size_t default_value, std::size_t& out) noexcept {
    if (value == 0U) {
        out = default_value;
        return true;
    }
    if (value > std::numeric_limits<std::size_t>::max()) {
        return false;
    }
    out = static_cast<std::size_t>(value);
    return true;
}

/** Parses public limit options; false indicates a malformed struct or value. */
bool parse_limits(const lu_parse_limits* limits, ParseLimits& out) {
    const ParseLimits defaults{};
    out = defaults;
    if (limits == nullptr) {
        return true;
    }
    if (limits->struct_size != 0U && limits->struct_size < sizeof(lu_parse_limits)) {
        return false;
    }
    if (limits->reserved0 != 0U) {
        return false;
    }
    return convert_limit(limits->max_string_characters, defaults.max_string_characters,
                         out.max_string_characters) &&
           convert_limit(limits->max_name_characters, defaults.max_name_characters,
                         out.max_name_characters) &&
           convert_limit(limits->max_type_tree_nodes, defaults.max_type_tree_nodes,
                         out.max_type_tree_nodes) &&
           convert_limit(limits->max_nesting_depth, defaults.max_nesting_depth,
                         out.max_nesting_depth) &&
           convert_limit(limits->max_container_elements, defaults.max_container_elements,
                         out.max_container_elements) &&
           convert_limit(limits->max_property_tags, defaults.max_property_tags,
                         out.max_property_tags) &&
           convert_limit(limits->max_section_entries, defaults.max_section_entries,
                         out.max_section_entries) &&
           convert_limit(limits->max_metadata_entries, defaults.max_metadata_entries,
                         out.max_metadata_entries);
}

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
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle", GSection);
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
}

lu_package* lu_package_open_memory_with_limits(const uint8_t* data, size_t size,
                                               const lu_open_options* options,
                                               const lu_parse_limits* limits, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (data == nullptr && size != 0U) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Memory buffer is NULL with nonzero size", GSection);
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small", GSection);
        return nullptr;
    }
    ParseLimits parsed;
    if (!parse_limits(limits, parsed)) {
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
    try {
        return allocate_handle(libuasset::load_package_from_memory(bytes, open_options), error);
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle", GSection);
        return nullptr;
    } catch (...) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Unexpected memory package load failure", GSection);
        return nullptr;
    }
}

lu_package* lu_package_open_file_with_limits(const char* path_utf8, const lu_open_options* options,
                                             const lu_parse_limits* limits, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small", GSection);
        return nullptr;
    }
    ParseLimits parsed;
    if (!parse_limits(limits, parsed)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_parse_limits is malformed or out of range", GSection);
        return nullptr;
    }
    open_options.limits = parsed;
    if (path_utf8 != nullptr) {
        open_options.source_name = path_utf8;
    }
    try {
        return allocate_handle(libuasset::load_package_from_file(*path, open_options), error);
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle", GSection);
        return nullptr;
    } catch (...) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Unexpected file package load failure", GSection);
        return nullptr;
    }
}
