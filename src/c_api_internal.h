#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "libuasset/libuasset.h"
#include "package.h"
#include "package_writer.h"

struct lu_package {
    libuasset::Package package;
};

namespace libuasset::c_api_detail {

void copy_c_string(char* destination, std::size_t capacity, std::string_view source);
lu_status status_from_category(ErrorCategory category);
lu_status set_error(lu_error* error, const Error& source);
lu_status make_error_status(lu_error* error, lu_status status, ErrorCategory category,
                            std::string message, std::string section = {});
bool parse_open_options(const lu_open_options* options, OpenOptions& out);
bool parse_write_options(const lu_write_options* options, WriteOptions& out);
ValueResult<std::filesystem::path> path_from_utf8(const char* path_utf8);
lu_status make_lu_string(const std::string& text, lu_string* out, lu_error* error);
std::string format_soft_object_path(const Package& package, const SoftObjectPath& path);

} // namespace libuasset::c_api_detail
