#pragma once

#include <cstddef>
#include <cstdint>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/libuasset.h>

namespace libuasset::asset_write_detail {

/** Rejects cooked, filtered and unversioned package states for semantic asset writes. */
Status require_versioned_editor_package(const Package& package);

/** Finds an existing conventional None FName reference in the package table. */
Status find_none_reference(const Package& package, NameRef& out);

/** Validates common lazy-marker fields used by plain asset payload descriptors. */
uasset_status validate_lazy_marker_fields(std::uint8_t is_class_default_object,
                                      std::uint8_t has_lazy_guid,
                                      const std::uint32_t* lazy_guid_words, uasset_error* error);

/** Composes one complete UObject-family payload through the standard object framing. */
uasset_status compose_asset_object_payload(
    const uasset_package* package, const uasset_property_stream_desc* stream, bool include_lazy_marker,
    bool has_lazy_guid, const std::uint32_t lazy_guid_words[4], const std::uint8_t* prefix,
    std::size_t prefix_size, const std::uint8_t* tail, std::size_t tail_size,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error);

} // namespace libuasset::asset_write_detail
