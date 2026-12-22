#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "error.h"

namespace libuasset {

Error add_source_context(Error error, const std::string& source_name);
bool is_all_zero(std::span<const std::uint8_t> bytes) noexcept;

} // namespace libuasset
